#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <utils/EntityManager.h>

#include "ViewAxis.h"
#include "pcv_mat.h"

using namespace filament;
using namespace filament::math;

namespace fv {
namespace {
constexpr uint32_t capacity = 4096;
constexpr float navigateSize = 80.0f;
constexpr float handleSize = 0.20f;
constexpr float edgeOffset = 10.0f;
} // namespace

ViewAxis::ViewAxis(Engine &engine)
  : _engine(engine)
{
  _view = engine.createView();
  _scene = engine.createScene();
  _cameraEntity = utils::EntityManager::get().create();
  _entity = utils::EntityManager::get().create();
  _camera = engine.createCamera(_cameraEntity);
  _camera->lookAt({0, 0, 1}, {0, 0, 0}, {0, 1, 0});
  _camera->setProjection(Camera::Projection::ORTHO, 0, 1, 0, 1, 0.1, 10);
  _view->setCamera(_camera);
  _view->setScene(_scene);
  _view->setPostProcessingEnabled(false);
  _view->setShadowingEnabled(false);
  _view->setBlendMode(View::BlendMode::TRANSLUCENT);
  _material = Material::Builder().package(PCV_MAT_VIEWAXIS_DATA, PCV_MAT_VIEWAXIS_SIZE).build(engine);
  _instance = _material->createInstance();
  _vertices = VertexBuffer::Builder()
                .vertexCount(capacity)
                .bufferCount(1)
                .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT2, offsetof(Vertex, position), sizeof(Vertex))
                .attribute(VertexAttribute::COLOR, 0, VertexBuffer::AttributeType::FLOAT4, offsetof(Vertex, color), sizeof(Vertex))
                .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2, offsetof(Vertex, local), sizeof(Vertex))
                .attribute(VertexAttribute::UV1, 0, VertexBuffer::AttributeType::FLOAT2, offsetof(Vertex, shape), sizeof(Vertex))
                .build(engine);
  _indices = IndexBuffer::Builder().indexCount(capacity).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
  auto *indices = new uint16_t[capacity];
  for (uint32_t i = 0; i < capacity; ++i)
    indices[i] = uint16_t(i);
  _indices->setBuffer(
    engine, IndexBuffer::BufferDescriptor(indices, capacity * sizeof(uint16_t), [](void *data, size_t, void *) { delete[] static_cast<uint16_t *>(data); }));
  RenderableManager::Builder(1)
    .boundingBox({{0, 0, -1}, {1, 1, 1}})
    .culling(false)
    .castShadows(false)
    .receiveShadows(false)
    .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, _vertices, _indices, 0, 0)
    .material(0, _instance)
    .build(engine, _entity);
  _scene->addEntity(_entity);
}

ViewAxis::~ViewAxis()
{
  _engine.destroy(_entity);
  _engine.destroy(_vertices);
  _engine.destroy(_indices);
  _engine.destroy(_instance);
  _engine.destroy(_material);
  _engine.destroy(_view);
  _engine.destroy(_scene);
  _engine.destroyCameraComponent(_cameraEntity);
  utils::EntityManager::get().destroy(_entity);
  utils::EntityManager::get().destroy(_cameraEntity);
}

void ViewAxis::quad(float2 center, float2 right, float2 up, float2 extent, float2 shape, float4 color)
{
  for (auto corner : {float2{-1, -1}, float2{1, -1}, float2{1, 1}, float2{-1, -1}, float2{1, 1}, float2{-1, 1}}) {
    const float2 local = corner * extent;
    _geometry.push_back({center + right * local.x + up * local.y, color, local, shape});
  }
}

void ViewAxis::line(float2 a, float2 b, float thickness, float4 color)
{
  const float2 delta = b - a;
  const float magnitude = std::sqrt(delta.x * delta.x + delta.y * delta.y);
  if (magnitude < 0.001f)
    return;
  const float2 direction = delta / magnitude;
  const float2 halfSize{magnitude * 0.5f, thickness * 0.5f};
  quad((a + b) * 0.5f, direction, {-direction.y, direction.x}, halfSize + float2{1, 1}, {-halfSize.x, halfSize.y}, color);
}

void ViewAxis::circle(float2 center, float radius, float4 color) { quad(center, {1, 0}, {0, 1}, float2{radius + 1, radius + 1}, {radius, -1}, color); }

void ViewAxis::update(const mat4 &rotation, uint32_t width, uint32_t height, int32_t left, int32_t bottom)
{
  _width = width;
  _height = height;
  if (!width || !height)
    return;
  _view->setViewport({left, bottom, width, height});
  _camera->setProjection(Camera::Projection::ORTHO, 0, width, 0, height, 0.1, 10);
  const float widgetRadius = navigateSize * 0.5f * _displayScale;
  const float radius = widgetRadius * (1.0f - handleSize);
  const float margin = edgeOffset * _displayScale;
  const float2 center{float(width) - widgetRadius - margin, float(height) - widgetRadius - margin};
  _center = center;
  _radius = widgetRadius;
  for (int i = 0; i < 6; ++i) {
    // Ignore camera translation: project a direction, not a world position.
    double4 axis{0, 0, 0, 0};
    axis[i / 2] = i % 2 ? -1.0 : 1.0;
    const auto projected = rotation * axis;
    _endpoints[i] = {center + float2(projected.x, projected.y) * radius, float(projected.z), i};
  }
  int alignedAxis = -1;
  for (int axis = 0; axis < 3; ++axis) {
    const auto delta = _endpoints[axis * 2].position - center;
    if (delta.x * delta.x + delta.y * delta.y < radius * radius * 1e-6f) {
      alignedAxis = axis;
      break;
    }
  }
  // Camera-space Z increases toward the viewer. Submit each axis and its node
  // back to front; all GPU geometry remains in the same 2D plane.
  std::stable_sort(_endpoints.begin(), _endpoints.end(), [](const Endpoint &a, const Endpoint &b) { return a.depth < b.depth; });
  const std::array<float4, 3> colors = {{{1.0f, 51.0f / 255, 82.0f / 255, 1}, {139.0f / 255, 220.0f / 255, 0, 1}, {40.0f / 255, 144.0f / 255, 1, 1}}};
  _geometry.clear();
  if (contains(_pointer.x, _pointer.y))
    circle(center, _radius, {0.5f, 0.5f, 0.5f, 0.5f});
  for (auto &endpoint : _endpoints) {
    const bool positive = endpoint.axis % 2 == 0;
    const bool behind = endpoint.depth <= (positive ? -0.01f : 0.01f);
    endpoint.visible = !(endpoint.axis / 2 == alignedAxis && behind);
  }
  const int hovered = hitTest(_pointer.x, _pointer.y);
  for (auto &endpoint : _endpoints) {
    const bool positive = endpoint.axis % 2 == 0;
    const bool behind = endpoint.depth <= (positive ? -0.01f : 0.01f);
    const bool aligned = endpoint.axis / 2 == alignedAxis;
    endpoint.visible = !(aligned && behind);
    const float4 axisColor = colors[endpoint.axis / 2];
    const float factor = (endpoint.depth + 1.0f) * 0.25f + 0.5f;
    float4 outline = _background * (1 - factor) + axisColor * factor;
    outline.a = 1;
    float4 inner = outline;
    const float ballRadius = widgetRadius * handleSize * (1.0f + endpoint.depth * 0.08f);
    const float lineWidth = navigateSize / 40.0f * _displayScale;
    const float ringWidth = navigateSize / 60.0f * _displayScale;
    if (positive || alignedAxis != -1) {
      const float2 delta = endpoint.position - center;
      const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
      if (distance > 0.001f)
        line(center - delta * (lineWidth / widgetRadius * 0.66f), center + delta * (1.0f - handleSize), lineWidth, outline);
    }
    if (!endpoint.visible)
      continue;
    if (!positive) {
      if (aligned) {
        outline = (float4(1.0f) + axisColor) * 0.5f;
        outline.a = std::clamp(endpoint.depth + 1.0f, 0.0f, 1.0f);
      } else {
        inner = _background * 0.75f + axisColor * 0.25f;
        inner.a = std::clamp(endpoint.depth + 1.0f, 0.0f, 1.0f);
      }
    }
    circle(endpoint.position, ballRadius, inner);
    ring(endpoint.position, ballRadius, ringWidth, outline);
    if (positive || endpoint.axis == hovered || aligned) {
      const bool highlighted = endpoint.axis == hovered;
      label(endpoint.position, endpoint.axis / 2, !positive, highlighted ? float4{1, 1, 1, 1} : float4{0, 0, 0, 0.9f});
    }
  }
  auto *vertices = new std::vector<Vertex>(_geometry);
  _vertices->setBufferAt(
    _engine, 0,
    VertexBuffer::BufferDescriptor(
      vertices->data(), vertices->size() * sizeof(Vertex), [](void *, size_t, void *user) { delete static_cast<std::vector<Vertex> *>(user); }, vertices));
  auto &rm = _engine.getRenderableManager();
  rm.setGeometryAt(rm.getInstance(_entity), 0, RenderableManager::PrimitiveType::TRIANGLES, _vertices, _indices, 0, _geometry.size());
}

void ViewAxis::label(float2 center, int axis, bool negative, float4 color)
{
  const float height = _radius * handleSize * 1.25f * 0.75f;
  const float strokeWidth = 1.4f * _displayScale;
  // Snap the whole glyph once so every stroke shares the same pixel alignment.
  center = {std::round(center.x), std::round(center.y)};
  if (negative) {
    center.x += height * 0.20f;
    line(center + float2{-height * 0.9f, 0}, center + float2{-height * 0.5f, 0}, strokeWidth, color);
  }
  // Evaluate all strokes together to avoid overlapping alpha at glyph joins.
  quad(center, {height, 0}, {0, height}, {0.55f, 0.75f}, {0, float(axis)}, color);
}

void ViewAxis::ring(float2 center, float radius, float thickness, float4 color)
{
  quad(center, {1, 0}, {0, 1}, float2{radius + 1, radius + 1}, {radius, std::max(0.0f, radius - thickness)}, color);
}

void ViewAxis::render(Renderer &renderer)
{
  if (_width && _height)
    renderer.render(_view);
}

bool ViewAxis::contains(float x, float y) const
{
  if (!_width || !_height)
    return false;
  const float2 delta = float2{x, float(_height) - y} - _center;
  return delta.x * delta.x + delta.y * delta.y <= _radius * _radius;
}

void ViewAxis::widgetBounds(float &left, float &top, float &right, float &bottom) const
{
  const float centerY = float(_height) - _center.y;
  left = _center.x - _radius;
  right = _center.x + _radius;
  top = centerY - _radius;
  bottom = centerY + _radius;
}

int ViewAxis::hitTest(float x, float y) const
{
  if (!_width || !_height)
    return -1;
  const float2 mouse{x, float(_height) - y};
  for (auto iter = _endpoints.rbegin(); iter != _endpoints.rend(); ++iter) {
    const auto &endpoint = *iter;
    if (!endpoint.visible)
      continue;
    const auto delta = mouse - endpoint.position;
    const float radius = _radius * handleSize * (1.0f + endpoint.depth * 0.08f);
    if (delta.x * delta.x + delta.y * delta.y <= radius * radius)
      return endpoint.axis;
  }
  return -1;
}

} // namespace fv
