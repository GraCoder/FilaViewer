#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include <math/mat4.h>
#include <math/quat.h>
#include <filament/Box.h>
#include <filament/TextureSampler.h>
struct aiNode;
struct aiScene;
struct aiMaterial;
enum TextureSlot { BASE_COLOR, NORMAL, METALLIC, ROUGHNESS, AO, EMISSIVE, TEXTURE_COUNT };
struct TextureConfig {
  filament::backend::SamplerMinFilter minfilter;
  filament::backend::SamplerMagFilter magfilter;
  uint32_t width = 0, height = 0;
  bool srgb = false;
  std::vector<uint8_t> pixels;
};

struct MaterialConfig {
  bool twoside = false;
  filament::math::float4 base_color = filament::math::float4(1.0f);
  filament::math::float3 emissive = filament::math::float3(0.0f);
  float metallic = 0.0f;
  float roughness = 0.4f;
  std::array<uint64_t, TEXTURE_COUNT> textures{};
  std::array<unsigned int, TEXTURE_COUNT> uv{};
  bool packed_metallic_roughness = false;
};


class MeshSource {
public:
  using mat4f = filament::math::mat4f;
  using half4 = filament::math::half4;
  using float4 = filament::math::float4;
  using short4 = filament::math::short4;
  using half2 = filament::math::half2;
  using ushort2 = filament::math::ushort2;
  using float3 = filament::math::float3;


  bool load(const std::string &path);
  struct Part {
    size_t offset;
    size_t count;
    std::string material;
  };

  struct Mesh {
    size_t offset;
    size_t count;
    std::vector<Part> parts;
    filament::Box aabb;
    mat4f transform;
    mat4f accTransform;
  };

  struct Asset {
    bool snorm_uv0;
    bool snorm_uv1;
    std::string file;
    std::vector<uint32_t> indices;
    mat4f transform;
    std::vector<float4> positions;
    std::vector<short4> tangents;
    std::vector<ushort2> texCoords0;
    std::vector<ushort2> texCoords1;
    std::vector<Mesh> meshes;
    std::vector<int> parents;
  };


  std::unique_ptr<Asset> _asset;
  float3 _minBound = float3(1.0f), _maxBound = float3(-1.0f);
  std::map<std::string, std::unique_ptr<MaterialConfig>> _materialConfig;
  std::map<uint64_t, std::shared_ptr<TextureConfig>> _textureConfig;
private:
  template <bool SNORMUV0S, bool SNORMUV1S>
  void processNode(Asset &asset, const aiScene *scene, size_t deep, size_t matCount, const aiNode *node, int parentIndex, size_t &depth) const;

  void processMaterials(const aiScene *scene);

  auto loadTextures(const aiScene *scene, const aiMaterial *material, int tex_type);

  std::unique_ptr<MaterialConfig> loadMaterial(const aiScene *scene, const aiMaterial *material);


};
