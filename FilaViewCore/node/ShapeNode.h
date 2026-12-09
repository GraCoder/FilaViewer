#pragma once

#include <vector>
#include <math/mat4.h>
#include <utils/Entity.h>
#include <filament/Box.h>

#include "tvec.h"
#include "node/Node.h"
#include "mesh/Shape.h"

namespace filament{
class Camera;
class VertexBuffer;
class IndexBuffer;
class Material;
class MaterialInstance;
}

namespace fv {

class Shape;

class FILAVIEWCORE_EXPORT ShapeNode : public Node{
public:
  ShapeNode(std::unique_ptr<Shape> &&shape)
    : _shape(std::move(shape))
  {
  }

  ShapeNode(const ShapeNode &) = delete;
  ShapeNode &operator=(const ShapeNode &) = delete;

  void build(filament::Engine *engine, filament::Material const *material) override;
  void release(filament::Engine *engine) override;

  utils::Entity solidEntity() { return _solid_entity; }
  utils::Entity wire_entity() { return _wire_entity; }

  void mapFrustum(filament::Engine &engine, filament::Camera const *camera);
  void mapFrustum(filament::Engine &engine, filament::math::mat4 const &transform);
  void mapAabb(filament::Engine &engine, filament::Box const &box);

private:
  std::unique_ptr<Shape> _shape;

  filament::Engine *_engine = nullptr;
  filament::VertexBuffer *_vert_buf = nullptr;
  filament::IndexBuffer *_index_buf = nullptr;
  filament::MaterialInstance *_solid_instance = nullptr;
  filament::MaterialInstance *_wire_instance = nullptr;
  utils::Entity _solid_entity;
  utils::Entity _wire_entity;

  std::vector<filament::math::float3>   _vertexs;
  std::vector<filament::math::ushort4>  _tangents;
  std::vector<filament::math::ushort3>  _indices;
};

} // namespace fv
