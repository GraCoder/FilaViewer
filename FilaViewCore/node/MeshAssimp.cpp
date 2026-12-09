#include "MeshAssimp.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <filament/Color.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>

#include <math/TVecHelpers.h>
#include <math/norm.h>
#include <math/vec3.h>

#include <backend/DriverEnums.h>
using namespace filament;
using namespace filamat;
using namespace filament::math;
using namespace utils;

namespace {
constexpr std::array<const char *, TEXTURE_COUNT> textureNames = {
  "baseColorMap", "normalMap", "metallicMap", "roughnessMap", "aoMap", "emissiveMap"};
}
template <typename T> struct State {
  std::vector<T> state;
  explicit State(std::vector<T> &&state)
    : state(std::move(state))
  {
  }
  static void free(void *buffer, size_t size, void *user)
  {
    auto *const that = static_cast<State<T> *>(user);
    delete that;
  }
  size_t size() const { return state.size() * sizeof(T); }
  T const *data() const { return state.data(); }
};

MeshAssimp::MeshAssimp(std::shared_ptr<MeshSource> source) : _data(std::move(source)) {}

MeshAssimp::~MeshAssimp()
{
  if (_engine) {
    _engine->destroy(_vertexBuffer);
    _engine->destroy(_indexBuffer);

    for (Entity renderable : _renderables) {
      _engine->destroy(renderable);
    }

    for (auto &t : _textures) {
      _engine->destroy(t.second);
    }

    for (auto &m : _materials) {
      _engine->destroy(m.second);
    }
    _engine->destroy(_fallbackMaterial);
    for (auto *material : _materialDefinitions) {
      _engine->destroy(material);
    }
  }

  EntityManager::get().destroy(_renderables.size(), _renderables.data());
}

void MeshAssimp::buildAssert(filament::Engine *engine, const filament::Material *, const filament::Material *default_mtl, bool override_mtl)
{
  if (!_data->_asset)
    return;

  _engine = engine;

  buildMaterial(engine);

  {
    VertexBuffer::Builder vertexBufferBuilder = VertexBuffer::Builder()
                                                  .vertexCount((uint32_t)_data->_asset->positions.size())
                                                  .bufferCount(4)
                                                  .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT4)
                                                  .attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::SHORT4)
                                                  .normalized(VertexAttribute::TANGENTS);

    if (_data->_asset->snorm_uv0) {
      vertexBufferBuilder.attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::SHORT2).normalized(VertexAttribute::UV0);
    } else {
      vertexBufferBuilder.attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::HALF2);
    }

    if (_data->_asset->snorm_uv1) {
      vertexBufferBuilder.attribute(VertexAttribute::UV1, 3, VertexBuffer::AttributeType::SHORT2).normalized(VertexAttribute::UV1);
    } else {
      vertexBufferBuilder.attribute(VertexAttribute::UV1, 3, VertexBuffer::AttributeType::HALF2);
    }

    _vertexBuffer = vertexBufferBuilder.build(*_engine);

    auto ps = new State<float4>(std::move(_data->_asset->positions));
    auto ns = new State<short4>(std::move(_data->_asset->tangents));
    auto t0s = new State<ushort2>(std::move(_data->_asset->texCoords0));
    auto t1s = new State<ushort2>(std::move(_data->_asset->texCoords1));
    auto is = new State<uint32_t>(std::move(_data->_asset->indices));

    _vertexBuffer->setBufferAt(*_engine, 0, VertexBuffer::BufferDescriptor(ps->data(), ps->size(), State<float4>::free, ps));

    _vertexBuffer->setBufferAt(*_engine, 1, VertexBuffer::BufferDescriptor(ns->data(), ns->size(), State<short4>::free, ns));

    _vertexBuffer->setBufferAt(*_engine, 2, VertexBuffer::BufferDescriptor(t0s->data(), t0s->size(), State<ushort2>::free, t0s));

    _vertexBuffer->setBufferAt(*_engine, 3, VertexBuffer::BufferDescriptor(t1s->data(), t1s->size(), State<ushort2>::free, t1s));

    _indexBuffer = IndexBuffer::Builder().indexCount(uint32_t(is->size())).build(*_engine);
    _indexBuffer->setBuffer(*_engine, IndexBuffer::BufferDescriptor(is->data(), is->size(), State<uint32_t>::free, is));
  }

  std::map<std::string, filament::MaterialInstance *> &materials = _materials;
  auto *fallback = default_mtl->createInstance();
  _fallbackMaterial = fallback;

  size_t startIndex = _renderables.size();
  _renderables.resize(startIndex + _data->_asset->meshes.size());
  EntityManager::get().create(_data->_asset->meshes.size(), _renderables.data() + startIndex);
  EntityManager::get().create(1, &_rootEntity);

  TransformManager &tcm = _engine->getTransformManager();
  tcm.create(_rootEntity, TransformManager::Instance{}, _data->_asset->transform);

  for (auto &mesh : _data->_asset->meshes) {
    RenderableManager::Builder builder(mesh.parts.size());
    builder.boundingBox(mesh.aabb);
    builder.screenSpaceContactShadows(true);

    size_t partIndex = 0;
    for (auto &part : mesh.parts) {
      builder.geometry(partIndex, RenderableManager::PrimitiveType::TRIANGLES, _vertexBuffer, _indexBuffer, part.offset, part.count);

      auto iter = materials.find(part.material);
      builder.material(partIndex, !override_mtl && iter != materials.end() ? iter->second : fallback);
      partIndex++;
    }

    const size_t meshIndex = &mesh - _data->_asset->meshes.data();
    Entity entity = _renderables[startIndex + meshIndex];
    if (!mesh.parts.empty()) {
      builder.build(*_engine, entity);
    }
    auto pindex = _data->_asset->parents[meshIndex];
    TransformManager::Instance parent((pindex < 0) ? tcm.getInstance(_rootEntity) : tcm.getInstance(_renderables[pindex]));
    tcm.create(entity, parent, mesh.transform);
  }
}

void MeshAssimp::buildMaterial(filament::Engine *engine)
{
  for (auto &[id, config] : _data->_textureConfig) {
    auto &tc = *config;
    auto *texture = Texture::Builder()
                      .width(tc.width).height(tc.height).levels(0xff)
                      .format(tc.srgb ? Texture::InternalFormat::SRGB8_A8 : Texture::InternalFormat::RGBA8)
                      .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE)
                      .build(*engine);
    auto *pixels = new State<uint8_t>(std::move(tc.pixels));
    Texture::PixelBufferDescriptor buffer(pixels->data(), pixels->size(), Texture::Format::RGBA,
                                          Texture::Type::UBYTE, State<uint8_t>::free, pixels);
    texture->setImage(*engine, 0, std::move(buffer));
    texture->generateMipmaps(*engine);
    _textures[id] = texture;
  }

  for (auto &iter : _data->_materialConfig) {
    auto &c = iter.second;

    auto material = createMaterialFromConfig(*_engine, *c);
    if (!material)
      continue;
    _materialDefinitions.push_back(material);
    auto mtl = material->createInstance(iter.first.c_str());
    _materials[iter.first] = mtl;

    mtl->setParameter("baseColor", RgbaType::LINEAR, c->base_color);
    mtl->setParameter("metallicFactor", c->metallic);
    mtl->setParameter("roughnessFactor", c->roughness);
    mtl->setParameter("emissiveFactor", c->emissive);
    for (size_t i = 0; i < TEXTURE_COUNT; ++i) {
      const auto id = c->textures[i];
      if (hasTexture(id)) {
        const auto &tc = *_data->_textureConfig.at(id);
        mtl->setParameter(textureNames[i], _textures.at(id), TextureSampler(tc.minfilter, tc.magfilter));
      }
    }
  }
}

bool MeshAssimp::hasTexture(uint64_t id)
{
  return id && _textures.find(id) != _textures.end();
}

std::string MeshAssimp::shaderFromConfig(const MaterialConfig &config)
{
  std::string shader = R"SHADER(
        void material(inout MaterialInputs material) {
    )SHADER";

  auto sample = [&config](size_t slot) {
    return std::string("texture(materialParams_") + textureNames[slot] + ", getUV" + std::to_string(config.uv[slot]) + "())";
  };
  if (hasTexture(config.textures[NORMAL]))
    shader += "material.normal = " + sample(NORMAL) + ".xyz * 2.0 - 1.0;\n";

  shader += R"SHADER(
        prepareMaterial(material);
        material.baseColor = materialParams.baseColor; 
    )SHADER";

  if (hasTexture(config.textures[BASE_COLOR]))
    shader += "material.baseColor *= " + sample(BASE_COLOR) + ";\n";
  shader += R"SHADER(
        material.metallic = materialParams.metallicFactor;
        material.roughness = materialParams.roughnessFactor;
        material.emissive = vec4(materialParams.emissiveFactor, 0.0);
    )SHADER";

  if (hasTexture(config.textures[METALLIC]))
    shader += "material.metallic *= " + sample(METALLIC) + (config.packed_metallic_roughness ? ".b;\n" : ".r;\n");
  if (hasTexture(config.textures[ROUGHNESS]))
    shader += "material.roughness *= " + sample(ROUGHNESS) + (config.packed_metallic_roughness ? ".g;\n" : ".r;\n");
  if (hasTexture(config.textures[AO]))
    shader += "material.ambientOcclusion = " + sample(AO) + ".r;\n";
  if (hasTexture(config.textures[EMISSIVE]))
    shader += "material.emissive.rgb *= " + sample(EMISSIVE) + ".rgb;\n";

  shader += "}\n";

  return shader;
}

filament::Material *MeshAssimp::createMaterialFromConfig(Engine &engine, MaterialConfig &config)
{
  std::string shader = shaderFromConfig(config);
  MaterialBuilder::init();
  MaterialBuilder builder;
  builder.name("material")
    .targetApi(MaterialBuilder::TargetApi::VULKAN)
    .material(shader.c_str())
    .doubleSided(config.twoside)
    .require(VertexAttribute::UV0)
    .parameter("baseColor", MaterialBuilder::UniformType::FLOAT4)
    .parameter("metallicFactor", MaterialBuilder::UniformType::FLOAT)
    .parameter("roughnessFactor", MaterialBuilder::UniformType::FLOAT)
    .parameter("emissiveFactor", MaterialBuilder::UniformType::FLOAT3);

  for (size_t i = 0; i < TEXTURE_COUNT; ++i) {
    if (hasTexture(config.textures[i])) {
      builder.parameter(textureNames[i], MaterialBuilder::SamplerType::SAMPLER_2D);
      if (config.uv[i] == 1)
        builder.require(VertexAttribute::UV1);
    }
  }

  builder.blending(MaterialBuilder::BlendingMode::OPAQUE);
  builder.shading(Shading::LIT);

  using namespace filament;
  builder.variantFilter((UserVariantFilterMask)(UserVariantFilterBit::FOG | UserVariantFilterBit::VSM | UserVariantFilterBit::DYNAMIC_LIGHTING |
                                                UserVariantFilterBit::STE | UserVariantFilterBit::SHADOW_RECEIVER));

  Package pkg = builder.build(engine.getJobSystem());
  if (!pkg.isValid())
    return nullptr;
  return Material::Builder().package(pkg.getData(), pkg.getSize()).build(engine);
}

