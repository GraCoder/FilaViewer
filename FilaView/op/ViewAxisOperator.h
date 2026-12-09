#pragma once

#include "TOperator.h"

namespace fv {

class ManipOperator;

class ViewAxisOperator : public TOperator {
public:
  explicit ViewAxisOperator(ManipOperator &manip) : _manip(manip) {}
  bool handle(TView *view, const SDL_Event *event) override;

private:
  ManipOperator &_manip;
  bool _pressed = false;
  int _pressedAxis = -1;
};

} // namespace fv
