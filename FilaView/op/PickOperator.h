#pragma once

#include "TOperator.h"
#include "TView.h"
#include "tvec.h"

namespace fv {

class PickOperator : public TOperator {
public:
  PickOperator(TView *view);
  ~PickOperator();

  void setcb(const std::function<void(unsigned int)> &fun) { _fun = fun; }
  void newFrame(TView *view, const Frame &frame) override;

  bool mousePress(TView *view, const SDL_MouseButtonEvent &btn) override;
  bool mouseRelease(TView *view, const SDL_MouseButtonEvent &btn) override;

private:
  tg::vec2 _pos;
  TView *_view = nullptr;

  std::function<void(unsigned int)> _fun;
  std::shared_ptr<uint32_t> _selected = std::make_shared<uint32_t>(0);
};

} // namespace fv
