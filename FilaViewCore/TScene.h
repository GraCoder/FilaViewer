#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <tvec.h>
#include "TWinContext.h"
#include "FilaViewCoreExport.h"

namespace fv {

class Node;
class Shape;
class TView;

class FILAVIEWCORE_EXPORT TScene {
protected:
  TScene();
public:
  static std::shared_ptr<TScene> create();
  virtual ~TScene();

  void setContext(const std::shared_ptr<TWinContext> &context) { _context = context; }

  void addNode(const std::shared_ptr<Node> &node);
  std::shared_ptr<Node> node(uint32_t id) const
  {
    auto iter = _nodes.find(id);
    return iter != _nodes.end() ? iter->second : nullptr;
  }

  int addShape(std::unique_ptr<Shape> shape);

protected:
  std::shared_ptr<TWinContext> _context;
  std::unordered_map<uint32_t, std::shared_ptr<Node>> _nodes;
};

} // namespace fv
