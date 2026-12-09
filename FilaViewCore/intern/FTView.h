#pragma once

#include <functional>
#include <memory>

#include "TView.h"

namespace filament {
class View;
class Engine;
class Renderer;
} // namespace filament

namespace fv {

class FTScene;
class ViewAxis;

class FILAVIEWCORE_EXPORT FTView : public TView
{
  friend class TView;

public:
  FTView();
  ~FTView();
  FTView(const FTView &) = delete;
  FTView &operator=(const FTView &) = delete;

  filament::Engine *engine() { return _engine; }

  filament::View *view() { return _view; }
  operator filament::View *() { return _view; }

  void render(filament::Renderer *);
  void renderAxis(filament::Renderer *);
  ViewAxis *viewAxis() const { return _viewAxis.get(); }
  void setDisplayScale(float scale);
  void lookAt(const tg::vec3d &eye, const tg::vec3d &target, const tg::vec3d &up);
  void pick(int x, int y, const std::function<void(uint32_t)> &callback);
  bool framing(int id, tg::vec3d &center, double &distance);
  bool bounds(int id, tg::vec3d &lower, tg::vec3d &upper);

public:
  void realize(filament::Engine *engine);

  const std::shared_ptr<FTScene> &scene() { return _scene; }
  void setScene(const std::shared_ptr<FTScene> &scene);

public:
  void resetProjection();
  void setOrthographic(bool enabled, double distance);
  bool orthographic() const { return _orthographic; }

  void release();

public:
  void setViewport(int x, int y, uint32_t w, uint32_t h);

private:
  filament::Engine *_engine = nullptr;
  filament::View *_view = nullptr;
  filament::View *_skyView = nullptr;

  bool _orthographic = false;
  double _orthoDistance = 100;
  std::shared_ptr<FTScene> _scene = nullptr;
  std::unique_ptr<ViewAxis> _viewAxis;
};

} // namespace fv
