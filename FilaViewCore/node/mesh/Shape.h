#pragma once

#include <math/vec3.h>
#include <filament/Box.h>
#include <vector>
#include <tuple>

namespace fv {

class Shape {
public:
  Shape() = default;
  virtual ~Shape() = default;

  Shape(Shape const &) = delete;

  virtual filament::Box box() const = 0;

  using Mesh = std::tuple<std::vector<filament::math::float3>, std::vector<filament::math::float3>, std::vector<filament::math::ushort3>>;
  virtual Mesh mesh() = 0;
};

} // namespace fv
