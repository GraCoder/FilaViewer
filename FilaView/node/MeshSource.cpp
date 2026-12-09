#include "node/MeshSource.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <math/norm.h>
#include <math/TVecHelpers.h>
#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/GltfMaterial.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#include "stb_image.h"
using namespace filament;
using namespace filament::math;
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703

namespace {
TextureSampler::MinFilter ai_minfilter_to_filament(unsigned int value)
{
  switch (value) {
  case GL_NEAREST:
    return TextureSampler::MinFilter::NEAREST;
  case GL_LINEAR:
    return TextureSampler::MinFilter::LINEAR;
  case GL_NEAREST_MIPMAP_NEAREST:
    return TextureSampler::MinFilter::NEAREST_MIPMAP_NEAREST;
  case GL_LINEAR_MIPMAP_NEAREST:
    return TextureSampler::MinFilter::LINEAR_MIPMAP_NEAREST;
  case GL_NEAREST_MIPMAP_LINEAR:
    return TextureSampler::MinFilter::NEAREST_MIPMAP_LINEAR;
  default:
    return TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR;
  }
}

TextureSampler::MagFilter ai_magfilter_to_filament(unsigned int value)
{
  return value == GL_NEAREST ? TextureSampler::MagFilter::NEAREST : TextureSampler::MagFilter::LINEAR;
}

constexpr std::array<aiTextureType, TEXTURE_COUNT> textureTypes = {aiTextureType_BASE_COLOR,        aiTextureType_NORMALS,           aiTextureType_METALNESS,
                                                                   aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_AMBIENT_OCCLUSION, aiTextureType_EMISSIVE};
} // namespace
template <typename VECTOR, typename INDEX>
Box computeTransformedAABB(VECTOR const *vertices, INDEX const *indices, size_t count, const mat4f &transform) noexcept
{
  size_t stride = sizeof(VECTOR);
  filament::math::float3 bmin(std::numeric_limits<float>::max());
  filament::math::float3 bmax(std::numeric_limits<float>::lowest());
  for (size_t i = 0; i < count; ++i) {
    VECTOR const *p = reinterpret_cast<VECTOR const *>((char const *)vertices + indices[i] * stride);
    const filament::math::float3 v(p->x, p->y, p->z);
    float3 tv = (transform * float4(v, 1.0f)).xyz;
    bmin = min(bmin, tv);
    bmax = max(bmax, tv);
  }
  return Box().set(bmin, bmax);
}
void getMinMaxUV(const aiScene *scene, const aiNode *node, float2 &minUV, float2 &maxUV, uint32_t uvIndex)
{
  for (size_t i = 0; i < node->mNumMeshes; ++i) {
    const aiMesh *mesh = scene->mMeshes[node->mMeshes[i]];
    if (!mesh->HasTextureCoords(uvIndex)) {
      continue;
    }
    const auto *uv = reinterpret_cast<const float3 *>(mesh->mTextureCoords[uvIndex]);
    const size_t numVertices = mesh->mNumVertices;
    const size_t numFaces = mesh->mNumFaces;
    if (numVertices == 0 || numFaces == 0) {
      continue;
    }
    if (uv) {
      for (size_t j = 0; j < numVertices; j++) {
        minUV = min(uv[j].xy, minUV);
        maxUV = max(uv[j].xy, maxUV);
      }
    }
  }
  for (size_t i = 0; i < node->mNumChildren; ++i) {
    getMinMaxUV(scene, node->mChildren[i], minUV, maxUV, uvIndex);
  }
}

template <bool SNORMUVS>
static ushort2 convertUV(float2 uv)
{
  if (SNORMUVS) {
    short2 uvshort(packSnorm16(uv));
    return std::bit_cast<ushort2>(uvshort);
  } else {
    half2 uvhalf(uv);
    return std::bit_cast<ushort2>(uvhalf);
  }
}

bool MeshSource::load(const std::string &path)
{
  Assimp::Importer importer;
  importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_LINE | aiPrimitiveType_POINT);
  importer.SetPropertyBool(AI_CONFIG_IMPORT_COLLADA_IGNORE_UP_DIRECTION, true);
  importer.SetPropertyBool(AI_CONFIG_PP_PTV_KEEP_HIERARCHY, true);

  const aiScene *scene = importer.ReadFile(path,
                                           // normals and tangents
                                           aiProcess_GenSmoothNormals | aiProcess_CalcTangentSpace | aiProcess_FixInfacingNormals |
                                             // UV Coordinates
                                             aiProcess_GenUVCoords |
                                             // topology optimization
                                             aiProcess_FindInstances | aiProcess_OptimizeMeshes | aiProcess_JoinIdenticalVertices |
                                             // misc optimization
                                             aiProcess_ImproveCacheLocality | aiProcess_SortByPType |
                                             // we only support triangles
                                             aiProcess_Triangulate);

  if (!scene) {
    std::cout << "No scene" << std::endl;
    return false;
  }

  if (scene && !scene->mRootNode) {
    std::cout << "No root node" << std::endl;
    return false;
  }

  auto asset = std::make_unique<Asset>();
  asset->file = path;

  const std::function<void(aiNode const *node, size_t &totalVertexCount, size_t &totalIndexCount)> countVertices =
    [scene, &countVertices](aiNode const *node, size_t &totalVertexCount, size_t &totalIndexCount) {
      for (size_t i = 0; i < node->mNumMeshes; i++) {
        aiMesh const *mesh = scene->mMeshes[node->mMeshes[i]];
        totalVertexCount += mesh->mNumVertices;

        const aiFace *faces = mesh->mFaces;
        const size_t numFaces = mesh->mNumFaces;
        totalIndexCount += numFaces * faces[0].mNumIndices;
      }

      for (size_t i = 0; i < node->mNumChildren; i++) {
        countVertices(node->mChildren[i], totalVertexCount, totalIndexCount);
      }
    };

  size_t deep = 0;
  size_t depth = 0;
  size_t matCount = 0;

  aiNode const *node = scene->mRootNode;

  size_t totalVertexCount = 0;
  size_t totalIndexCount = 0;

  countVertices(node, totalVertexCount, totalIndexCount);

  asset->positions.reserve(asset->positions.size() + totalVertexCount);
  asset->tangents.reserve(asset->tangents.size() + totalVertexCount);
  asset->texCoords0.reserve(asset->texCoords0.size() + totalVertexCount);
  asset->texCoords1.reserve(asset->texCoords1.size() + totalVertexCount);
  asset->indices.reserve(asset->indices.size() + totalIndexCount);

  float2 minUV0 = float2(std::numeric_limits<float>::max());
  float2 maxUV0 = float2(std::numeric_limits<float>::lowest());
  getMinMaxUV(scene, node, minUV0, maxUV0, 0);
  float2 minUV1 = float2(std::numeric_limits<float>::max());
  float2 maxUV1 = float2(std::numeric_limits<float>::lowest());
  getMinMaxUV(scene, node, minUV1, maxUV1, 1);

  asset->snorm_uv0 = minUV0.x >= -1.0f && minUV0.x <= 1.0f && maxUV0.x >= -1.0f && maxUV0.x <= 1.0f && minUV0.y >= -1.0f && minUV0.y <= 1.0f &&
                     maxUV0.y >= -1.0f && maxUV0.y <= 1.0f;

  asset->snorm_uv1 = minUV1.x >= -1.0f && minUV1.x <= 1.0f && maxUV1.x >= -1.0f && maxUV1.x <= 1.0f && minUV1.y >= -1.0f && minUV1.y <= 1.0f &&
                     maxUV1.y >= -1.0f && maxUV1.y <= 1.0f;

  if (asset->snorm_uv0) {
    if (asset->snorm_uv1) {
      processNode<true, true>(*asset, scene, deep, matCount, node, -1, depth);
    } else {
      processNode<true, false>(*asset, scene, deep, matCount, node, -1, depth);
    }
  } else {
    if (asset->snorm_uv1) {
      processNode<false, true>(*asset, scene, deep, matCount, node, -1, depth);
    } else {
      processNode<false, false>(*asset, scene, deep, matCount, node, -1, depth);
    }
  }

  _minBound = float3(std::numeric_limits<float>::max());
  _maxBound = float3(std::numeric_limits<float>::lowest());
  for (auto &mesh : asset->meshes) {
    if (mesh.count == 0)
      continue;
    mesh.aabb = computeTransformedAABB(asset->positions.data(), asset->indices.data() + mesh.offset, mesh.count, mat4f());

    Box transformedAabb = computeTransformedAABB(asset->positions.data(), asset->indices.data() + mesh.offset, mesh.count, mesh.accTransform);

    float3 aabbMin = transformedAabb.getMin();
    float3 aabbMax = transformedAabb.getMax();

    _minBound = min(_minBound, aabbMin);
    _maxBound = max(_maxBound, aabbMax);
  }

  const float3 extent = _maxBound - _minBound;
  const float maxExtent = std::max({extent.x, extent.y, extent.z});
  if (std::isfinite(maxExtent) && maxExtent > 0.0f) {
    constexpr float maxModelSize = 100.0f;
    const float scale = std::min(1.0f, maxModelSize / maxExtent);
    const float3 center = _minBound * 0.5f + _maxBound * 0.5f;
    asset->transform = mat4f::scaling(float3(scale)) * mat4f::translation(-center);
    _minBound = (_minBound - center) * scale;
    _maxBound = (_maxBound - center) * scale;
  }

  _asset = std::move(asset);

  processMaterials(scene);

  return true;
}

template <bool SNORMUV0, bool SNORMUV1>
void MeshSource::processNode(Asset &asset, const aiScene *scene, size_t deep, size_t matCount, const aiNode *node, int parentIndex, size_t &depth) const
{
  mat4f const &current = transpose(*reinterpret_cast<mat4f const *>(&node->mTransformation));

  size_t totalIndices = 0;
  asset.parents.push_back(parentIndex);
  asset.meshes.push_back(Mesh{});
  asset.meshes.back().offset = asset.indices.size();
  asset.meshes.back().transform = current;

  mat4f parentTransform = parentIndex >= 0 ? asset.meshes[parentIndex].accTransform : mat4f();
  asset.meshes.back().accTransform = parentTransform * current;

  for (size_t i = 0; i < node->mNumMeshes; i++) {
    aiMesh const *mesh = scene->mMeshes[node->mMeshes[i]];

    float3 const *positions = reinterpret_cast<float3 const *>(mesh->mVertices);
    float3 const *tangents = reinterpret_cast<float3 const *>(mesh->mTangents);
    float3 const *bitangents = reinterpret_cast<float3 const *>(mesh->mBitangents);
    float3 const *normals = reinterpret_cast<float3 const *>(mesh->mNormals);
    float3 const *texCoords0 = reinterpret_cast<float3 const *>(mesh->mTextureCoords[0]);
    float3 const *texCoords1 = reinterpret_cast<float3 const *>(mesh->mTextureCoords[1]);

    float3 tangent, bitangent;
    const size_t numVertices = mesh->mNumVertices;

    if (numVertices > 0) {
      const aiFace *faces = mesh->mFaces;
      const size_t numFaces = mesh->mNumFaces;

      if (numFaces > 0) {
        size_t indicesOffset = asset.positions.size();

        for (size_t j = 0; j < numVertices; j++) {
          float3 normal = normals[j];

          // Assimp always returns 3D tex coords but we only support 2D tex coords.
          float2 texCoord0 = texCoords0 ? texCoords0[j].xy : float2{0.0};
          float2 texCoord1 = texCoords1 ? texCoords1[j].xy : float2{0.0};
          // If the tangent and bitangent don't exist, make arbitrary ones. This only
          // occurs when the mesh is missing texture coordinates, because assimp
          // computes tangents for us. (search up for aiProcess_CalcTangentSpace)
          if (!tangents) {
            bitangent = normalize(cross(normal, float3{1.0, 0.0, 0.0}));
            tangent = normalize(cross(normal, bitangent));
          } else {
            tangent = tangents[j];
            bitangent = bitangents[j];
          }

          quatf q = filament::math::details::TMat33<float>::packTangentFrame({tangent, bitangent, normal});
          asset.tangents.push_back(packSnorm16(q.xyzw));
          asset.texCoords0.emplace_back(convertUV<SNORMUV0>(texCoord0));
          asset.texCoords1.emplace_back(convertUV<SNORMUV1>(texCoord1));

          asset.positions.emplace_back(positions[j], 1.0f);
        }

        // Populate the index buffer. All faces are triangles at this point because we
        // asked assimp to perform triangulation.
        size_t indicesCount = numFaces * faces[0].mNumIndices;
        size_t indexBufferOffset = asset.indices.size();
        totalIndices += indicesCount;

        for (size_t j = 0; j < numFaces; ++j) {
          const aiFace &face = faces[j];
          for (size_t k = 0; k < face.mNumIndices; ++k) {
            asset.indices.push_back(uint32_t(face.mIndices[k] + indicesOffset));
          }
        }

        uint32_t materialId = mesh->mMaterialIndex;
        aiMaterial const *material = scene->mMaterials[materialId];

        aiString name;
        std::string mtlname;

        if (material->Get(AI_MATKEY_NAME, name) != AI_SUCCESS) {
          mtlname = AI_DEFAULT_MATERIAL_NAME;
        } else {
          mtlname = name.C_Str();
        }

        asset.meshes.back().parts.push_back({indexBufferOffset, indicesCount, mtlname});
      }
    }
  }

  if (node->mNumMeshes > 0) {
    asset.meshes.back().count = totalIndices;
  }

  if (node->mNumChildren) {
    deep++;
    depth = std::max(deep, depth);
    parentIndex = static_cast<int>(asset.meshes.size()) - 1;
    for (size_t i = 0, c = node->mNumChildren; i < c; i++) {
      processNode<SNORMUV0, SNORMUV1>(asset, scene, deep, matCount, node->mChildren[i], parentIndex, depth);
    }
    deep--;
  }
}

void MeshSource::processMaterials(const aiScene *scene)
{
  std::map<std::string, std::unique_ptr<MaterialConfig>> mtls;
  for (int i = 0; i < scene->mNumMaterials; i++) {
    auto mtl = scene->mMaterials[i];
    aiString name;
    if (mtl->Get(AI_MATKEY_NAME, name) != AI_SUCCESS)
      name = aiString(AI_DEFAULT_MATERIAL_NAME);
    auto config = loadMaterial(scene, mtl);
    mtls[name.C_Str()] = std::move(config);
  }

  _materialConfig = std::move(mtls);
}

namespace {
std::shared_ptr<TextureConfig> load_texture(const aiScene *scene, const std::string &dir_name, const aiString &tex_file)
{
  auto config = std::make_shared<TextureConfig>();
  if (const auto *tex = scene->GetEmbeddedTexture(tex_file.C_Str())) {
    config->width = tex->mWidth;
    config->height = tex->mHeight;
    if (tex->mHeight == 0) {
      const auto *bytes = reinterpret_cast<const uint8_t *>(tex->pcData);
      config->pixels.assign(bytes, bytes + tex->mWidth);
    } else {
      config->pixels.reserve(size_t(tex->mWidth) * tex->mHeight * 4);
      for (size_t i = 0; i < size_t(tex->mWidth) * tex->mHeight; ++i) {
        const auto &pixel = tex->pcData[i];
        config->pixels.insert(config->pixels.end(), {pixel.r, pixel.g, pixel.b, pixel.a});
      }
    }
  } else {
    const auto file = std::filesystem::u8path(dir_name) / std::filesystem::u8path(tex_file.C_Str());
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() <= 0)
      return nullptr;
    config->pixels.resize(static_cast<size_t>(stream.tellg()));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char *>(config->pixels.data()), config->pixels.size()))
      return nullptr;
  }
  if (config->height == 0) {
    int width, height, channels;
    auto *data = stbi_load_from_memory(config->pixels.data(), static_cast<int>(config->pixels.size()), &width, &height, &channels, 4);
    if (!data)
      return nullptr;
    config->width = width;
    config->height = height;
    config->pixels.assign(data, data + size_t(width) * height * 4);
    stbi_image_free(data);
  }
  return config;
}
} // namespace

auto MeshSource::loadTextures(const aiScene *scene, const aiMaterial *material, int type)
{
  auto tex_type = (aiTextureType)type;
  unsigned int count = material->GetTextureCount(tex_type), uvindex = 0;

  aiString tex_name;
  std::string folder = std::filesystem::u8path(_asset->file).parent_path().string();

  for (int i = 0; i < count; i++) {
    if (material->GetTexture(tex_type, i, &tex_name, nullptr, &uvindex, nullptr, nullptr) != AI_SUCCESS)
      continue;
    if (uvindex > 1)
      continue;

    unsigned int min_type = 0;
    unsigned int mag_type = 0;
    material->Get("$tex.mappingfiltermin", type, i, min_type);
    material->Get("$tex.mappingfiltermag", type, i, mag_type);
    auto tex = ::load_texture(scene, folder, tex_name);
    if (!tex)
      continue;
    tex->srgb = tex_type == aiTextureType_BASE_COLOR || tex_type == aiTextureType_DIFFUSE || tex_type == aiTextureType_EMISSIVE;
    tex->minfilter = ai_minfilter_to_filament(min_type);
    tex->magfilter = ai_magfilter_to_filament(mag_type);

    uint64_t tex_code = std::hash<std::string>()(std::string(tex_name.C_Str()) + std::to_string(type));
    _textureConfig[tex_code] = tex;

    return std::tuple(tex_code, uvindex, std::string(tex_name.C_Str()));
  }

  return std::make_tuple(uint64_t(0), 0u, std::string());
}

std::unique_ptr<MaterialConfig> MeshSource::loadMaterial(const aiScene *scene, const aiMaterial *material)
{
  auto mtl = std::make_unique<MaterialConfig>();
  int twoside = 0;
  material->Get(AI_MATKEY_TWOSIDED, twoside);
  mtl->twoside = twoside != 0;
  aiColor4D color;
  // FBX and other legacy formats expose their base color as diffuse.
  if (material->Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS || material->Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS)
    mtl->base_color = float4(color.r, color.g, color.b, color.a);
  aiColor3D emissive;
  if (material->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == AI_SUCCESS)
    mtl->emissive = float3(emissive.r, emissive.g, emissive.b);
  material->Get(AI_MATKEY_METALLIC_FACTOR, mtl->metallic);
  material->Get(AI_MATKEY_ROUGHNESS_FACTOR, mtl->roughness);

  std::array<std::string, TEXTURE_COUNT> files;
  for (size_t i = 0; i < TEXTURE_COUNT; ++i)
    std::tie(mtl->textures[i], mtl->uv[i], files[i]) = loadTextures(scene, material, textureTypes[i]);
  if (!mtl->textures[BASE_COLOR])
    std::tie(mtl->textures[BASE_COLOR], mtl->uv[BASE_COLOR], files[BASE_COLOR]) = loadTextures(scene, material, aiTextureType_DIFFUSE);

  // glTF stores roughness in G and metallic in B of the same image.
  mtl->packed_metallic_roughness = !files[METALLIC].empty() && files[METALLIC] == files[ROUGHNESS];

  return mtl;
}
