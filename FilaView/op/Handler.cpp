#include <algorithm>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>

#include "intern/FTScene.h"
#include "intern/FTView.h"
#include "intern/FTWin.h"

#include "Handler.h"
#include "TWinContext.h"
#include "ManipOperator.h"
#include "node/Node.h"
#include "node/mesh/Cube.h"
#include "node/mesh/Sphere.h"


namespace fv {

int RemoveModelHandler::handle(FTWin &win, const std::string_view &command)
{
  const int id = nlohmann::json::parse(command).at("Id").get<int>();
  auto scene = win.view()->scene();
  win.winc().post([scene, id] {
    scene->removeModel(id);
    return 0;
  });
  return id;
}

int AddShapeHandler::handle(FTWin &win, const std::string_view &command)
{
  const auto json = nlohmann::json::parse(command);
  const auto name = json.at("Name").get<std::string>();
  const float radius = json.value("Rad", 5.0f);
  using filament::math::float3;
  if (name == "AddCube")
    return win.view()->scene()->addShape(std::make_unique<Cube>(float3(0), float3(radius)));
  if (name == "AddSphere")
    return win.view()->scene()->addShape(std::make_unique<Sphere>(float3(0), radius));
  return -1;
}

int ZoomToHandler::handle(FTWin &win, const std::string_view &command)
{
  const int id = nlohmann::json::parse(command).at("Id").get<int>();
  win.winc().post([&win, id] {
    tg::vec3d center;
    double distance;
    if (win.view()->framing(id, center, distance))
      win.manip()->setPivot(center, distance);
    return 0;
  });
  return id;
}

} // namespace fv
