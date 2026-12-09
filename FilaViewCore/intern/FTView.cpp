#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/DebugRegistry.h>
#include <filament/RenderableManager.h>
#include <filament/TransformManager.h>
#include <algorithm>
#include <cmath>
#include <limits>

#include <utils/Entity.h>
#include <utils/EntityManager.h>

#include "FTView.h"
#include "FTScene.h"
#include "ViewAxis.h"
#include "node/Node.h"

using namespace filament;

namespace fv {

void FTView::lookAt(const tg::vec3d &eye, const tg::vec3d &target, const tg::vec3d &up)
{
  _view->getCamera().lookAt({eye.x(), eye.y(), eye.z()}, {target.x(), target.y(), target.z()}, {up.x(), up.y(), up.z()});
}

void FTView::pick(int x, int y, const std::function<void(uint32_t)> &callback)
{
  auto completion = std::make_shared<std::function<void(const View::PickingQueryResult &)>>(
      [scene = _scene, callback](const View::PickingQueryResult &result) {
        auto node = scene->findNode(result.renderable.getId());
        if (callback)
          callback(node ? node->id() : 0);
      });
  _view->pick(x, y, [completion](const View::PickingQueryResult &result) { (*completion)(result); });
}

bool FTView::bounds(int id, tg::vec3d &minimum, tg::vec3d &maximum)
{
  using namespace filament::math;
  auto node = _scene->node(id);
  if (!node)
    return false;
  auto &rm = _engine->getRenderableManager();
  auto &tm = _engine->getTransformManager();
  float3 lower(std::numeric_limits<float>::max());
  float3 upper(std::numeric_limits<float>::lowest());
  bool found = false;
  for (auto id : node->entities()) {
    auto entity = utils::Entity::import(id);
    auto instance = rm.getInstance(entity);
    if (!instance)
      continue;
    const auto &bounds = rm.getAxisAlignedBoundingBox(instance);
    auto transform = tm.getInstance(entity);
    const mat4f world = transform ? tm.getWorldTransform(transform) : mat4f();
    for (int i = 0; i < 8; ++i) {
      const float3 signs{i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f};
      auto point = (world * float4(bounds.center + bounds.halfExtent * signs, 1)).xyz;
      lower = min(lower, point);
      upper = max(upper, point);
    }
    found = true;
  }
  if (!found)
    return false;
  minimum = tg::vec3d(lower.x, lower.y, lower.z);
  maximum = tg::vec3d(upper.x, upper.y, upper.z);
  return true;
}

bool FTView::framing(int id, tg::vec3d &center, double &distance)
{
  tg::vec3d lower, upper;
  if (!bounds(id, lower, upper)) return false;
  center = (lower + upper) * 0.5;
  const auto &camera = _view->getCamera();
  const auto projection = camera.getProjectionMatrix();
  const double scale = std::min(std::abs(projection[0][0]), std::abs(projection[1][1]));
  const double radius = tg::length((upper - lower) * 0.5);
  distance = std::max(radius * 1.1 * std::sqrt(1 + scale * scale), radius + camera.getNear() * 2);
  return true;
}

FTView::FTView()
  : TView()
{
}

FTView::~FTView()
{
  _viewAxis.reset();
  if (_engine && _skyView) {
    const auto entity = _skyView->getCamera().getEntity();
    _engine->destroy(_skyView);
    _engine->destroyCameraComponent(entity);
    utils::EntityManager::get().destroy(entity);
  }
  if (_engine && _view) {
    const auto entity = _view->getCamera().getEntity();
    _engine->destroy(_view);
    _engine->destroyCameraComponent(entity);
    utils::EntityManager::get().destroy(entity);
  }
}

void FTView::render(filament::Renderer *renderer)
{
  if (_skyView) {
    _skyView->getCamera().setModelMatrix(_view->getCamera().getModelMatrix());
    renderer->render(_skyView);
  }
  renderer->render(_view);
  renderAxis(renderer);
}

void FTView::renderAxis(filament::Renderer *renderer)
{
  const auto &vp = _view->getViewport();
  _viewAxis->update(_view->getCamera().getViewMatrix(), vp.width, vp.height, vp.left, vp.bottom);
  _viewAxis->render(*renderer);
}

void FTView::setDisplayScale(float scale)
{
  if (_viewAxis)
    _viewAxis->setDisplayScale(scale);
}

void FTView::realize(filament::Engine *engine)
{
  _engine = engine;
  _view = engine->createView();
  _viewAxis = std::make_unique<ViewAxis>(*engine);

  {
    _view->setBloomOptions(filament::BloomOptions{.enabled = false});
    _view->setAmbientOcclusionOptions(filament::AmbientOcclusionOptions{.enabled = false});

    _view->setDithering(filament::Dithering::NONE);
    _view->setTemporalAntiAliasingOptions(filament::TemporalAntiAliasingOptions{.enabled = false});

    _view->setMultiSampleAntiAliasingOptions(filament::MultiSampleAntiAliasingOptions{.enabled = false});

    _view->setAntiAliasing(filament::AntiAliasing::NONE);

    _view->setPostProcessingEnabled(true);
  }

  _view->setShadowingEnabled(false);
  _view->setVisibleLayers(FTScene::skyboxLayer, 0);
  _view->setBlendMode(View::BlendMode::TRANSLUCENT);

  utils::Entity cam_ent;
  utils::EntityManager &em = utils::EntityManager::get();
  em.create(1, &cam_ent);
  auto *camera = engine->createCamera(cam_ent);
  camera->setExposure(16.0f, 1 / 125.0f, 100.0f);
  _view->setCamera(camera);

  if (_scene) {
    _scene->initialize(engine);
    _view->setScene(*_scene);
    if (_scene->filaScene()->getSkybox()) {
      _skyView = engine->createView();
      auto *skyCamera = engine->createCamera(em.create());
      skyCamera->setExposure(16.0f, 1 / 125.0f, 100.0f);
      _skyView->setCamera(skyCamera);
      _skyView->setScene(*_scene);
      _skyView->setVisibleLayers(0xff, FTScene::skyboxLayer);
      _skyView->setShadowingEnabled(false);
      _skyView->setDithering(filament::Dithering::NONE);
      _skyView->setAntiAliasing(filament::AntiAliasing::NONE);
    }
  }
  resetProjection();
}

void FTView::setScene(const std::shared_ptr<FTScene> &scene)
{
  _scene = scene;
  if (_view && scene->filaScene()) {
    _view->setScene(scene->filaScene());
    if (_skyView)
      _skyView->setScene(scene->filaScene());
  }
}

void FTView::setOrthographic(bool enabled, double distance)
{
  _orthographic = enabled;
  _orthoDistance = distance;
  resetProjection();
}

void FTView::resetProjection()
{
  if (_view == nullptr)
    return;
  static constexpr const float SENSOR_SIZE = 0.024f; // 24mm
  auto &vp = _view->getViewport();
  if (vp.width == 0 || vp.height == 0)
    return;

  double const h = (0.5 * _near) * ((SENSOR_SIZE * 1000.0) / 35.0);
  double const w = h * vp.width / vp.height;
  if (_skyView)
    _skyView->getCamera().setProjection(Camera::Projection::PERSPECTIVE, -w, w, -h, h, _near, _far);

  if (_orthographic) {
    const double halfHeight = h * _orthoDistance / _near;
    const double halfWidth = halfHeight * vp.width / vp.height;
    _view->getCamera().setProjection(Camera::Projection::ORTHO, -halfWidth, halfWidth, -halfHeight, halfHeight, _near, _far);
    return;
  }

  _view->getCamera().setProjection(Camera::Projection::PERSPECTIVE, -w, w, -h, h, _near, _far);
}

void FTView::release() {}

void FTView::setViewport(int x, int y, uint32_t width, uint32_t height)
{
  _viewport.set(x, y, width, height);

  if (_view) {
    _view->setViewport({x, y, width, height});
    if (_skyView)
      _skyView->setViewport({x, y, width, height});
  }

  resetProjection();
}

} // namespace fv
