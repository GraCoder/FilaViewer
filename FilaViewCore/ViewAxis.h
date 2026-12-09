#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <math/mat4.h>
#include <math/vec2.h>
#include <math/vec4.h>
#include <utils/Entity.h>
#include "FilaViewCoreExport.h"

namespace filament {
class Engine;
class View;
class Scene;
class Camera;
class Renderer;
class Material;
class MaterialInstance;
class VertexBuffer;
class IndexBuffer;
} // namespace filament

namespace fv {

class FILAVIEWCORE_EXPORT ViewAxis
{
public:
  explicit ViewAxis(filament::Engine &engine);
  ~ViewAxis();
  ViewAxis(const ViewAxis &) = delete;
  ViewAxis &operator=(const ViewAxis &) = delete;

  void update(const filament::math::mat4 &viewMatrix, uint32_t width, uint32_t height, int32_t left = 0, int32_t bottom = 0);
  void render(filament::Renderer &renderer);
  // Pixel coordinates from the top-left; returns +X,-X,+Y,-Y,+Z,-Z or -1.
  int hitTest(float x, float y) const;
  void setBackgroundColor(filament::math::float4 color) { _background = color; }
  void setPointer(float x, float y) { _pointer = {x, y}; }
  void setDisplayScale(float scale) { _displayScale = scale > 0 ? scale : 1.0f; }
  bool contains(float x, float y) const;
  void widgetBounds(float &left, float &top, float &right, float &bottom) const;

private:
  using float2 = filament::math::float2;
  using float4 = filament::math::float4;
  struct Vertex {
    float2 position;
    float4 color;
    float2 local;
    float2 shape;
  };
  struct Endpoint {
    float2 position;
    float depth;
    int axis;
    bool visible = true;
  };
  void line(float2 a, float2 b, float thickness, float4 color);
  void circle(float2 center, float radius, float4 color);
  void ring(float2 center, float radius, float thickness, float4 color);
  void label(float2 center, int axis, bool negative, float4 color);
  void quad(float2 center, float2 right, float2 up, float2 extent, float2 shape, float4 color);

  filament::Engine &_engine;
  filament::View *_view;
  filament::Scene *_scene;
  filament::Camera *_camera;
  filament::Material *_material;
  filament::MaterialInstance *_instance;
  filament::VertexBuffer *_vertices;
  filament::IndexBuffer *_indices;
  utils::Entity _cameraEntity, _entity;
  std::array<Endpoint, 6> _endpoints{};
  std::vector<Vertex> _geometry;
  uint32_t _width = 0, _height = 0;
  float4 _background{0.24f, 0.24f, 0.24f, 1.0f};
  float2 _pointer{-10000, -10000}, _center{};
  float _radius = 0;
  float _displayScale = 1.0f;
};

} // namespace fv
