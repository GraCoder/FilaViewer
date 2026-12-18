#pragma once

#include <cstdint>
#include <functional>
#include <vector>
#include <future>
#include <tmath.h>
#include <filament/Box.h>

#include "TScene.h"
#include "tsl/robin_map.h"

namespace filament {
class View;
class Scene;
class Engine;
class Skybox;
class Texture;
class Material;
class IndirectLight;
namespace gltfio {
class TextureProvider;
}
} // namespace filament

class MeshSource;

namespace fv {

class FTView;
class GltfNode;

class FILAVIEWCORE_EXPORT FTScene : public TScene
{
public:
  FTScene();
  ~FTScene();
  FTScene(const FTScene &) = delete;
  FTScene &operator=(const FTScene &) = delete;

  static constexpr uint8_t skyboxLayer = 0x80;

  filament::Engine *engine() { return _engine; }

  operator filament::Scene *() { return _scene; }
  filament::Scene *filaScene() { return _scene; }

  const filament::Material *basicMaterial() { return _basic_material; }
  const filament::Material *defaultMaterial() { return _default_material; }
  filament::gltfio::TextureProvider *stbProvider() { return _stbProvider; }
  filament::gltfio::TextureProvider *ktxProvider() { return _ktxProvider; }
  filament::gltfio::TextureProvider *webpProvider() { return _webpProvider; }

  void setEnvironment(const std::string_view &prefix = "", bool filter = false);

public:
  void showModel(int id, bool show);
  void removeModel(int id);
  void clearModels();

  void addNode(const std::shared_ptr<Node> &node);
  std::shared_ptr<Node> findNode(uint32_t ent);

  // Loading submission and shutdown must be called from the UI thread.
  int loadModel(const std::string &file, float sz);
  using MeshLoader = std::function<std::shared_ptr<MeshSource>(const std::string &)>;
  void setMeshLoader(MeshLoader loader) { _meshLoader = std::move(loader); }
  void stopLoad();

public:
  void initialize(filament::Engine *engine);

  void process(double delta);

private:
  void prepare(const std::shared_ptr<Node> &node, std::function<void()> task);

private:
  bool _initialized = false;
  MeshLoader _meshLoader;
  filament::Engine *_engine = nullptr;
  filament::Scene *_scene = nullptr;
  filament::gltfio::TextureProvider *_stbProvider = nullptr;
  filament::gltfio::TextureProvider *_ktxProvider = nullptr;
  filament::gltfio::TextureProvider *_webpProvider = nullptr;

  filament::Texture *_skybox_tex = nullptr;
  filament::Skybox *_skybox = nullptr;
  filament::Texture *_ibl_tex = nullptr;
  filament::IndirectLight *_ibl = nullptr;

  filament::Material const *_basic_material = nullptr;
  filament::Material const *_default_material = nullptr;
  // filament::Material const *_legacy_material = nullptr;
  filament::Material const *_depth_material = nullptr;

  uint32_t _sunLight = 0;
  uint32_t _point_count = 0;

  struct LoadTask {
    std::shared_ptr<Node> node;
    std::future<void> future;
  };
  std::vector<LoadTask> _loadTasks;
};

} // namespace fv
