#pragma once

#include <filament/Engine.h>
#include <string>
#include <vector>
#include "node/Node.h"

namespace filament {
namespace gltfio {
class AssetLoader;
class FilamentAsset;
class FilamentInstance;
class ResourceLoader;
class MaterialProvider;
} // namespace gltfio
} // namespace filament


namespace fv {

class FTScene;

class GltfNode : public Node {
  using Base = Node;

public:
  GltfNode();
  ~GltfNode();
  bool load(const std::string &file);
  bool build(FTScene *scene);
  bool finishLoading();

  void update(double timestamp) override;

  void release(filament::Engine *) override;

  void setFadeDuration(float f) { _fadeDuration = f; }

private:
  void clearResourceLoader();
  filament::Engine *_engine = nullptr;
  std::string _file;
  std::vector<uint8_t> _data;
  filament::gltfio::ResourceLoader *_resources = nullptr;
  filament::gltfio::MaterialProvider *_materials = nullptr;
  bool _resetPose = false;
  float _fadeDuration = 0.5f;

  bool _resetAnimation = true;
  double _preStamp = 0, _curStamp = 0;

  int _preAnimation = -1, _curAnimation = 0;

  filament::gltfio::AssetLoader *_loader = nullptr;
  filament::gltfio::FilamentAsset *_asset = nullptr;

  absl::InlinedVector<filament::gltfio::FilamentInstance *, 4> _instances;
};

} // namespace fv} // namespace fv
