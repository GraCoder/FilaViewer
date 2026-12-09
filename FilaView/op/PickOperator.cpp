#include <SDL3/SDL.h>
#include "intern/FTScene.h"
#include "intern/FTView.h"
#include "node/Node.h"
#include "ViewAxis.h"
#include "PickOperator.h"
#include "imgui/imgui.h"

namespace fv {

PickOperator::PickOperator(TView *view)
  : TOperator()
  , _view(view)
{
}

PickOperator::~PickOperator() {}

bool PickOperator::mousePress(TView *view, const SDL_MouseButtonEvent &btn)
{
  if (btn.button != SDL_BUTTON_LEFT) return false;
  _pos = tg::vec2(btn.x, btn.y);
  return false;
}

bool PickOperator::mouseRelease(TView *view, const SDL_MouseButtonEvent &btn)
{
  if (btn.button != SDL_BUTTON_LEFT) return false;
  if (abs(_pos.x() - btn.x) > 3 || abs(_pos.y() - btn.y) > 3)
    return false;

  auto *window = SDL_GetWindowFromID(btn.windowID);
  int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
  SDL_GetWindowSize(window, &width, &height);
  SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight);
  if (width <= 0 || height <= 0) return false;
  const auto &vp = view->viewport();
  const int x = int(btn.x * pixelWidth / width) - vp.x();
  const int y = vp.w() - 1 - (int(btn.y * pixelHeight / height) - vp.y());
  if (x < 0 || y < 0 || x >= vp.z() || y >= vp.w()) return false;
  static_cast<FTView *>(view)->pick(x, y, [selected = _selected, callback = _fun](uint32_t id) {
    *selected = id;
    if (callback) callback(id);
  });
  return false;
}

void PickOperator::newFrame(TView *view, const Frame &frame)
{
  if (!*_selected) return;
  tg::vec3d lower, upper;
  if (!static_cast<FTView *>(view)->bounds(*_selected, lower, upper)) {
    *_selected = 0;
    return;
  }
  const auto center = (lower + upper) * 0.5;
  const auto size = upper - lower;
  float axisLeft, axisTop, axisRight, axisBottom;
  static_cast<FTView *>(view)->viewAxis()->widgetBounds(axisLeft, axisTop, axisRight, axisBottom);
  (void)axisLeft;
  (void)axisTop;
  const auto &vp = view->viewport();
  if (ImGui::Begin("Selected Node", nullptr,
                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
    const auto windowSize = ImGui::GetWindowSize();
    ImGui::SetWindowPos(ImVec2(vp.x() + axisRight - windowSize.x, axisBottom + 10.0f),
                        ImGuiCond_Always);
    ImGui::Text("Node ID: %u", static_cast<unsigned int>(*_selected));
    ImGui::Separator();
    ImGui::TextUnformatted("World Bounds");
    ImGui::Text("Min:    %.3f, %.3f, %.3f", lower.x(), lower.y(), lower.z());
    ImGui::Text("Max:    %.3f, %.3f, %.3f", upper.x(), upper.y(), upper.z());
    ImGui::Text("Center: %.3f, %.3f, %.3f", center.x(), center.y(), center.z());
    ImGui::Text("Size:   %.3f, %.3f, %.3f", size.x(), size.y(), size.z());
  }
  ImGui::End();
}

} // namespace fv
