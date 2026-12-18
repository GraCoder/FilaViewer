#include <fstream>
#include <filesystem>
#include <memory>
#include <limits>
#include <iostream>
#include <exception>
#include <utility>
#include <chrono>

#include <filament/Engine.h>
#include <filament/View.h>
#include <filament/Material.h>
#include <filament/RenderableManager.h>
#include <filament/TransformManager.h>
#include <filament/LightManager.h>
#include <filament/Scene.h>
#include <filament/Skybox.h>
#include <filament/IndirectLight.h>
#include <gltfio/TextureProvider.h>
#include <utils/Entity.h>
#include <utils/EntityManager.h>

#include <ibl/CubemapUtils.h>
#include <ktxreader/Ktx1Reader.h>

#include "FTScene.h"
#include "FTView.h"

#include "pcv_mat.h"
#ifdef HAS_ENVIRONMENT
#include "ibl.h"
#include "skybox.h"
#endif


#include "imgui/imgui.h"

#include "node/Node.h"
#include "node/GltfNode.h"
#include "node/MeshNode.h"
#include "node/Geometry.h"
#include "node/ShapeNode.h"

using namespace filament;
using namespace filament::math;

namespace {

mat4f fit_to_unit_cube(const Aabb &bounds, float zoffset)
{
  float3 minpt = bounds.min;
  float3 maxpt = bounds.max;
  float maxExtent;
  maxExtent = std::max(maxpt.x - minpt.x, maxpt.y - minpt.y);
  maxExtent = std::max(maxExtent, maxpt.z - minpt.z);
  float scaleFactor = 2.0f / maxExtent;
  float3 center = (minpt + maxpt) / 2.0f;
  center.z += zoffset / scaleFactor;
  return mat4f::scaling(float3(scaleFactor)) * mat4f::translation(-center);
}

std::vector<uint8_t> readfile(const std::string &path)
{
  std::ifstream file(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), {});
}

} // namespace

namespace fv {

FTScene::FTScene()
  : TScene()
{
}

FTScene::~FTScene()
{
  stopLoad();
  for (auto &iter : _nodes) {
    iter.second->release(_engine);
  }
  delete _stbProvider;
  delete _ktxProvider;
  delete _webpProvider;

  if (!_engine)
    return;

  _engine->destroy(_default_material);
  _engine->destroy(_basic_material);
  _engine->destroy(_scene);
  _engine->destroy(_skybox_tex);
  _engine->destroy(_skybox);
  _engine->destroy(_ibl_tex);
  _engine->destroy(_ibl);

  _engine->destroy(utils::Entity::import(_sunLight));
}

void FTScene::setEnvironment(const std::string_view &prefix, bool filter)
{
  using namespace filament;

  auto light = utils::EntityManager::get().create();
  LightManager::Builder(LightManager::Type::SUN)
    .color(Color::toLinear<ACCURATE>(sRGBColor(0.98f, 0.92f, 0.89f)))
    .intensity(100000)
    .direction({1, -1.0, -1})
    .sunAngularRadius(1.9f)
    .castShadows(false)
    .sunHaloSize(10.0f)
    .sunHaloFalloff(80.f)
    .build(*_engine, light);
  _scene->addEntity(light); // 影响场景光照和天空上的太阳
  _sunLight = light.getId();

  auto create_ktx = [](const std::string &path) {
    using namespace std;
    ifstream file(path, ios::binary);
    vector<uint8_t> contents((istreambuf_iterator<char>(file)), {});
    return new image::Ktx1Bundle(contents.data(), contents.size());
  };

  image::Ktx1Bundle *ibl_ktx = nullptr;
  image::Ktx1Bundle *skybox_ktx = nullptr;

  std::string ibl_path = std::string(prefix) + "_ibl.ktx";
  std::string skybox_path = std::string(prefix) + "_skybox.ktx";
  if (std::filesystem::exists(ibl_path) && std::filesystem::exists(skybox_path)) {
    ibl_ktx = create_ktx(ibl_path);
    skybox_ktx = create_ktx(skybox_path);
  } else {
#ifdef HAS_ENVIRONMENT
    ibl_ktx = new image::Ktx1Bundle(::ibl, ibl_length);
    skybox_ktx = new image::Ktx1Bundle(skybox, skybox_length);
#endif
  }

  if (ibl_ktx && skybox_ktx) {
    _ibl_tex = ktxreader::Ktx1Reader::createTexture(_engine, ibl_ktx, true);
    _ibl = IndirectLight::Builder()
             //.irradiance(3, irr_sh)
             .intensity(30000)
             .reflections(_ibl_tex)
             .build(*_engine);
    _scene->setIndirectLight(_ibl);

    _skybox_tex = ktxreader::Ktx1Reader::createTexture(_engine, skybox_ktx, true);
    _skybox = Skybox::Builder().showSun(true).environment(_skybox_tex).build(*_engine);
    _skybox->setLayerMask(0xff, skyboxLayer);
    _scene->setSkybox(_skybox);
  }
}

void FTScene::showModel(int id, bool show)
{
  auto iter = _nodes.find(id);
  if (iter == _nodes.end())
    return;
  auto &rds = iter->second->entities();
  auto &rm = _engine->getRenderableManager();
  for (auto &e : rds) {
    auto instance = rm.getInstance(utils::Entity::import(e));
    auto mask = rm.getLayerMask(instance);
    rm.setLayerMask(instance, 0x255, show ? 1 : 0);
  }
}

void FTScene::removeModel(int id)
{
  auto iter = _nodes.find(id);
  if (iter == _nodes.end())
    return;
  for (auto entity : iter->second->entities())
    _scene->remove(utils::Entity::import(entity));
  iter->second->release(_engine);
  _nodes.erase(iter);
}

void FTScene::clearModels()
{
  _context->post([this] {
    while (!_nodes.empty())
      removeModel(_nodes.begin()->first);
    return 0;
  });
}

void FTScene::addNode(const std::shared_ptr<Node> &node)
{
  node->build(_engine, _default_material);
  _nodes.insert_or_assign(node->id(), node);

  auto &ents = node->entities();

  for (auto ent : ents) {
    _scene->addEntity(utils::Entity::import(ent));
  }
}

std::shared_ptr<Node> FTScene::findNode(uint32_t ent)
{
  for (auto &iter : _nodes) {
    auto rds = iter.second->entities();
    for (auto &r : rds) {
      if (r == ent)
        return iter.second;
    }
  }
  return nullptr;
}

int FTScene::loadModel(const std::string &file, float size)
{
  if (file.ends_with("gltf") || file.ends_with("glb")) {
    auto node = std::make_shared<GltfNode>();
    prepare(node, [this, file, node] {
      if (!node->load(file))
        return;
      _context->post([this, node, started = false]() mutable {
        if (!started) {
          started = true;
          if (!node->build(this)) {
            node->release(_engine);
            return 0;
          }
          _nodes.insert_or_assign(node->id(), node);
        }
        if (!_nodes.contains(node->id()))
          return 0;
        if (!node->finishLoading())
          return 1;
        for (auto entity : node->entities())
          _scene->addEntity(utils::Entity::import(entity));
        return 0;
      });
    });
    return node->id();
  }

  auto node = std::make_shared<MeshNode>();
  prepare(node, [this, file, node] {
    auto source = _meshLoader ? _meshLoader(file) : nullptr;
    if (!source)
      return;
    node->setSource(std::move(source));
    _context->post([this, node] {
      node->build(_engine, _basic_material, _default_material);
      addNode(node);
      return 0;
    });
  });

  return node->id();
}

void FTScene::stopLoad()
{
  for (auto &task : _loadTasks)
    task.future.wait();
  _loadTasks.clear();
}

void FTScene::initialize(filament::Engine *engine)
{
  if (_initialized)
    return;

  _initialized = true;

  _engine = engine;
  _scene = _engine->createScene();
  _stbProvider = filament::gltfio::createStbProvider(engine);
  _ktxProvider = filament::gltfio::createKtx2Provider(engine);
  _webpProvider = filament::gltfio::createWebpProvider(engine);

  {
    auto basic_mtl = filament::Material::Builder().package(PCV_MAT_BASIC_DATA, PCV_MAT_BASIC_SIZE).build(*_engine);
    basic_mtl->setDefaultParameter("baseColor", RgbType::LINEAR, float3{0.8});
    _basic_material = basic_mtl;

    auto def_mtl = filament::Material::Builder().package(PCV_MAT_DEFAULT_DATA, PCV_MAT_DEFAULT_SIZE).build(*_engine);
    def_mtl->setDefaultParameter("baseColor", RgbType::LINEAR, float3{0.8});
    def_mtl->setDefaultParameter("metallic", 0.0f);
    def_mtl->setDefaultParameter("roughness", 0.4f);
    def_mtl->setDefaultParameter("reflectance", 0.5f);
    _default_material = def_mtl;

    // auto legacy_mtl = filament::Material::Builder().package(PCV_MAT_LEGACY_DATA, PCV_MAT_LEGACY_SIZE).build(*_engine);
    //_legacy_material = legacy_mtl;
  }

  // setEnvironment();
  setEnvironment("D:/04_Dev/0/filament/install/bin/assets/ibl/lightroom_14b/lightroom_14b");
  // setEnvironment("D:\\49_temp\\engine\\examples\\assets\\hdri\\hdri");
  // setEnvironment("D:\\06_Test\\godot\\gd_material\\materials\\texture\\background\\background");
}

void FTScene::process(double timestamp)
{
  for (auto &iter : _nodes) {
    iter.second->update(timestamp);
  }
}

void FTScene::prepare(const std::shared_ptr<Node> &node, std::function<void()> task)
{
  for (auto iter = _loadTasks.begin(); iter != _loadTasks.end();) {
    if (iter->future.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
      iter = _loadTasks.erase(iter);
    else
      ++iter;
  }
  _loadTasks.push_back({node, std::async(std::launch::async, [task = std::move(task)] {
                          try {
                            task();
                          } catch (const std::exception &error) {
                            std::cerr << "Model preparation failed: " << error.what() << '\n';
                          } catch (...) {
                            std::cerr << "Model preparation failed with an unknown exception\n";
                          }
                        })});
}

} // namespace fv
