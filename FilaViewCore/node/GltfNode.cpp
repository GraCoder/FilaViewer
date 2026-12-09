#include "GltfNode.h"
#include "intern/FTScene.h"
#include <fstream>
#include <filesystem>

#include <filament/TransformManager.h>
#include <ktxreader/Ktx1Reader.h>
#include <gltfio/AssetLoader.h>
#include <gltfio/MaterialProvider.h>
#include <gltfio/materials/uberarchive.h>
#include <gltfio/ResourceLoader.h>
#include <gltfio/Animator.h>
#include <utils/Path.h>

#include <math/TVecHelpers.h>

using namespace filament::gltfio;

namespace fv {

GltfNode::GltfNode()
  : Node()
{
}

GltfNode::~GltfNode() {}

void GltfNode::clearResourceLoader()
{
  delete _resources;
  _resources = nullptr;
}

bool GltfNode::load(const std::string &file)
{
  std::ifstream stream(std::filesystem::u8path(file), std::ios::binary | std::ios::ate);
  if (!stream || stream.tellg() <= 0)
    return false;
  _file = utils::Path(file).getAbsolutePath();
  _data.resize(static_cast<size_t>(stream.tellg()));
  stream.seekg(0);
  return bool(stream.read(reinterpret_cast<char *>(_data.data()), _data.size()));
}

bool GltfNode::build(FTScene *scene)
{
  if (_data.empty())
    return false;
  auto *engine = scene->engine();
  _engine = engine;
  _materials = createUbershaderProvider(engine, UBERARCHIVE_DEFAULT_DATA,
      UBERARCHIVE_DEFAULT_SIZE);
  _loader = AssetLoader::create({engine, _materials});
  _asset = _loader->createAsset(_data.data(), _data.size());
  _data.clear();
  if (!_asset)
    return false;

  ResourceConfiguration configuration = {};
  configuration.engine = engine;
  configuration.gltfPath = _file.c_str();
  configuration.normalizeSkinningWeights = true;
  _resources = new ResourceLoader(configuration);
  _resources->addTextureProvider("image/png", scene->stbProvider());
  _resources->addTextureProvider("image/jpeg", scene->stbProvider());
  _resources->addTextureProvider("image/ktx2", scene->ktxProvider());
  if (auto *provider = scene->webpProvider())
    _resources->addTextureProvider("image/webp", provider);
  return _resources->asyncBeginLoad(_asset);
}

bool GltfNode::finishLoading()
{
  if (!_resources)
    return true;
  _resources->asyncUpdateLoad();
  if (_resources->asyncGetLoadProgress() < 1.0f)
    return false;

  using namespace filament;
  using namespace filament::math;
  using namespace filament::math::details;
  auto *asset = _asset;
  auto *engine = _engine;
  if (asset->getInstance())
    asset->getInstance()->recomputeBoundingBoxes();

  //_scene->addEntities(asset->getLightEntities(), asset->getLightEntityCount());
  auto &tm = engine->getTransformManager();
  {
    auto root = tm.getInstance(asset->getRoot());
    auto instance = asset->getInstance();
    auto aabb = instance ? instance->getBoundingBox() : asset->getBoundingBox();
    const float diameter = length(aabb.extent()) * 2;
    float s = diameter > 0.0f ? 10.0f / diameter : 1.0f;
    filament::math::mat4f transform = mat4f::scaling(float3(s, s, s));
    tm.setTransform(root, transform);
  }

  for (int i = 0, n = asset->getRenderableEntityCount(); i < n; i++) {
    auto ent = asset->getRenderableEntities()[i];
    _entities.push_back(ent.getId());
    // auto ri = rm.getInstance(ent);
    // rm.setScreenSpaceContactShadows(ri, true);
  }

  for (int i = 0, n = asset->getAssetInstanceCount(); i < n; i++) {
    _instances.push_back(asset->getAssetInstances()[i]);
  }

  asset->releaseSourceData();
  clearResourceLoader();
  return true;
}

void GltfNode::update(double timestamp)
{
  if (_resources) return;
  if (_resetAnimation) {
    _preStamp = _curStamp;
    _curStamp = timestamp;
    _resetAnimation = false;
  }

  const double elapsedSeconds = (timestamp - _curStamp) / 1000.0;

  for (auto &instance : _instances) {
    Animator &animator = *instance->getAnimator();
    const size_t animationCount = animator.getAnimationCount();
    if (animationCount > 0 && _curAnimation >= 0) {
      if (_curAnimation == animationCount) {
        for (size_t i = 0; i < animationCount; i++) {
          animator.applyAnimation(i, elapsedSeconds);
        }
      } else {
        animator.applyAnimation(_curAnimation, elapsedSeconds);
      }
      if (elapsedSeconds < _fadeDuration && _preAnimation >= 0 && _preAnimation != animationCount) {
        const double previousSeconds = timestamp - _preStamp;
        const float lerpFactor = elapsedSeconds / _fadeDuration;
        animator.applyCrossFade(_preAnimation, previousSeconds, lerpFactor);
      }
    }
    if (_resetPose) {
      animator.resetBoneMatrices();
    } else {
      animator.updateBoneMatrices();
    }
  }
}

void GltfNode::release(filament::Engine *engine)
{
  if (_resources) {
    _resources->asyncCancelLoad();
  }
  clearResourceLoader();
  if (_loader) {
    if (_asset) {
      _loader->destroyAsset(_asset);
      _asset = nullptr;
    }
    AssetLoader::destroy(&_loader);
  }
  if (_materials) {
    _materials->destroyMaterials();
    delete _materials;
    _materials = nullptr;
  }
  _instances.clear();
  // AssetLoader owns the renderable entities.
  _entities.clear();
  Base::release(engine);
}

} // namespace fv
