# Filament 源码研究：线程、图形后端与 PBR

建议先读 [Filament 完整一帧：从场景状态到屏幕像素](FILAMENT_FRAME_LIFECYCLE.md)，再按下表深入各专题。

源码基准：`ccdcdffaf`。两篇文档共用本地源码入口 `filament-src/`。在 `doc` 目录用 PowerShell 运行 `.Set-FilamentRoot.ps1 -Root "D:devilament"` 即可切换；省略 `-Root` 时优先读取环境变量 `FILAMENT_ROOT`，否则使用 `../../filament`。目录联接只需在首次使用或路径变化时[重新设置](Set-FilamentRoot.ps1)。切换源码版本后行号可能变化。

## 专题索引

| 要研究的问题 | 建议第一个断点 / 阅读入口 | 接着看 |
|---|---|---|
| 谁在构建一帧？ | [FRenderer::renderInternal](filament-src/filament/src/details/Renderer.cpp#L792) | [线程与 JobSystem](#threads) |
| 两个 View 哪些步骤串行，哪些可以并行？ | [FRenderer::render](filament-src/filament/src/details/Renderer.cpp#L772) | [双 View 时序表](#view-timeline) |
| 谁真正调用 OpenGL / Vulkan？ | [RenderPass::Executor 发出 draw2](filament-src/filament/src/RenderPass.cpp#L1233) | [后端抽象和命令分发](#backend) |
| 动态顶点上传经过哪些线程？ | [FVertexBuffer::setBufferAt](filament-src/filament/src/details/VertexBuffer.cpp#L430) | [追踪一次上传](#upload) |
| 金属度和粗糙度怎样改变像素？ | [surface_material.fs](filament-src/shaders/src/surface_material.fs#L17) | [标准 PBR](#pbr) |
| 太阳方向、亮度、圆盘、阴影由谁控制？ | [prepareDirectionalLight](filament-src/filament/src/ds/ColorPassDescriptorSet.cpp#L308) | [太阳光](#sun) |

**推荐用同一个样例贯穿全文：** [samples/hellopbr.cpp:74–103](filament-src/samples/hellopbr.cpp#L74)。它创建材质实例、加载模型、创建 SUN，渲染循环则在 [FilamentApp2.cpp:692–713](filament-src/libs/filamentapp/src/FilamentApp2.cpp#L692)。如果在 `hellopbr.cpp` 找不到 `beginFrame()`，直接跳到后者。公开接口的实现经常只做 `downcast` 转发；真正的逻辑多在 `filament/src/details/` 的 `FEngine`、`FRenderer`、`FView` 和 `filament/src/components/`。

<a id="threads"></a>
## 1. 主线程、JobSystem 和驱动线程怎样协作

先分清两个经常被统称为“渲染线程”的角色：**调用 `Renderer::render()` 的线程负责组织渲染；`FEngine::loop` 所在线程负责执行后端命令。** 前者通常就是应用主线程，但不要求等同于操作系统的 UI 线程。JobSystem 的 worker 参与 CPU 计算，不是另一组随时可调用 Driver 的线程。

```text
应用 / 前端           beginFrame → renderInternal → renderJob → FrameGraph 执行 → endFrame
                                  │                │             │
                                  │ 分派 CPU 工作   │ 等依赖       │ 录制 DriverApi 命令
JobSystem             本地队列 ←───┘                │             ↓
                      worker 取任务 / 窃取 → 完成 ──┘       CircularBuffer
                                                               │ engine.flush() 发布区间
驱动线程              FEngine::loop → execute → waitForCommands ←┘
                                         │
                                         └→ CommandStream::execute → GL 调用 / Vulkan 录制与提交
GPU                   按图形 API 的提交、依赖和同步规则执行
```

这是依赖图，不是严格按帧排队的时序图。一帧可以多次发布命令，驱动可以在前端准备后续工作时消费较早的区间。不要把 `render()` 返回、Job 结束、驱动读完命令和 GPU 完成画等号。

### 1.1 启动与退出：先读 `filament/src/details/Engine.cpp`

| 源码 | 观察点 |
|---|---|
| [构造与 adopt，303–348](filament-src/filament/src/details/Engine.cpp#L303) | `FEngine` 持有 `mCommandBufferQueue` 和 `mJobSystem`；创建线程通过 `mJobSystem.adopt()` 加入任务系统，可以参与执行任务。 |
| [getJobSystemThreadPoolSize，365](filament-src/filament/src/details/Engine.cpp#L365) | `Config::jobSystemThreadCount > 0` 时使用配置值；否则从 `hardware_concurrency() - 2` 开始，至少 1，至多 `JobSystem::MAX_THREADS - 1`。这是本版选取池大小的逻辑，不是进程线程总数。 |
| [同步创建分支，187–224](filament-src/filament/src/details/Engine.cpp#L187) | 有线程时创建 `mDriverThread` 执行 `FEngine::loop`；创建方 `mDriverBarrier.await()`。无线程时当前线程直接创建 Platform 和 Driver。 |
| [FEngine::loop，938](filament-src/filament/src/details/Engine.cpp#L938) | 未注入 Platform 时调用工厂；`createDriver()` 后 `mDriverBarrier.latch()`，随后循环调用 `execute()`。初始化屏障不是每帧屏障。 |
| [FEngine::init，390](filament-src/filament/src/details/Engine.cpp#L390) | 用实际 Driver 和队列的 `CircularBuffer` 构造前端 `DriverApi`。这一步把命令生产端与消费端连接起来。 |
| [关闭，754–787](filament-src/filament/src/details/Engine.cpp#L754) | 发布剩余命令、`requestExit()`、等待驱动线程退出；创建线程最终通过 `emancipate()` 离开 JobSystem。 |

### 1.2 一帧在哪些位置并行，在哪里汇合？

1. [FRenderer::beginFrame](filament-src/filament/src/details/Renderer.cpp#L448) 决定是否开始这一帧。样例只有在返回 `true` 时才进入 `render()` / `endFrame()`。一帧可以有多个 View。
2. [renderInternal，800–821](filament-src/filament/src/details/Renderer.cpp#L800) 设置 `rootJob`，随后**直接调用** `renderJob(...)`。名字中有 Job 不表示把整个函数投给 worker。返回后按条件调用 `driver.flush()`，再 `engine.flush()`，最后 `js.runAndWait(rootJob)` 兜底，防止本次渲染的子任务逃出作用域。
3. [FView::prepare，739–875](filament-src/filament/src/details/View.cpp#L739) 是观察并行重叠的好例子。对可见光源的预处理用 `runAndRetain()` 发出，在需要结果时 `waitAndRelease()`；另有 `froxelizeLightsJob` 将局部光源分配到视锥网格，参见 [Froxelizer.cpp](filament-src/filament/src/Froxelizer.cpp) 和 [Renderer 中的等待点](filament-src/filament/src/details/Renderer.cpp#L1369)。
4. [RenderPass.cpp:207–231](filament-src/filament/src/RenderPass.cpp#L207) 读取 `FScene::RenderableSoa`，以可见对象数量为门槛：小批直接 `work()`，大批 `parallel_for + CountSplitter`，再 `runAndWait()`。继续看 [generateCommands](filament-src/filament/src/RenderPass.cpp#L517) 和 [sortCommands](filament-src/filament/src/RenderPass.cpp#L269)。这里生成的是**可以排序的绘制记录**，不是在多个 worker 中并发调用 `glDraw*`。
5. [FrameGraph::compile](filament-src/filament/src/fg/FrameGraph.cpp#L144) 处理 Pass 和资源依赖，[FrameGraph::execute](filament-src/filament/src/fg/FrameGraph.cpp#L254) 执行保留下来的 Pass。调用入口见 [Renderer.cpp:1836](filament-src/filament/src/details/Renderer.cpp#L1836)。Pass 里的 [RenderPass::Executor](filament-src/filament/src/RenderPass.cpp#L1002) 将状态绑定和 draw 写入后端命令流。FrameGraph 管渲染依赖，JobSystem 管 CPU 任务，两者不是同一张图。
6. [FRenderer::endFrame](filament-src/filament/src/details/Renderer.cpp#L602) 处理帧尾工作并再次发布命令。可在 `FEngine::flush()` 上统计一次实际帧内的调用次数。

**一个值得看的反例：** [FView::cullRenderables 的注释](filament-src/filament/src/details/View.cpp#L1414) 解释了为什么这段剔除不直接用 `parallel_for()`。数据对齐、向量化和任务调度成本会影响拆分决策。不要假定所有可见性计算都在工作线程上。

<a id="view-timeline"></a>
#### 1.2.1 两个 View 的时序：横向看重叠，纵向看先后

**同一前端线程依次调用 `render(A)` 和 `render(B)` 时，两个 `renderJob` 串行；每个 View 内的部分 CPU 工作可以并行；前端准备 B 时，驱动线程可以仍在处理 A。** 判断是否串行，先问清楚是在比较两次函数调用，还是比较两个 View 在不同处理阶段的工作。

```cpp
if (renderer->beginFrame(swapChain)) {
    renderer->render(viewA);  // 返回后才进入下一行，不等于 GPU 已画完 A
    renderer->render(viewB);
    renderer->endFrame();     // 两个 View 共用本次窗口帧的呈现机会
}
```

在[常规路径](filament-src/filament/src/details/Renderer.cpp#L772)中，假设两个 View 都有 Scene 和 Camera，且都正常完成渲染：这段代码调用两次 `renderInternal`，分别设置根 Job、直接调用一次 `renderJob`、构建并执行各自的 FrameGraph。`renderJob` 是前端函数，`rootJob` 才是 JobSystem 的任务对象。对应关系是**每次有效的 `render(view)` 调用**，不是 View 对象永久持有一个 Job。两个 View 即使共用 Scene，也可能因相机、图层、视口不同而需要不同的可见集合和命令。

下表展示一种可能的调度。**从上往下时间推进；同一行的不同线程可以同时工作。** 每行不是固定毫秒数，`—` 仅表示没有列出相关工作。为突出线程边界，假设光源任务已启用、命令生成达到并行门槛，且只画出每个 View 末尾的一次命令发布。

| 时间段 | 前端线程 | Worker 0 | Worker 1 | Worker 2 | 驱动线程 |
|---|---|---|---|---|---|
| T0 | `beginFrame`，准备 A | — | — | — | — |
| T1 | A：物体剔除 | A：光源剔除 | — | — | — |
| T2 | A：汇合后准备阴影 | A：灯光分格 | — | — | — |
| T3 | A：生成记录① | A：生成记录② | A：生成记录③ | A：生成记录④ | — |
| T4 | A：汇合、排序、执行图、发布命令、根任务收尾 | — | — | — | — |
| T5 | **B：场景准备** | — | — | — | **消费 A 的命令** |
| T6 | **B：物体剔除** | **B：光源剔除** | — | — | **消费 A 的命令** |
| T7 | B：汇合后准备阴影 | B：灯光分格 | — | — | 消费 A 的命令 |
| T8 | B：生成记录① | B：生成记录② | B：生成记录③ | B：生成记录④ | 消费 A 的命令 |
| T9 | B：汇合、排序、执行图、发布命令、根任务收尾 | — | — | — | — |
| T10 | `endFrame` | — | — | — | 消费 B 的命令 |

看 **T4 → T5**：只有 A 的前端调用返回，前端才能开始 B。再横看 **T6**：前端和 Worker 0 在处理 B 的不同数据，驱动线程却还在处理 A。这两件事不矛盾。实际调度还可能更早重叠，因为前端在一个 View 内也可以多次 `flush()`。

#### 1.2.2 三种并行，各自在哪里等待？

**任务并行（T1）：不同工作用不同数据。** [View.cpp:787–844](filament-src/filament/src/details/View.cpp#L787) 先派发光源任务，前端不等结果就继续剔除物体。箭头表示依赖，不指定具体 worker。

```text
                  ┌─ 前端：prepareVisibleRenderables ─┐
准备视锥和工作集 ─┤                                  ├─ 汇合 → prepareShadowing
                  └─ Job：prepareVisibleLights ──────┘
```

汇合点是 `waitAndRelease(prepareVisibleLightsJob)`。假设物体剔除 4 ms、光源剔除 3 ms，完全重叠时这段约为 `max(4, 3) = 4 ms`，而不是串行的 7 ms。实际还要计入任务派发、排队和同步成本。灯光分格是另一个 Job，结果可等到 [Prepare Color Passes](filament-src/filament/src/details/Renderer.cpp#L1369) 需要时再取。

**数据并行（T3）：相同工作处理不同区间。** [RenderPass.cpp:207–231](filament-src/filament/src/RenderPass.cpp#L207) 将可见 Renderable 范围拆分，分块生成 `RenderPass::Command`。①到④代表不同区间，不是固定四等分，也不绑定线程。`js.runAndWait()` 等待这些区间完成后，才可以对完整记录排序。等待期间[主线程可以执行队列中的任务](filament-src/libs/utils/src/JobSystem.cpp#L770)，所以主线程也可能生成一部分记录。

**流水线并行（T5–T8）：不同阶段处理不同批次。** `engine.flush()` 发布已录制的命令区间。驱动线程消费 A 时，前端不必等 A 的 GPU 工作结束便可继续准备 B。若队列可用空间不足，前端仍可能在 [CommandBufferQueue::flush](filament-src/filament/backend/src/CommandBufferQueue.cpp#L96) 等待驱动归还空间。

#### 1.2.3 为什么绘制记录可以并行生成，DriverApi 却不能并行写？

| 数据 | 谁写入 | 下一步 |
|---|---|---|
| `RenderPass::Command[]` | 前端与 worker 可分别写入互不重叠的区间 | 汇合、排序，得到绘制顺序。 |
| `CommandStream` | 前端的 [RenderPass::Executor](filament-src/filament/src/RenderPass.cpp#L1002) 顺序录制绑定与 draw；同一 [CircularBuffer 限单写者](filament-src/filament/backend/include/private/backend/CommandStream.h#L244) | 驱动线程消费已发布的命令。 |
| Vulkan 的 `VkCommandBuffer` | Vulkan 后端将绘制操作录入原生命令缓冲 | 提交 GPU 队列，按图形 API 的依赖和同步规则执行。 |

同一 View 的 `fg.compile()` 先于 `fg.execute()`，后者[依次遍历活动节点并调用回调](filament-src/filament/src/fg/FrameGraph.cpp#L254)。这是**前端录制顺序**，不能据此断言 GPU 上所有 Pass 都完全串行，也不能把两个 worker 生成记录理解成它们同时调用了 `glDraw*`。

#### 1.2.4 跨帧时，谁在处理哪一帧？

| 可能的重叠窗口 | 前端与 JobSystem | 驱动线程 | GPU |
|---|---|---|---|
| T0 | 准备第 1 帧 | — | — |
| T1 | 准备第 2 帧 | 处理第 1 帧命令 | — |
| T2 | 准备第 3 帧 | 处理第 2 帧命令 | 执行第 1 帧工作 |

这是为了说明重叠关系，并不表示 Filament 固定落后两帧。命令可以分段提交，GPU 也可能在前端还没结束同一帧时就开始执行。命令队列空间限制前端能写入多少未消费命令；[FrameSkipper](filament-src/filament/src/FrameSkipper.cpp#L50) 则检查较早帧的 Fence，必要时建议跳帧。两者控制的不是同一个等待点。

### 1.3 JobSystem 本身怎么实现？

接口在 [libs/utils/include/utils/JobSystem.h](filament-src/libs/utils/include/utils/JobSystem.h)，队列在 [WorkStealingDequeue.h](filament-src/libs/utils/include/utils/WorkStealingDequeue.h)，实现集中在 [libs/utils/src/JobSystem.cpp](filament-src/libs/utils/src/JobSystem.cpp)。建议按下表顺序阅读，而不是从文件头顺读。

| 入口 | 要跟踪的行为 |
|---|---|
| [创建 worker，274](filament-src/libs/utils/src/JobSystem.cpp#L274)、[loop，614](filament-src/libs/utils/src/JobSystem.cpp#L614)、[adopt，827](filament-src/libs/utils/src/JobSystem.cpp#L827) | 区分池创建的线程和注册进来的外部线程，观察 `ThreadState`。 |
| [run，730](filament-src/libs/utils/src/JobSystem.cpp#L730)、[put，433](filament-src/libs/utils/src/JobSystem.cpp#L433) | Job 被放入队列，等待执行；不是每个 Job 创建一个线程。 |
| [execute，587](filament-src/libs/utils/src/JobSystem.cpp#L587)、[steal，526](filament-src/libs/utils/src/JobSystem.cpp#L526) | 先 `pop(state)`，本地无任务再尝试从其他线程窃取；运行 `job->function`，然后 `finish(job)`。 |
| [finish 附近，653](filament-src/libs/utils/src/JobSystem.cpp#L653) | 跟踪 `runningJobCount` 和父任务的完成传播。父任务自身函数返回不代表所有子任务都完成。 |
| [runAndRetain / waitAndRelease，761–818](filament-src/libs/utils/src/JobSystem.cpp#L761) | 保留任务引用后可以先做别的事。等待结果时仍尝试 `execute(state)` 帮忙，没活时才考虑休眠；因此 worker 函数断点也可能命中主线程。 |

### 1.4 五种看似相同的“等待”

| 操作 | 实际边界 |
|---|---|
| `js.runAndWait(job)` | 等指定 CPU 任务及其依赖的子任务，不等待 GPU。 |
| `driver.flush()` | 向 DriverApi 录制后端 flush 操作。别与下一行混淆。 |
| [FEngine::flush](filament-src/filament/src/details/Engine.cpp#L881) | [flushCommandBuffer](filament-src/filament/src/details/Engine.cpp#L1021) 调用 `purge()` 和队列 `flush()`，发布已写入区间。通常不等 GPU，但缓冲空间不足会产生背压；无线程构建由当前线程 `execute()` 排空。 |
| [CommandBufferQueue::releaseBuffer](filament-src/filament/backend/src/CommandBufferQueue.cpp#L187) | 驱动消费完这一段 CPU 命令存储，可回收队列空间；不表示 GPU 已画完或所有上传源都可立即复用。 |
| [FEngine::flushAndWait](filament-src/filament/src/details/Engine.cpp#L901) | 先发 `finish()`，有线程时再通过 Fence 的 `FLUSH` 等待。看 [GL finish](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L4717) 和 [Vulkan finish](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp#L684)。这是强同步，带超时版本须检查返回值，不建议逐帧调用。 |

另有 [Config::asynchronousMode](filament-src/filament/include/filament/Engine.h#L465) 控制显式异步操作，默认 `NONE`。它与常规的前端/驱动命令队列是两件事；使用前检查 `isAsynchronousModeEnabled()`。

<a id="backend"></a>
## 2. 同一条 draw 如何接到 OpenGL、Vulkan、Metal？

**先看这个只有一行的定义：** [DriverApiForward.h:24](filament-src/filament/backend/include/backend/DriverApiForward.h#L24) 中 `using DriverApi = CommandStream;`。因此 `driver.draw2(...)` 中的 `driver` 很可能是命令记录器，不是 `OpenGLDriver`。理解这一点比先读巨大的后端实现更有用。

### 2.1 三层职责

| 层次 | 文件 | 解决什么问题 |
|---|---|---|
| 平台与设备接入 | [PlatformFactory.cpp:93](filament-src/filament/backend/src/PlatformFactory.cpp#L93)、[Platform.h](filament-src/filament/backend/include/backend/Platform.h) | 按编译开关、OS、`Backend` 选具体 Platform，接入原生窗口、上下文或 surface。用户也可注入 Platform。 |
| 统一图形命令 | [DriverEnums.h](filament-src/filament/backend/include/backend/DriverEnums.h)、[DriverAPI.inc](filament-src/filament/backend/include/private/backend/DriverAPI.inc)、[CommandStream.h](filament-src/filament/backend/include/private/backend/CommandStream.h#L212) | 统一枚举、资源句柄和操作签名；从同一份 API 清单生成录制与分发代码。 |
| 具体后端 | [OpenGLDriver.cpp](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp)、[VulkanDriver.cpp](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp)、[MetalDriver.mm](filament-src/filament/backend/src/metal/MetalDriver.mm) | 将统一操作映射为 GL 状态和调用、Vulkan 管线和命令缓冲、Metal encoder 等。 |

在 Windows 上重点比较 [PlatformWGL.cpp](filament-src/filament/backend/src/opengl/platforms/PlatformWGL.cpp) 与 [VulkanPlatformWindows.cpp](filament-src/filament/backend/src/vulkan/platform/VulkanPlatformWindows.cpp)。Vulkan 共享的设备创建逻辑见 [VulkanPlatform::createDriver](filament-src/filament/backend/src/vulkan/platform/VulkanPlatform.cpp#L661)。本版本 Windows 走 `Backend::DEFAULT` 且由内置工厂选择时，编入 `FILAMENT_DRIVER_SUPPORTS_VULKAN` 则默认选 Vulkan，否则选 OpenGL；这不是运行时逐个检测失败再回退。工厂还包含条件编译的 WebGPU 和 NOOP 路径。

### 2.2 为什么找不到普通的 `DriverApi::draw2` 实现？

[DriverAPI.inc:692](filament-src/filament/backend/include/private/backend/DriverAPI.inc#L692) 是用宏表达的 API 清单。不同位置重新定义宏并包含同一清单，实现声明、录制、分发的一致性。看 [CommandStream.h:212–243](filament-src/filament/backend/include/private/backend/CommandStream.h#L212) 的三个宏：

| 类别 | 例子 | 实现 |
|---|---|---|
| `DECL_DRIVER_API` | `draw2`、`updateBufferObject` | `allocateCommand` 取得空间，placement new 构造命令，存放分发入口和参数，交给消费端。 |
| `DECL_DRIVER_API_SYNCHRONOUS` | [isTextureFormatSupported](filament-src/filament/backend/include/private/backend/DriverAPI.inc#L410) | 当前调用直接经 `mDriver` 返回查询结果；并不意味着先排空前面所有命令。 |
| `DECL_DRIVER_API_RETURN` | [createVertexBuffer](filament-src/filament/backend/include/private/backend/DriverAPI.inc#L193) | 先执行 `methodS()` 获取返回值，再把返回值连同实参放进 `methodR` 命令。对照 [OpenGLDriver::createVertexBufferS](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L671) 与 [createVertexBufferR](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L823)。拿到句柄不等于设备资源已完成初始化。 |

### 2.3 一次索引绘制的完整跟踪路线

```text
前端线程
  RenderPass::Executor::execute
    → bindPipeline / 绑定几何和描述符 / draw2(offset, count, instanceCount)
    → CommandStream 分配命令，保存参数和 dispatcher 函数入口
    → CommandBufferQueue::flush 发布一段命令
------------------------- 线程边界 -------------------------
驱动线程
  FEngine::loop → FEngine::execute → waitForCommands
    → CommandStream::execute(item.begin) → p = p->execute(driver)
    → ConcreteDispatcher<具体 Driver> → 具体 Driver::draw2
    → 返回后 releaseBuffer(item)
```

| 断点 | 观察什么 |
|---|---|
| [RenderPass.cpp:1206–1236](filament-src/filament/src/RenderPass.cpp#L1206) | 索引绘制走 `draw2`，非索引走 `drawArrays`。只在 `draw()` 上打断点可能一直不中。 |
| [CommandBufferQueue.cpp:96–187](filament-src/filament/backend/src/CommandBufferQueue.cpp#L96) | `flush` 发布区间、空闲空间不足时的等待、`waitForCommands` 和 `releaseBuffer`。 |
| [FEngine::execute:1659](filament-src/filament/src/details/Engine.cpp#L1659) | 取出一批区间，每段调用 `driver.execute(item.begin)`，处理错误与回收。 |
| [CommandStream.cpp:88](filament-src/filament/backend/src/CommandStream.cpp#L88)、[CommandStreamDispatcher.h:50–83](filament-src/filament/backend/src/CommandStreamDispatcher.h#L50) | 沿 `p->execute(d)` 追函数指针；模板把命令参数解包，调用具体 Driver 的成员函数。跨线程后调用栈不会回到 `Renderer::render()`。 |
| [OpenGLDriver::draw2:5154](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L5154) | 常规路径走 `glDrawElementsInstanced`；另有 GLES2 特化。 |
| [VulkanDriver::draw2:3106](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp#L3106) | `vkCmdDrawIndexed` 只是录入原生命令缓冲；真正队列提交另见 [VulkanCommands.cpp:227](filament-src/filament/backend/src/vulkan/VulkanCommands.cpp#L227) 的 `vkQueueSubmit`。 |
| [MetalDriver.mm:2690](filament-src/filament/backend/src/metal/MetalDriver.mm#L2690) | `currentRenderPassEncoder` 接收 `drawIndexedPrimitives`。 |

**区分三种 command：** `RenderPass::Command` 是可排序的渲染记录；`CommandStream` 是跨 CPU 线程传递的后端 API 调用；`VkCommandBuffer` 是 Vulkan 原生命令缓冲。三者对应不同生命周期，不能拿前一种的数量直接推算 GPU 提交次数。

<a id="upload"></a>
### 2.4 追踪一次已有 VertexBuffer 的局部更新

1. 从公开接口 `VertexBuffer::setBufferAt()` 开始，记录目标 slot、字节偏移和源数据大小。这里跟踪普通更新路径，不是显式的 `setBufferAtAsync()`。
2. 在统一的 Engine 调用线程合并更新。看 [Engine 的线程安全约定](filament-src/filament/include/filament/Engine.h#L163) 和 [CommandStream 的单写者说明](filament-src/filament/backend/include/private/backend/CommandStream.h#L244)。调用 `JobSystem::adopt()` 不会使 Engine 变成可并发写入的对象。
3. 普通内部 Buffer 路径：[FVertexBuffer::setBufferAt:430](filament-src/filament/src/details/VertexBuffer.cpp#L430) 校验 slot、**字节偏移 4 字节对齐**、创建状态和容量，然后 `getDriverApi().updateBufferObject(..., std::move(buffer), byteOffset)`。启用外部 BufferObject 时不能照搬此路径。
4. 从 [DriverAPI.inc:484](filament-src/filament/backend/include/private/backend/DriverAPI.inc#L484) 跨队列追到 [OpenGLDriver::updateBufferObject](filament-src/filament/backend/src/opengl/OpenGLDriver.cpp#L3491) 或 [VulkanDriver::updateBufferObject](filament-src/filament/backend/src/vulkan/VulkanDriver.cpp#L2142)。提交后保持上传源有效，按 [BufferDescriptor](filament-src/filament/backend/include/backend/BufferDescriptor.h) 的释放回调归还内存；回调代表不再需要该源数据，不代表帧已经显示。
5. 只改已有容量内的顶点内容，通常不需要重新 `RenderableManager::Builder::build()`。绘制范围变化时更新 `setGeometryAt()`，几何超出原保守包围盒时更新 `setAxisAlignedBoundingBox()`。避免每次小更新后 `flushAndWait()`，否则 CPU/GPU 重叠会被人为打断。

<a id="pbr"></a>
## 3. PBR：把 `metallic`、`roughness` 从 C++ 跟到一个像素

### 3.1 两条路径在 GPU 汇合

```text
材质构建：.mat → matc / filamat → 生成着色器变体和参数布局 → 材质包
运行时：  Material::Builder.package → MaterialInstance::setParameter → commit → 参数绑定
像素：    material(inputs) → getPixelParams → evaluateIBL / evaluateDirectionalLight → surfaceShading
```

- [hellopbr.cpp:74–84](filament-src/samples/hellopbr.cpp#L74)：`baseColor = 0.8`（线性），`metallic = 1`，`roughness = 0.4`，`reflectance = 0.5`。对应 [samples/materials/aiDefaultMat.mat:26–30](filament-src/samples/materials/aiDefaultMat.mat#L26) 将 `materialParams` 写到 `MaterialInputs`。**C++ 参数名并不自动启用 PBR，关键在于 `.mat` 如何使用它。**
- 运行时看 [FMaterialInstance::setParameterImpl](filament-src/filament/src/details/MaterialInstance.cpp#L324)、[commit](filament-src/filament/src/details/MaterialInstance.cpp#L224)。修改普通 uniform 参数不是重新运行 `matc`。
- 构建时看 [tools/matc/src/main.cpp](filament-src/tools/matc/src/main.cpp) → [MaterialBuilder.cpp](filament-src/libs/filamat/src/MaterialBuilder.cpp#L910) → [ShaderGenerator::createSurfaceFragmentProgram](filament-src/libs/filamat/src/shaders/ShaderGenerator.cpp#L544) → [GLSLPostProcessor::process](filament-src/libs/filamat/src/GLSLPostProcessor.cpp#L670)。目标后端决定 GLSL、SPIR-V、MSL 等处理路径。统一 Driver 只解决 API 调用问题，Shader 也需要对应后端的产物。
- 片元入口见 [surface_main.fs:54](filament-src/shaders/src/surface_main.fs#L54)，沿 `material(inputs)`、[evaluateMaterial](filament-src/shaders/src/surface_shading_lit.fs#L318)、[evaluateLights](filament-src/shaders/src/surface_shading_lit.fs#L266)、[getPixelParams](filament-src/shaders/src/surface_shading_lit.fs#L237) 阅读。`.fs` 是生成最终着色器的源码片段，实际分支取决于材质特性、质量和变体宏。

### 3.2 金属度控制颜色如何分给漫反射和镜面反射

先看 [getCommonPixelParams](filament-src/shaders/src/surface_shading_lit.fs#L24) 的分支，再看 [surface_material.fs:17–39](filament-src/shaders/src/surface_material.fs#L17)。标准 metallic/roughness、无 IOR 覆盖和额外 specular 扩展时，核心关系为：

```glsl
// 归纳自 computeDiffuseColor / computeDielectricF0 / computeF0
vec3 diffuseColor = baseColor.rgb * (1.0 - metallic);
float dielectricF0 = 0.16 * reflectance * reflectance;
vec3 F0 = mix(vec3(dielectricF0), baseColor.rgb, metallic);
```

`F0` 是正入射反射率，不是最终像素。`reflectance = 0.5` 得到 `0.04`；注意 `computeF0()` 第三个参数已是换算后的反射率，不要再平方一次。

| 保持样例的线性灰色 0.8 | 漫反射颜色（每通道） | F0（每通道） |
|---|---:|---:|
| `metallic = 0` | 0.8 | 0.04 |
| `metallic = 0.5` | 0.4 | 0.42 |
| `metallic = 1` | 0 | 0.8 |

这解释了两个常见现象：样例默认全金属时，只改 `reflectance` 基本看不到变化；没有明亮环境反射且视角偏离直射高光时，金属可能很暗。中间金属度可以表示混合覆盖，不是独立的亮度旋钮。

### 3.3 粗糙度改变高光分布，也影响环境反射

[ getRoughnessPixelParams ](filament-src/shaders/src/surface_lighting.fs#L166) 读取感知粗糙度，处理材质分支、可选镜面抗锯齿和下限，再经 [perceptualRoughnessToRoughness](filament-src/shaders/src/surface_material.fs#L37) 平方。忽略额外修正时，样例 `0.4 → α = 0.16`。有些 BRDF 项内部还需要 `α²`，不要把材质输入预先平方后再传进去。

从 [surface_shading_model_standard.fs:74–100](filament-src/shaders/src/surface_shading_model_standard.fs#L74) 的 `isotropicLobe()` 入手，比直接推完整 BRDF 容易：

```glsl
float D = distribution(roughness, NoH, h);
float V = visibility(roughness, NoV, NoL);
vec3  F = fresnel(f0, LoH);
return (D * V) * F;
```

| 项 | 实现 | 看图时怎么理解 |
|---|---|---|
| D | [D_GGX](filament-src/shaders/src/surface_brdf.fs#L54) | 微表面法线分布。粗糙度增加通常使高光更宽、峰值更低。 |
| V | [Smith GGX 与快速近似](filament-src/shaders/src/surface_brdf.fs#L102)、[选择分支](filament-src/shaders/src/surface_brdf.fs#L301) | 微表面遮蔽与掩蔽，已包含相应归一化因子。这里的 visibility **不是**场景阴影。 |
| F | [surface_brdf.fs](filament-src/shaders/src/surface_brdf.fs) 中 `F_Schlick` / `fresnel` | 角度相关的反射颜色，正入射附近从 F0 出发。 |
| 漫反射与合成 | [diffuse](filament-src/shaders/src/surface_brdf.fs#L390)、[surfaceShading](filament-src/shaders/src/surface_shading_model_standard.fs#L131) | 结合漫反射、镜面、能量补偿、光色、强度、`NoL` 和可见性；`D*V*F` 只是镜面项。 |

记号：`N` 法线，`V` 视线方向，`L` 指向光源，`H = normalize(V + L)`；`NoL` 表示 `N·L`。代码中局部标量 `V` 也用作 visibility，须按上下文区分。

[ evaluateIBL ](filament-src/shaders/src/surface_light_indirect.fs#L738) 是另一条重要路径：观察预过滤环境反射、粗糙度相关采样和 DFG。不要只看太阳直射就判断金属是否正确。局部点光和聚光另见 [surface_light_punctual.fs](filament-src/shaders/src/surface_light_punctual.fs)。

<a id="sun"></a>
## 4. SUN：从 LightManager 到太阳高光、天空圆盘和阴影

### 4.1 CPU 数据路径

1. [hellopbr.cpp:95](filament-src/samples/hellopbr.cpp#L95)：创建 `Type::SUN`，照度 `110000 lux`，方向 `(0.7, -1, -0.8)`，角半径 `1.9°`，`castShadows(false)`。单位见 [LightManager.h:642](filament-src/filament/include/filament/LightManager.h#L642) 和 [sunAngularRadius](filament-src/filament/include/filament/LightManager.h#L749)。角半径不是直径，也不是点光源的世界空间半径。
2. [组件构建](filament-src/filament/src/components/LightManager.cpp#L215) 保存 SUN 参数。运行时 [setSunAngularRadius](filament-src/filament/src/LightManager.cpp#L121) 将度转为弧度，再交给 [FLightManager](filament-src/filament/src/components/LightManager.cpp#L502)。
3. [Scene.cpp:480–527](filament-src/filament/src/details/Scene.cpp#L480) 收集方向光，按强度降序选主光，相同强度按较小 Entity ID 优先。此版本支持配置 `enableMultipleDirectionalLights`；额外方向光不走主光阴影和太阳圆盘路径。若场景里有更强的普通方向光，先确认 SUN 是否还是主光。
4. [View.cpp:586–588](filament-src/filament/src/details/View.cpp#L586) 将场景空间方向、曝光和主方向光交给 [ColorPassDescriptorSet::prepareDirectionalLight](filament-src/filament/src/ds/ColorPassDescriptorSet.cpp#L308)，其结果供 Shader 的 `frameUniforms` 使用。

| uniform | CPU 写入含义 | 调试重点 |
|---|---|---|
| `lightDirection` | `-sceneSpaceDirection` | 光线传播方向与着色点指向光源的方向相反。查看 Shader 的 `NoL` 时不要重复取反。 |
| `lightColorIntensity.rgb` | 线性灯光颜色 | 样例先把 sRGB 转线性。 |
| `lightColorIntensity.w` | `intensity * exposure` | 已乘曝光，不是原始 lux。比较材质时固定曝光。 |
| `sun.xy` | `cos(radius), sin(radius)` | 有效太阳的圆盘角范围。 |
| `sun.zw` | 光晕区间缩放、衰减参数 | 普通方向光或无有效太阳时 `w = -1`，作为禁用标记。 |

### 4.2 四个容易混淆的效果

| 效果 | 源码入口 | 判断依据 |
|---|---|---|
| 物体受到直射光 | [getDirectionalLight / evaluateDirectionalLight](filament-src/shaders/src/surface_light_directional.fs#L23) | 方向光衰减设为 1，计算 `NoL`，检查对象与灯光 channel，再参与 `surfaceShading()`。 |
| 光滑金属上的太阳高光 | [sampleSunAreaLight](filament-src/shaders/src/surface_light_directional.fs#L5) | `FILAMENT_QUALITY >= FILAMENT_QUALITY_HIGH` 时，按反射方向在太阳圆盘内或边缘取代表光向；其他路径退回方向光。角半径不是材质 roughness。 |
| 抬头看到太阳和光晕 | [skybox.mat:49–57](filament-src/filament/src/materials/skybox.mat#L49) | 天空材质检查 `showSun` 和 `sun.w`。场景有 SUN 不等于背景自动画出圆盘；天空背景也不等同于 IBL。 |
| 地面投影 | [ShadowMapManager.cpp](filament-src/filament/src/ShadowMapManager.cpp)、[方向光阴影采样](filament-src/shaders/src/surface_light_directional.fs#L59) | 查阴影 Pass、级联选择和 shadow map 可见性。样例的灯光与模型投影都关了，做实验要同时检查灯光、投射物、接收面和 View 设置。 |

## 5. 建议实际做的三次实验

1. **看线程切换。** Debug 构建跑 `hellopbr`，在 `FRenderer::renderInternal`、`JobSystem::execute`、`FEngine::execute`、所选后端 `draw2` 记录线程 ID。用大量独立可见 Renderable 再跑一次，与单模型对比 `RenderPass.cpp:224` 附近的分支。单个模型顶点很多并不等于可见 Renderable 很多。
2. **看顶点上传。** 对已有 VertexBuffer 修改一段顶点，在 `FVertexBuffer::setBufferAt`、`CommandBufferQueue::flush`、后端 `updateBufferObject` 和释放回调处分别记录偏移、大小、线程和时间。先区分等待队列空间与后端执行时间，再决定是否合并脏区间。
3. **看材质与太阳。** 固定相机、曝光、环境和色调映射，先切换 `metallic = 0 / 1`，再扫描 `roughness = 0.1 / 0.4 / 0.9`。最后固定材质，在高质量变体下对比 SUN 与 DIRECTIONAL，单独开关天空 `showSun`。C++ 断点只能跟到参数准备；要看实际片元变体和绑定数据，用 RenderDoc 抓 Vulkan 或支持的 OpenGL 帧。

### 版本变化后重新定位

在仓库根目录执行（`rg` 为 ripgrep）：

```sh
rg -n 'FEngine::(loop|execute|flushCommandBuffer)|mJobSystem.adopt' filament/src/details/Engine.cpp
rg -n 'runAndRetain|waitAndRelease|runAndWait|parallel_for' filament/src/details/View.cpp filament/src/RenderPass.cpp
rg -n 'using DriverApi =|DECL_DRIVER_API_N\(draw2|::draw2\(|vkCmdDrawIndexed|glDrawElementsInstanced' filament/backend
rg -n 'getCommonPixelParams|computeDielectricF0|perceptualRoughnessToRoughness|isotropicLobe' shaders/src
rg -n 'prepareDirectionalLight|sampleSunAreaLight|frameUniforms.sun|enableMultipleDirectionalLights' filament/src shaders/src
```

补充阅读：[JobSystem 单测](filament-src/libs/utils/test/test_JobSystem.cpp) · [CommandBufferQueue 单测](filament-src/filament/backend/test/test_CommandBufferQueue.cpp) · [完整 PBR 样例](filament-src/samples/sample_full_pbr.cpp) · [阴影样例](filament-src/samples/shadowtest.cpp)。
