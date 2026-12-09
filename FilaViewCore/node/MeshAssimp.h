#pragma once

namespace filament {
class Engine;
class VertexBuffer;
class IndexBuffer;
class Material;
class MaterialInstance;
class Renderable;
} // namespace filament

#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <vector>
#include "MeshSource.h"

#include <math/mat3.h>
#include <math/mat4.h>
#include <math/quat.h>
#include <math/vec3.h>

#include <utils/EntityManager.h>

#include <filamat/MaterialBuilder.h>
#include <filament/Box.h>
#include <filament/Color.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/TransformManager.h>

class MeshAssimp {
public:
  using mat4f = filament::math::mat4f;
  using half4 = filament::math::half4;
  using float4 = filament::math::float4;
  using short4 = filament::math::short4;
  using half2 = filament::math::half2;
  using ushort2 = filament::math::ushort2;
  using float3 = filament::math::float3;

  explicit MeshAssimp(std::shared_ptr<MeshSource> source);
  ~MeshAssimp();



  void buildAssert(filament::Engine *engine, const filament::Material *basic_mtl, const filament::Material *default_mtl, bool override_mtl = false);

  utils::Entity root() { return _rootEntity; }

  const std::vector<utils::Entity> &renderables() const noexcept { return _renderables; }

  const float3 &minBound() { return _data->_minBound; }
  const float3 &maxBound() { return _data->_maxBound; }

private:
  void buildMaterial(filament::Engine *engine);

  inline bool hasTexture(uint64_t id);

  std::string shaderFromConfig(const MaterialConfig &config);

  filament::Material *createMaterialFromConfig(filament::Engine &engine, MaterialConfig &config);

private:

  std::shared_ptr<MeshSource> _data;

  filament::Engine *_engine = nullptr;

  filament::VertexBuffer *_vertexBuffer = nullptr;
  filament::IndexBuffer *_indexBuffer = nullptr;

  std::map<std::string, filament::MaterialInstance *> _materials;
  filament::MaterialInstance *_fallbackMaterial = nullptr;
  std::vector<filament::Material *> _materialDefinitions;
  std::map<uint64_t, filament::Texture *> _textures;

  utils::Entity _rootEntity;
  std::vector<utils::Entity> _renderables;
};
