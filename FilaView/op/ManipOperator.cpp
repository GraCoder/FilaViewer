#include <SDL3/SDL_events.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>

#include "TView.h"
#include "tmath.h"

#include "ManipOperator.h"
#include "intern/FTView.h"

#define THROW_EVENT SDL_EVENT_USER + 1000

namespace fv {

ManipOperator::ManipOperator()
{
  _upAxis = tg::vec3d(0, 1, 0);
  _rtAxis = tg::vec3d(1, 0, 0);
}

ManipOperator::~ManipOperator() {}

bool ManipOperator::process(double refTime)
{
  if (_aligning) {
    const double t = std::clamp((refTime - _alignStart) / 250.0, 0.0, 1.0);
    const double eased = t * t * (3.0 - 2.0 * t);
    double cosine = 0;
    for (int i = 0; i < 4; ++i)
      cosine += _alignFrom[i] * _alignTo[i];
    auto destination = _alignTo;
    if (cosine < 0) {
      destination = -destination;
      cosine = -cosine;
    }
    if (cosine > 0.9995) {
      _rotation = tg::normalize(_alignFrom * (1.0 - eased) + destination * eased);
    } else {
      const double angle = std::acos(std::clamp(cosine, 0.0, 1.0));
      _rotation = tg::normalize(_alignFrom * (std::sin((1 - eased) * angle) / std::sin(angle)) + destination * (std::sin(eased * angle) / std::sin(angle)));
    }
    if (t >= 1) {
      _aligning = false;
      _rotation = _alignTo;
      static_cast<FTView *>(_view)->setOrthographic(true, _distance);
    }
  }
  if (_throwTime > 0) {
    float f = 3 * (refTime - _refTime) / _throwTime;
    auto dx = _dx * f;
    auto dy = _dy * f;
    if (_throwButton == 1)
      performLeft(0, dx, dy);
    else if (_throwButton == 2)
      performRight(_view, dx, dy);
  }
  _refTime = refTime;
  return true;
}

void ManipOperator::getLookAt(tg::vec3d &eye, tg::vec3d &target, tg::vec3d &up)
{
  if (_upAxis && _rtAxis) {
    target = _target;
    up = _rotation * _upAxis.value();
    eye = _target + _rotation * tg::vec3d(0, 0, _distance);
  }
}

void ManipOperator::setPivot(const tg::vec3d &pos, double dis)
{
  _target = pos;
  _aligning = false;
  _distance = dis;
  _throwTime = 0;
}

void ManipOperator::setViewport(int w, int h) {}

void ManipOperator::alignAxis(int axis, TView *view)
{
  if (axis < 0 || axis > 5 || !view)
    return;
  _alignFrom = tg::normalize(_rotation);
  constexpr double halfPi = 1.5707963267948966;
  switch (axis) {
  case 0:
    _rotation = tg::quaternion<double>(halfPi, tg::vec3d(0, 1, 0));
    break;
  case 1:
    _rotation = tg::quaternion<double>(-halfPi, tg::vec3d(0, 1, 0));
    break;
  case 2:
    _rotation = tg::quaternion<double>(-halfPi, tg::vec3d(1, 0, 0));
    break;
  case 3:
    _rotation = tg::quaternion<double>(halfPi, tg::vec3d(1, 0, 0));
    break;
  case 4:
    _rotation = tg::quatd();
    break;
  case 5:
    _rotation = tg::quaternion<double>(halfPi * 2, tg::vec3d(0, 1, 0));
    break;
  default:
    return;
  }
  _alignTo = _rotation;
  _rotation = _alignFrom;
  _view = view;
  _alignStart = static_cast<double>(SDL_GetTicks());
  _aligning = true;
  _throwTime = 0;
}

bool ManipOperator::handle(TView *view, const SDL_Event *event)
{
  bool result = TOperator::handle(view, event);
  return result;
}

bool ManipOperator::mousePress(TView *view, const SDL_MouseButtonEvent &btn)
{
  _aligning = false;
  if (btn.button == SDL_BUTTON_LEFT) {
  }
  _view = 0;
  _throwTime = 0;
  _dx = btn.x;
  _dy = btn.y;
  _throwStamp = btn.timestamp;
  return true;
}

bool ManipOperator::mouseRelease(TView *view, const SDL_MouseButtonEvent &btn)
{
  auto inv = btn.timestamp - _throwStamp;
  if (inv > 0) {
    _dx = btn.x - _dx;
    _dy = btn.y - _dy;
    const double elapsedMs = static_cast<double>(inv) / SDL_NS_PER_MS;
    float velocity = static_cast<float>(sqrt(_dx * _dx + _dy * _dy) / elapsedMs);
    if (velocity > 0.01) {
      _view = view;
      _throwTime = static_cast<float>(elapsedMs);
      _throwButton = btn.button == SDL_BUTTON_LEFT ? 1 : (btn.button == SDL_BUTTON_RIGHT ? 2 : 0);
      auto &vp = view->viewport();
      _dx /= vp.z();
      _dy /= vp.w();
      _dx *= 0.2f;
      _dy *= 0.2f;
    }
  }

  return true;
}

bool ManipOperator::mouseMove(TView *view, const SDL_MouseMotionEvent &motion)
{
  auto &vp = view->viewport();
  float dx = motion.xrel, dy = motion.yrel;
  dx /= vp.z();
  dy /= vp.w();
  if (motion.state & SDL_BUTTON_LMASK) {
    performLeft(view, dx, dy);
  } else if (motion.state & SDL_BUTTON_RMASK) {
    performRight(view, dx, dy);
  } else if (motion.state & SDL_BUTTON_MMASK) {
  }

  if (motion.state && (motion.timestamp - _throwStamp) > 50 * SDL_NS_PER_MS) {
    _dx = motion.x;
    _dy = motion.y;
    _throwStamp = motion.timestamp;
  }
  return true;
}

bool ManipOperator::mouseWheel(TView *view, const SDL_MouseWheelEvent &wheel)
{
  float scale = 1.f + -wheel.y * 0.2f;
  scale = tg::clamp(scale, 0.1f, 1e6f);
  _distance *= scale;
  auto *ftView = static_cast<FTView *>(view);
  if (ftView->orthographic())
    ftView->setOrthographic(true, _distance);
  return true;
}

bool ManipOperator::keyPress(TView *view, const SDL_KeyboardEvent &key)
{
  if (key.scancode == SDL_SCANCODE_ESCAPE) {
    //_close = true;
  } else if (key.scancode == SDL_SCANCODE_LCTRL) {
    //_view->filaView()->set_manip_factor(10.0);
  } else if (key.scancode == SDL_SCANCODE_LSHIFT) {
    // view()->set_manip_factor(5.0);
  }
  return true;
}

bool ManipOperator::keyRelease(TView *view, const SDL_KeyboardEvent &key)
{
  if (key.scancode == SDL_SCANCODE_SPACE) {
    _throwTime = 0;
    _distance = 100;
    _rotation = tg::quatd();
  }
  return true;
}

void ManipOperator::performLeft(TView *view, float dx, float dy)
{
  _aligning = false;
  if (view && (dx != 0 || dy != 0) && static_cast<FTView *>(view)->orthographic())
    static_cast<FTView *>(view)->setOrthographic(false, _distance);
  if (_upAxis && _rtAxis) {
    tg::quatd qx = tg::quaternion<double>(-dx, *_upAxis);
    auto right = qx * _rotation * *_rtAxis;
    tg::quatd qy = tg::quaternion<double>(-dy, right);
    _rotation = qy * qx * _rotation;
  }
}

void ManipOperator::performRight(TView *view, float dx, float dy)
{
  if (!view)
    return;
  tg::vec3d eye, target, up;
  getLookAt(eye, target, up);

  auto dir = normalize(target - eye);
  auto rt = tg::cross(dir, up);

  if (static_cast<FTView *>(view)->orthographic()) {
    const auto projection = view->projectionMatrix();
    const auto vertical = projection * tg::vec4d(0, 1, 0, 0);
    const auto horizontal = projection * tg::vec4d(1, 0, 0, 0);
    _target += rt * (-dx * 2.0 / horizontal.x()) + up * (dy * 2.0 / vertical.y());
    return;
  }

  double fovy, aspect, near, far;
  if (tg::perspective(view->projectionMatrix(), fovy, aspect, near, far)) {
    double fv = tan(M_PI * fovy / 2.0 / 180) * _distance * 2;
    tg::vec3d oft = rt * -dx * fv * aspect + up * dy * fv;
    _target += oft;
  }
}

} // namespace fv
