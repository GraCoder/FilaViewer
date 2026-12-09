#include "TScene.h"
#include "intern/FTScene.h"
#include "node/ShapeNode.h"

namespace fv {

std::shared_ptr<TScene> TScene::create()
{
  return std::make_shared<FTScene>();
}

TScene::TScene() = default;
TScene::~TScene() = default;

void TScene::addNode(const std::shared_ptr<Node> &node)
{
  static_cast<FTScene *>(this)->addNode(node);
}

int TScene::addShape(std::unique_ptr<Shape> shape)
{
  auto node = std::make_shared<ShapeNode>(std::move(shape));
  _context->post([this, node] {
    addNode(node);
    return 0;
  });
  return node->id();
}

} // namespace fv
