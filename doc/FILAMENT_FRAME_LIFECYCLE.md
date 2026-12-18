# Filament 完整一帧：从场景状态到屏幕像素

**Filament 每帧先决定要不要画，再为每个 View 找出要画的对象、生成有序的绘制命令，并用 FrameGraph 决定需要哪些渲染步骤和临时纹理。驱动线程把这些命令翻译为图形 API 调用，最后通过 SwapChain 请求呈现。** 一帧可以渲染多个 View；每个 View 又可以包含多个 Pass。不是每个 Pass 都要遍历场景，也不是每次 `render()` 都会交换前后缓冲。

```text
一次常规窗口帧（逻辑顺序，不是 CPU / GPU 串行时间线）

Renderer::beginFrame(swapChain)                        每帧一次
  ├─ 选择输出表面、更新流、检查帧延迟
  ├─ false → 通常跳过本帧，不调用 render / endFrame
  └─ true  → 记录帧时间，提交表面材质的变化
       │
       ├─ Renderer::render(view)                       每个有效 View 重复
       │    ├─ 读取相机、分辨率和渲染选项
       │    ├─ Scene 缓存 → 本次渲染的 SoA 工作集
       │    ├─ 剔除对象和光源 → 可见范围、阴影投射者、光照数据
       │    ├─ 生成和排序绘制记录，同时声明各 Pass 的输入输出
       │    ├─ FrameGraph 编译 → 删除无用 Pass，确定资源存活区间
       │    ├─ FrameGraph 执行 → 按需录制阴影 / 深度 / 主颜色 / 后处理
       │    └─ 保存历史，发布命令，收尾 CPU 任务
       │
       └─ Renderer::endFrame()                         每个成功开始的帧一次
            └─ SwapChain::commit → 帧尾标记、发布命令、维护缓存

驱动线程：持续消费已发布的命令区间 → 后端绘制 / 提交 → 请求呈现
GPU 与显示系统：执行提交的工作 → 满足同步和显示时序后显示图像
```

**阅读主线：** [帧开始](#frame-start) → [View 配置](#frame-view) → [Scene 数据准备](#frame-scene) → [剔除与光照](#frame-cull) → [绘制命令](#frame-draw) → [Pass 与后处理](#frame-passes) → [编译与执行](#frame-graph) → [帧尾与呈现](#frame-end)。

相关专题：[线程与 JobSystem](FILAMENT_SOURCE_GUIDE.md#threads) · [图形后端](FILAMENT_SOURCE_GUIDE.md#backend) · [PBR](FILAMENT_SOURCE_GUIDE.md#pbr) · [太阳光](FILAMENT_SOURCE_GUIDE.md#sun)

源码基准：`ccdcdffaf`。两篇文档共用本地源码入口 `filament-src/`。在 `doc` 目录用 PowerShell 运行 `.Set-FilamentRoot.ps1 -Root "D:devilament"` 即可切换；省略 `-Root` 时优先读取环境变量 `FILAMENT_ROOT`，否则使用 `../../filament`。目录联接只需在首次使用或路径变化时[重新设置](Set-FilamentRoot.ps1)。切换源码版本后行号可能变化。以下跟踪支持多线程、普通 SwapChain、`beginFrame → render → endFrame` 路径。离屏独立渲染另见 [renderStandaloneView](filament-src/filament/src/details/Renderer.cpp#L731)。本文是源码走读，不是实测时序或性能报告。

<a id="frame-start"></a>
## 阶段 A · `beginFrame`：本帧是否值得继续准备？

入口：[FRenderer::beginFrame，448–599](filament-src/filament/src/details/Renderer.cpp#L448)。先看 [官方样例循环](filament-src/libs/filamentapp/src/FilamentApp2.cpp#L692) 如何调用它：

```cpp
// 简化的常规调用约定
if (renderer->beginFrame(swapChain)) {
    for (auto* view : views) {
        renderer->render(view);
    }
    renderer->endFrame();
}
```

1. **建立本帧上下文。** 递增 `mFrameId`，记录时间，`swapChain->makeCurrent(driver)` 选择当前绘制表面。`driver.updateStreams()` 更新外部流，`driver.tick()` 让后端处理周期性工作。它们在常规跳帧判定之前发生，所以跳帧不等于引擎完全没做事。
2. **限制排队延迟。** 非 paced 路径调用 [shouldRenderFrame](filament-src/filament/src/details/Renderer.cpp#L431)。[FrameSkipper](filament-src/filament/src/FrameSkipper.cpp#L50) 查看若干帧前插入的 Fence，若仍超时，通常宁可跳过本帧，也不继续堆积工作。还可能根据帧历史检测 CPU 是否过度超前。指定呈现时间的 paced 路径在这里走不同分支。
3. **开始被接受的帧。** `beginFrameInternal` 发出 `driver.beginFrame`，计算 Shader 时间，更新 `FrameInfoManager`，然后调用 [FEngine::prepare](filament-src/filament/src/details/Engine.cpp#L790)。这一步按 Renderer 帧执行，不随 View 数量重复。它遍历表面材质实例执行 `commit`，未变的 UBO 可以跳过实际上传；后处理材质通常稍后另行提交。
4. **若建议跳过。** 本版保存延迟执行的 `mBeginFrameInternal`，清空当前 SwapChain 引用并 `engine.flush()`，让已发出的 tick 等命令可以执行。源码允许调用者忽略建议继续 `render()`，但正常循环按布尔返回值分支即可。

**阶段输出：** 一个可接受多个 `render(view)` 的活动帧，或者一次跳帧建议。此时还没有针对某个相机完成场景剔除。

<a id="frame-view"></a>
## 阶段 B · `render(view)`：确定这次从哪里看、画多大、画到哪里

入口：[FRenderer::render → renderInternal → renderJob](filament-src/filament/src/details/Renderer.cpp#L772)。`render` 检查 View、Scene 和 Camera；`renderInternal` 建立临时内存作用域和 Job 根节点，然后在当前线程直接调用 `renderJob`。**`renderJob` 是阅读整条渲染管线的主函数。**

| 源码段 | 在做什么 | 为什么要先做 |
|---|---|---|
| [821–926](filament-src/filament/src/details/Renderer.cpp#L821) | 读取后处理、MSAA、TAA、FXAA、透明混合、立体渲染及后端能力，判断哪些组合可用，能否把颜色分级并入子通道。 | 决定中间缓冲格式、采样数、是否需要 alpha 和独立的后处理 Pass。 |
| [927–1012](filament-src/filament/src/details/Renderer.cpp#L927) | 区分 `vp`（请求的视口）、`svp`（考虑动态分辨率、保护边和对齐的渲染视口）、`xvp`（内部缓冲中真正需要的矩形）。 | 屏幕大小与离屏纹理大小不一定相同，后处理需要知道采样和裁剪范围。 |
| [1013–1059](filament-src/filament/src/details/Renderer.cpp#L1013) | 按需生成 TAA 抖动相机，建立本次 View 的 FrameGraph 和 Blackboard，调用 `view.prepare`，准备 LOD 偏移、视口和相关 uniform。 | 主颜色采样、剔除、历史重投影可能需要不同的相机数据，不能把抖动后的投影无条件用于所有步骤。 |

同一 Scene 被两个 View 观察时，材质和资源可以共享，**可见集合、视口、图依赖和历史却可能不同**。因此 `render(view)` 不是简单地把上一份命令换一个相机矩阵再发一遍。

<a id="frame-scene"></a>
## 阶段 C · `FScene::prepare`：从长期组件存储得到本次绘制的工作集

从 [FView::prepare:739](filament-src/filament/src/details/View.cpp#L739) 进入 [FScene::prepare:559](filament-src/filament/src/details/Scene.cpp#L559)。本版有一个很值得注意的设计：**跨帧复用数据和每次重新整理数据同时存在。**

```text
Scene 成员 + Transform / Renderable / Light 组件的变化
    → processDeferredUpdates：更新跨帧 Master Cache
    → cache.resize + copyRange：复制选定列到当前工作 SoA
    → 应用本次世界原点偏移，准备包围盒和灯光数据
    → 后续剔除、分组和命令生成使用这份工作集
```

- [Scene.cpp:427](filament-src/filament/src/details/Scene.cpp#L427) 关注 `activeDirty` 与组件实体集合的交集。缓存用来避免无差别地从各个 Manager 重新收集所有属性。
- [Scene.cpp:575](filament-src/filament/src/details/Scene.cpp#L575) 的 `copyRange` 清楚列出了复制的列：Entity、世界变换、可见性状态、图层、包围盒半径、Primitive 等。`VISIBLE_MASK`、累计 Primitive 数、临时 UBO 等列不从长期缓存照搬。
- [方向光收集](filament-src/filament/src/details/Scene.cpp#L480) 与局部灯光处理不同。方向光覆盖整个场景，先选主光；点光、聚光后续还要根据空间范围筛选。

**为什么静态场景也有 CPU 开销？** 即使组件没有变化，当前视点、原点偏移、可见性和排序仍可能变化。增量更新减少的是长期数据重建，不等于跳过列复制、剔除和生成绘制记录。

<a id="frame-cull"></a>
## 阶段 D · `FView::prepare`：决定哪些物体和灯光参与哪些绘制

这一段最适合观察 JobSystem 如何与前端重叠工作。输入是相机和上一阶段的 SoA；输出不是单个 `visible = true/false`，而是多个供不同 Pass 消费的范围和绑定数据。

1. [构造剔除视锥，759–782](filament-src/filament/src/details/View.cpp#L759)：由剔除投影和视图矩阵得到 Frustum；存在独立剔除相机时按对应相机计算。
2. [光源与物体并行筛选，787–844](filament-src/filament/src/details/View.cpp#L787)：有局部光源时发出 `prepareVisibleLightsJob`。前端同时清空可见掩码，调用 `prepareVisibleRenderables` 做相机剔除。准备阴影依赖光源结果，才 `waitAndRelease`。
3. [局部光照与阴影，856–880](filament-src/filament/src/details/View.cpp#L856)：按需启动 froxelization，把局部灯光分配到视锥划分的三维小格，供着色时查找候选灯光。`prepareShadowing` 则准备光源相机并筛选投影物。**此时只是决定阴影要画什么，还没有生成阴影贴图。**
4. [掩码与分组，886–952](filament-src/filament/src/details/View.cpp#L886)：结合图层和可见性，把工作集划分为主相机可见、兼作方向光投射者、仅投射方向光阴影、可能投射局部光阴影、完全不可见等范围。屏幕外的树也能把影子投到屏幕内，所以不能先删除所有屏幕外对象。
5. [对象参数与光照，952–1059](filament-src/filament/src/details/View.cpp#L952)：为合并后的必要范围准备渲染数据、按需计算运动矢量信息、更新逐对象 UBO，处理骨骼、形变和实例化绑定。`prepareLighting` 组织光源、IBL 和曝光等数据；相机、时间、雾等进入逐 View 参数。

<a id="frame-draw"></a>
## 阶段 E · `RenderPass`：把可见物体变成有序绘制记录

**先生成记录，再执行记录。** 这一步与下一节的建图在源码中交错进行。以主颜色 Pass 为例，[Renderer.cpp:1128](filament-src/filament/src/details/Renderer.cpp#L1128) 准备命令内存，[1468–1478](filament-src/filament/src/details/Renderer.cpp#L1468) 的 `passBuilder.build()` 已经生成了 CPU 绘制记录，随后才根据记录判断是否存在屏幕空间折射。

| 步骤 | 代码 | 产物 |
|---|---|---|
| 分配和拆分 | [RenderPass.cpp:207–237](filament-src/filament/src/RenderPass.cpp#L207) | 利用累计 Primitive 数定位命令区间。小批直接处理，大批用 `parallel_for`，最终等待生成完成。 |
| 展开 | [generateCommands / generateCommandsImpl](filament-src/filament/src/RenderPass.cpp#L517) | 按可见范围、Primitive、材质变体和 Pass 类型构造 `Command`。透明双面等路径可能从一个 Primitive 生成多条记录。 |
| 排序 | [sortCommands:269](filament-src/filament/src/RenderPass.cpp#L269) | 按 key 排序，把标成 `SENTINEL` 的无效项排除。不同 Pass 的排序约束不同，不透明绘制可兼顾状态切换与深度，透明混合还要保证顺序。 |
| 执行（阶段 G 才发生） | [Executor::execute:1002](filament-src/filament/src/RenderPass.cpp#L1002) | 遍历排好的记录，按需绑定管线、材质和几何，发出 `draw2` 或 `drawArrays`。 |

一个 Entity 可以含多个 Primitive，也可同时进入阴影、深度、颜色等 Pass。因此 `Entity 数量`、`可见 Renderable 数量`、`RenderPass::Command 数量` 和最终 draw 数量不是同一个指标。

<a id="frame-passes"></a>
## 阶段 F · 声明 FrameGraph：本次 View 需要哪些图像？

读 [Renderer.cpp:1163–1828](filament-src/filament/src/details/Renderer.cpp#L1163) 时，先关注传递的纹理句柄，不必逐行进入 Shader。以下是**候选路径**，不是固定每帧都执行的清单。建图时声明谁读写什么；真正的图形调用在执行回调里。

| 阶段 / 源码 | 输入 → 输出 | 作用与启用条件 |
|---|---|---|
| [Shadow Maps](filament-src/filament/src/details/Renderer.cpp#L1163) | 光源相机、投射者 → 阴影纹理 | 从灯光角度记录遮挡信息，供后续主颜色着色查询。与主相机深度不是同一张图。 |
| [导入目标与清屏](filament-src/filament/src/details/Renderer.cpp#L1173) | SwapChain 或自定义 RenderTarget → `fgViewRenderTarget` | 注册外部目标，记录清屏策略。同一帧多个 View 绘入同一目标时，不能每个 View 都把前面的颜色清掉。 |
| [Structure / Picking](filament-src/filament/src/details/Renderer.cpp#L1256) | 场景几何 → 主相机深度、按需拾取结果 | 给 SSAO、接触阴影等提供结构信息。透明拾取可走独立路径；无人消费的结构 Pass 可被裁掉，并非必做 Z-prepass。 |
| [SSAO / SSR](filament-src/filament/src/details/Renderer.cpp#L1303) | 屏幕空间结构、相机及相关历史 → 遮蔽或反射纹理 | SSAO 估计局部遮蔽；SSR 利用屏幕内可用信息估算反射。两者都不是阴影贴图。 |
| [Prepare Color Passes](filament-src/filament/src/details/Renderer.cpp#L1344) | 参数和异步光照作业 → 可绑定的着色数据 | 这是不绘图的 Pass。需要 froxel 结果时才等待任务并 `commitFroxels`，让之前的 CPU 工作有机会重叠。 |
| [Color Pass](filament-src/filament/src/details/Renderer.cpp#L1499) | 排好序的绘制记录、光照、阴影、环境等 → 场景颜色与深度 | 这里才对可见表面进行主要材质着色。标准 Lit 的金属度、粗糙度与太阳光在[PBR 专题](FILAMENT_SOURCE_GUIDE.md#pbr)展开。若检测到屏幕空间折射，则改走能读取已有场景颜色的路径。 |
| [历史、深度解析和运动矢量](filament-src/filament/src/details/Renderer.cpp#L1530) | 场景颜色、深度、前后帧变换 → 历史颜色、单采样深度、对象运动矢量 | SSR 可导出供下一帧使用的颜色。多重采样的深度按需解析；对象运动矢量供时域处理使用。 |
| [TAA](filament-src/filament/src/details/Renderer.cpp#L1619) | 当前颜色、深度、运动及历史 → 时域合成颜色 | 把历史信息重投影到当前视角，配合阶段 B 的投影抖动稳定边缘。与只处理当前图像的 FXAA 不同。 |
| [后处理](filament-src/filament/src/details/Renderer.cpp#L1649) | 场景颜色 → 适合目标显示的颜色 | 按配置执行景深、Bloom、颜色分级与色调映射、FXAA、缩放等。颜色分级也可能融入前面的子通道，所以抓帧中未必有独立同名 Pass。 |
| [最终合成与输出](filament-src/filament/src/details/Renderer.cpp#L1729) | 最后一张有效颜色 → View 目标 | 必要时 blit、混合或处理视口差异；满足条件时直接写目标，省去额外拷贝。 |

**读图示例：** 如果关闭 SSAO、接触阴影、拾取及其他结构深度消费者，代码仍可能调用 `ppm.structure(...)` 建图，但对应绘制可以在编译时被裁掉。反过来，启用一个效果可能带回它所依赖的多个上游 Pass。是否执行要看编译后的图，不能只数 `addPass()`。

<a id="frame-graph"></a>
## 阶段 G · `compile → execute`：把渲染计划变成后端命令

[Renderer.cpp:1827–1844](filament-src/filament/src/details/Renderer.cpp#L1827) 是整条路径最值得打断点的地方：

```cpp
fg.forwardResource(fgViewRenderTarget, input);
fg.present(fgViewRenderTarget);
fg.compile();
fg.execute(driver, view.getName());
view.commitFrameHistory(engine);
```

1. **确定输出。** `forwardResource` 把最终结果与导入目标关联；`fg.present()` 把该目标标记为图中需要保留的输出。**这里还没有调用 `vkQueuePresentKHR`，也没有交换窗口缓冲。**
2. **编译。** [FrameGraph::compile:144](filament-src/filament/src/fg/FrameGraph.cpp#L144) 调用依赖图的 `cull()`，保留输出所需或有副作用的节点，使用 `stable_partition` 整理活动 Pass，并根据资源使用关系建立创建与销毁列表。这里不是在编译 GLSL，也不是将所有 Pass 自动并行化。
3. **执行。** [FrameGraph::execute:254–297](filament-src/filament/src/fg/FrameGraph.cpp#L254) 遍历活动节点：先 `devirtualize`，让所需虚拟资源取得实际资源；再 `node->execute`；最后 `destroy` 已结束使用的临时资源。结束图内生命周期不代表显存当场物理释放，底层分配器可以缓存复用。
4. **看一次真正的颜色绘制。** [RendererUtils.cpp:260–276](filament-src/filament/src/RendererUtils.cpp#L260) 的回调依次执行 `driver.beginRenderPass → passExecutor.execute → driver.endRenderPass`。Executor 读取阶段 E 的记录，将它们翻译成后端命令。此时前端是在录制，驱动线程才会调用具体图形 API。
5. **结束当前 View。** 保存历史、收回临时命令内存；[renderInternal:807–818](filament-src/filament/src/details/Renderer.cpp#L807) 发布命令并用根 Job 做最后的等待。普通 `render(view)` 传入 `flush=false`，跳过的是条件性的 `driver.flush()`，不是后面的 `engine.flush()`。如果还有下一个 View，回到阶段 B。

<a id="frame-end"></a>
## 阶段 H · `endFrame`：请求呈现，并为下一帧保留必要状态

**前端顺序**见 [FRenderer::endFrame:602–650](filament-src/filament/src/details/Renderer.cpp#L602)。注意 `commit` 在 `driver.endFrame` 之前，而不是之后。

```text
mSwapChain->commit(driver)          录制提交当前交换链的命令
mFrameInfoManager.endFrame(driver)  结束帧信息记录
mFrameSkipper.submitFrame(driver)   推进延迟 Fence 队列，供后续帧判断是否落后
engine.submitFrame()                通知 Engine 本帧已提交
driver.endFrame(mFrameId) / tick    结束后端帧，安排周期任务
mResourceAllocator->gc()            维护临时资源缓存
engine.flush()                      发布剩余命令区间
engine.gc()                         引擎侧回收工作
```

**驱动侧顺序**从 [FSwapChain::commit](filament-src/filament/src/details/SwapChain.h#L50) 的 `driverApi.commit(mHwSwapChain)` 往下跟。驱动线程按已发布命令的顺序消费，并不需要等到前端 `endFrame()` 返回才开始。

- **Vulkan 窗口路径：** 在需要时 [acquireNextSwapchainImage](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp#L3254) 获取可写图像。绘制录入 Vulkan 命令缓冲后，[VulkanDriver::commit](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp#L2657) 调用 [VulkanSwapChain::present](filament-src/filament/backend/src/vulkan/VulkanSwapChain.cpp#L129)。按需转换到 `PRESENT` 布局，`mCommands->flush()` 提交工作，取得绘制完成信号，再进入 [vkQueuePresentKHR](filament-src/filament/backend/src/vulkan/platform/VulkanPlatformSwapChainImpl.cpp#L397)。[vkQueueSubmit](filament-src/filament/backend/src/vulkan/VulkanCommands.cpp#L227) 是提交 GPU 工作，Present 是请求显示图像，两个动作不同。
- **OpenGL / Windows 路径：** [OpenGLDriver::commit](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L3273) 经平台实现到 [PlatformWGL::commit → SwapBuffers](filament-src/filament/backend/src/opengl/platforms/PlatformWGL.cpp#L304)。其他平台对应的窗口交换函数不同。

**一帧何时才算结束？** 对应用来说是 `endFrame()` 返回；对驱动来说是已处理相应命令；对 GPU 来说是相应工作完成；对用户来说是显示系统真正显示该图像。这四个时刻可以不同。上一帧的 Fence、帧耗时、TAA 或 SSR 历史又会影响下一帧，所以它并不是完全独立的一次函数调用。
