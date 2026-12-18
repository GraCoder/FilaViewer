#include "RenderContext.h"

#include <stdexcept>
#include <SDL3/SDL_events.h>
#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <filament/SwapChain.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include "intern/FTView.h"
#include "imgui/ImGuiHelper.h"
#include "imgui/imgui.h"

namespace fv {
RenderContext::RenderContext() = default;
RenderContext::~RenderContext() { release(); }

void RenderContext::initialize(void *window, FTView &view, uint32_t width, uint32_t height)
{
  using namespace filament;
  _engine = Engine::Builder().backend(Engine::Backend::VULKAN).build();
  if (!_engine) _engine = Engine::Builder().backend(Engine::Backend::OPENGL).build();
  if (!_engine) throw std::runtime_error("Filament engine creation failed.");
  view.realize(_engine);
  _swapchain = _engine->createSwapChain(window, SwapChain::CONFIG_HAS_STENCIL_BUFFER);
  _renderer = _engine->createRenderer();
  if (!_swapchain || !_renderer) throw std::runtime_error("Filament renderer creation failed.");
  _renderer->setClearOptions({.clearColor = {0, 0, 0, 1}, .clear = true});
  resize(width, height);
}

void RenderContext::setupGui(uint32_t width, uint32_t height,
    void (*setClipboard)(void *, const char *), const char *(*getClipboard)(void *))
{
  if (_gui) return;
  _guiView = _engine->createView();
  _guiView->setViewport({0, 0, width, height});
  _gui = new filagui::ImGuiHelper(_engine, _guiView);
  _gui->setDisplaySize(width, height);
  auto &io = ImGui::GetIO();
  io.SetClipboardTextFn = setClipboard;
  io.GetClipboardTextFn = getClipboard;
  io.ClipboardUserData = nullptr;
}

void RenderContext::resize(uint32_t width, uint32_t height)
{
  if (_gui) _gui->setDisplaySize(width, height);
  if (_guiView) _guiView->setViewport({0, 0, width, height});
}

void RenderContext::release()
{
  if (!_engine) return;
  delete _gui;
  _gui = nullptr;
  _engine->destroy(_guiView);
  _guiView = nullptr;
  _engine->destroy(_renderer);
  _renderer = nullptr;
  _engine->destroy(_swapchain);
  _swapchain = nullptr;
  filament::Engine::destroy(_engine);
  _engine = nullptr;
}

bool RenderContext::guiEvent(const SDL_Event &event)
{
  if (!_gui) return false;
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN: return _gui->keyDn(event.key);
  case SDL_EVENT_KEY_UP: return _gui->keyUp(event.key);
  case SDL_EVENT_TEXT_INPUT: return _gui->inputText(event.text.text);
  case SDL_EVENT_MOUSE_WHEEL: return _gui->mouseWheel(event.wheel);
  case SDL_EVENT_MOUSE_BUTTON_DOWN: return _gui->mouseButtonDn(event.button);
  case SDL_EVENT_MOUSE_BUTTON_UP: return _gui->mouseButtonUp(event.button);
  case SDL_EVENT_MOUSE_MOTION: return _gui->mouseMove(event.motion);
  default: return false;
  }
}

void RenderContext::execute()
{
  if (!UTILS_HAS_THREADING) _engine->execute();
}

void RenderContext::beginFrame(const Frame &frame)
{
  if (_gui) _gui->beginFrame(frame);
}

bool RenderContext::endFrame(FTView &view)
{
  if (_gui) _gui->endFrame();
  if (_renderer->beginFrame(_swapchain)) {
    view.render(_renderer);
    if (_guiView) _renderer->render(_guiView);
    _renderer->endFrame();
    return true;
  }
  return false;
}

double RenderContext::gpuTime() const 
{
  int samples = 0; double totalNs = 0;
  for (const auto &info : _renderer->getFrameInfoHistory(8)) {
    if (info.gpuFrameDuration <= 0)
      continue;
    totalNs += info.gpuFrameDuration;
    ++samples;
  }
  return samples ? totalNs / samples / 1e6 : 0.0;
}

} // namespace fv
