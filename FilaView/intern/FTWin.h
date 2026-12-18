#pragma once

#include "TWin.h"
#include "FilaDef.h"
#include "intern/FTView.h"

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

union SDL_Event;
class SDL_Window;

namespace fv {

class Handler;
class TOperator;
class ManipOperator;
class RenderContext;

class FTWin : public TWin
{
  friend class TWin;

public:
  FTWin(FTWin *);
  ~FTWin();

  uint64_t exec(bool thread);

  SDL_Window *window() { return _window; }
  double gpuTime() const { return _gpuTime; }
  float  renderFps() const { return _fps; }

  FTView *view(int id = 0) override { return _view.get(); }

  const std::shared_ptr<ManipOperator> &manip() { return _manip; }
  void registPick(const std::function<void(unsigned int)> &callback);
  void regHandle(std::unique_ptr<Handler> handler);

private:
  void createWindow(bool thread);

  void realizeContext();

  void configCamera();

  void clean();

  void setupGui();

  void pollEvents();
  bool operEvent(const SDL_Event *event);
  void operFrame(const Frame &frame);

private:
  bool _realized = false;
  std::atomic_bool _close = false;

  SDL_Window *_window = nullptr;
  uint64_t _winid = 0;

  float _fps = 0;
  double _gpuTime = 0;

  std::shared_ptr<FTView> _view = nullptr;
  std::unique_ptr<std::thread> _thread;
  std::unique_ptr<RenderContext> _renderc;

  std::shared_ptr<ManipOperator> _manip = nullptr;

  std::vector<std::shared_ptr<TOperator>> _operators;
};

} // namespace fv
