#include "ViewAxisOperator.h"

#include <SDL3/SDL.h>
#include "ManipOperator.h"
#include "ViewAxis.h"
#include "intern/FTView.h"

namespace fv {

bool ViewAxisOperator::handle(TView *view, const SDL_Event *event)
{
  if (!view || !event)
    return false;
  auto *ftView = static_cast<FTView *>(view);
  auto *axis = ftView->viewAxis();
  if (!axis)
    return false;
  if (event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE || event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    axis->setPointer(-10000, -10000);
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
      _pressed = false;
      _pressedAxis = -1;
    }
    return false;
  }

  float x, y;
  SDL_WindowID windowId;
  if (event->type == SDL_EVENT_MOUSE_MOTION) {
    x = event->motion.x;
    y = event->motion.y;
    windowId = event->motion.windowID;
  } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
    x = event->button.x;
    y = event->button.y;
    windowId = event->button.windowID;
  } else {
    return false;
  }

  if (auto *window = SDL_GetWindowFromID(windowId)) {
    int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSize(window, &width, &height);
    SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight);
    if (width > 0 && height > 0) {
      x *= float(pixelWidth) / width;
      y *= float(pixelHeight) / height;
    }
  }
  const auto &viewport = view->viewport();
  x -= viewport.x();
  y -= viewport.y();
  axis->setPointer(x, y);
  if (event->type == SDL_EVENT_MOUSE_MOTION)
    return _pressed;
  if (event->button.button != SDL_BUTTON_LEFT)
    return false;
  if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && axis->contains(x, y)) {
    _pressed = true;
    _pressedAxis = axis->hitTest(x, y);
    return true;
  }
  if (event->type == SDL_EVENT_MOUSE_BUTTON_UP && _pressed) {
    if (_pressedAxis >= 0 && _pressedAxis == axis->hitTest(x, y))
      _manip.alignAxis(_pressedAxis, view);
    _pressed = false;
    _pressedAxis = -1;
    return true;
  }
  return false;
}

} // namespace fv
