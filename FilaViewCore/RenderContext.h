#pragma once

#include <cstdint>
#include "FilaViewCoreExport.h"
#include "FilaDef.h"

union SDL_Event;
namespace filament {
class Engine;
class Renderer;
class SwapChain;
class View;
}
namespace filagui { class ImGuiHelper; }

namespace fv {
class FTView;

class FILAVIEWCORE_EXPORT RenderContext {
public:
  RenderContext();
  ~RenderContext();
  void initialize(void *window, FTView &view, uint32_t width, uint32_t height);
  void setupGui(uint32_t width, uint32_t height,
                void (*setClipboard)(void *, const char *), const char *(*getClipboard)(void *));
  bool handleGuiEvent(const SDL_Event &event);
  void resize(uint32_t width, uint32_t height);
  void execute();
  void beginFrame(const Frame &frame);
  void endFrame(FTView &view);
  void release();

private:
  filament::Engine *_engine = nullptr;
  filament::Renderer *_renderer = nullptr;
  filament::SwapChain *_swapchain = nullptr;
  filament::View *_guiView = nullptr;
  filagui::ImGuiHelper *_gui = nullptr;
};
} // namespace fv
