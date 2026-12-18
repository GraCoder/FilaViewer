#include <functional>
#include <algorithm>
#include <future>
#include <stdexcept>
#include <string>


#include <SDL3/SDL.h>

#include "RenderContext.h"
#include "node/MeshSource.h"

#include "FTView.h"
#include "FTScene.h"
#include "FTWin.h"
#include "op/ManipOperator.h"
#include "op/PickOperator.h"
#include "op/ViewAxisOperator.h"
#include "op/Handler.h"

void *native_window(SDL_Window *win)
{
  auto props = SDL_GetWindowProperties(win);
  if (props == 0)
    return nullptr;
  return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
}

IWin *IWin::create(IWin *s, bool) { return new fv::FTWin(static_cast<fv::FTWin *>(s)); }

void IWin::destroy(IWin *win)
{
  fv::FTWin *w = static_cast<fv::FTWin *>(win);
  delete w;
}

namespace fv {

FTWin::FTWin(FTWin *win)
  : TWin()
{
  _renderc = std::make_unique<RenderContext>();
  _view = std::static_pointer_cast<FTView>(FTView::create());

  auto scene = std::static_pointer_cast<FTScene>(FTScene::create());
  scene->setMeshLoader([](const std::string &file) -> std::shared_ptr<MeshSource> {
    auto source = std::make_shared<MeshSource>();
    return source->load(file) ? source : nullptr;
  });
  scene->setContext(_winc);
  _view->setScene(scene);

  _manip = std::make_shared<ManipOperator>();
  _operators.emplace_back(std::make_shared<PickOperator>(_view.get()));
  _operators.emplace_back(std::make_shared<ViewAxisOperator>(*_manip));
  regHandle(std::make_unique<AddShapeHandler>("AddCube"));
  regHandle(std::make_unique<AddShapeHandler>("AddSphere"));
  regHandle(std::make_unique<ZoomToHandler>());
  regHandle(std::make_unique<RemoveModelHandler>());
}

void FTWin::registPick(const std::function<void(unsigned int)> &callback)
{
  for (auto &op : _operators) {
    if (auto *pick = dynamic_cast<PickOperator *>(op.get()))
      pick->setcb(callback);
  }
}

bool FTWin::operEvent(const SDL_Event *event)
{
  for (auto iter = _operators.rbegin(); iter != _operators.rend(); ++iter)
    if ((*iter)->handle(_view.get(), event))
      return true;
  return false;
}

void FTWin::operFrame(const Frame &frame)
{
  for (auto iter = _operators.rbegin(); iter != _operators.rend(); ++iter)
    (*iter)->newFrame(_view.get(), frame);
}

void FTWin::regHandle(std::unique_ptr<Handler> handler)
{
  const auto id = std::hash<std::string>{}(std::string(handler->name()));
  _handlers.insert_or_assign(id, std::move(handler));
}

FTWin::~FTWin()
{
  _close = true;
  if (_thread)
    _thread->join();
}

uint64_t FTWin::exec(bool thread)
{
  std::promise<uint64_t> windowPromise;
  std::future<uint64_t> winId = windowPromise.get_future();

  auto run = [this, thread, promise = std::move(windowPromise)]() mutable {
    if (!SDL_Init(SDL_INIT_VIDEO))
      throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());

    createWindow(thread);

    void *nativeWindow = native_window(_window);
    if (!nativeWindow)
      throw std::runtime_error(std::string("Could not obtain the native window: ") + SDL_GetError());

    _winid = reinterpret_cast<uint64_t>(nativeWindow);
    promise.set_value(_winid);

    pollEvents();

    clean();

    if (_window) {
      SDL_DestroyWindow(_window);
      _window = nullptr;
    }

    _winid = 0;

    SDL_Quit();
  };

  if (thread) {
    _thread = std::make_unique<std::thread>(std::move(run));
    return winId.get();
  }

  run();
  return winId.get();
}

void FTWin::configCamera()
{
  if (_width == 0 || _height == 0)
    return;

  _view->setViewport(0, 0, _width, _height);
}

void FTWin::clean()
{
  _view->scene()->stopLoad();
  _winc->shutdown();

  _operators.clear();

  if (_view)
    _view.reset();

  _renderc->release();
}

void FTWin::setupGui()
{
  _renderc->setupGui(
    _width, _height, [](void *, const char *text) { SDL_SetClipboardText(text); }, [](void *) -> const char * { return SDL_GetClipboardText(); });
}

void FTWin::createWindow(bool thread)
{
  uint32_t flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN;
  flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (thread)
    flags |= SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS;

  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
  SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");
  // SDL_SetHint("SDL_BORDERLESS_RESIZABLE_STYLE", "0");
  auto win = SDL_CreateWindow("FilaWin", _width, _height, flags);
  if (!win)
    throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());

  _window = win;
  SDL_SyncWindow(win);
}

void FTWin::realizeContext()
{
  if (_realized)
    return;

  int pixelWidth = 0, pixelHeight = 0;
  if (!SDL_GetWindowSizeInPixels(_window, &pixelWidth, &pixelHeight))
    throw std::runtime_error(std::string("Could not query window pixel size: ") + SDL_GetError());
  _width = static_cast<uint32_t>(pixelWidth);
  _height = static_cast<uint32_t>(pixelHeight);

  _renderc->initialize(reinterpret_cast<void *>(_winid), *_view, _width, _height);
  configCamera();
  setupGui();
  _realized = true;
}

void FTWin::pollEvents()
{
  realizeContext();

  constexpr int max_event = 8;
  SDL_Event events[max_event];

  constexpr uint32_t idleAfterMs = 3000;
  constexpr uint32_t idleIntervalMs = 1000 / 5;
  constexpr uint32_t activeIntervalMs = 1000 / 120;
  uint64_t frameCount = 0, submitted = 0;
  uint64_t lastActivity = SDL_GetTicks(), fpsTimeStamp = lastActivity;

  while (true) {
    int event_count = 0;
    const uint64_t timeStamp = SDL_GetTicks();
    const Frame frame{timeStamp, ++frameCount};
    _renderc->beginFrame(frame); operFrame(frame);
    while (event_count < max_event && SDL_PollEvent(&events[event_count])) ++event_count;
    for (int i = 0; i < event_count; i++) {
      const SDL_Event &event = events[i];
      switch (event.type) {
      case SDL_EVENT_QUIT: {
        view()->release();
        goto end;
        break;
      }
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
        if (event.window.windowID == SDL_GetWindowID(_window)) {
          view()->release();
          goto end;
        }
        break;
      }
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP:
      case SDL_EVENT_TEXT_INPUT:
      case SDL_EVENT_MOUSE_WHEEL:
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
      case SDL_EVENT_MOUSE_MOTION: {
        lastActivity = timeStamp;
        if (_renderc->guiEvent(event)) continue;
        break;
      }
      case SDL_EVENT_DROP_FILE: {
        // SDL_free(event.drop.file);
        break;
      }
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
        lastActivity = timeStamp;
        int pixelWidth = 0, pixelHeight = 0;
        if (SDL_GetWindowSizeInPixels(_window, &pixelWidth, &pixelHeight) && pixelWidth > 0 && pixelHeight > 0) {
          resize(pixelWidth, pixelHeight);
          _renderc->resize(pixelWidth, pixelHeight);
        }
        break;
      }
      case SDL_EVENT_WINDOW_EXPOSED:
      case SDL_EVENT_WINDOW_SHOWN: {
        lastActivity = timeStamp;
        break;
      }
      default:
        break;
      }

      if (!operEvent(&event))
        _manip->handle(_view.get(), &event);
    }

    _renderc->execute();

    {
      _manip->process(timeStamp);
      {
        tg::vec3d eye, target, up;
        _manip->getLookAt(eye, target, up);
        _view->lookAt(eye, target, up);
      }

      view()->scene()->process(timeStamp);
      _winc->execute();
    }

    if (timeStamp - fpsTimeStamp >= 1000) {
      _fps = submitted * 1000.0f / (timeStamp - fpsTimeStamp);
      _gpuTime = submitted ? _renderc->gpuTime() : 0.0;
      fpsTimeStamp = timeStamp;
      submitted = 0;
    }

    _view->setDisplayScale(SDL_GetWindowDisplayScale(_window));
    if (_renderc->endFrame(*_view)) ++submitted;

    const uint64_t elapsedMs = SDL_GetTicks() - timeStamp;
    if (timeStamp - lastActivity < idleAfterMs) {
      if (elapsedMs < activeIntervalMs)
        SDL_Delay(static_cast<Uint32>(activeIntervalMs - elapsedMs));
    } else {
      if (elapsedMs < idleIntervalMs)
        SDL_WaitEventTimeout(nullptr, static_cast<Sint32>(idleIntervalMs - elapsedMs));
    }
  }
end:
  _close = true;
}

} // namespace fv
