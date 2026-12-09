#include "nlohmann/json.hpp"

#include "TWin.h"
#include "TWinContext.h"
#include "TDef.h"
#include "TView.h"
#include "op/Handler.h"
#include "op/DefaultGuiOperator.h"

#include "intern/FTScene.h"
#include "intern/FTView.h"
#include "intern/FTWin.h"

namespace fv {

FT_DOWNCAST(TWin)

TWin::TWin() { _winc = std::make_shared<TWinContext>(); }

TWin::~TWin() {}

TView *TWin::view(int id) { return downcast(this)->view(id); }

uint64_t TWin::exec(bool thread) { return downcast(this)->exec(thread); }

void TWin::setupDefaultGui()
{
  auto &operators = downcast(this)->_operators;
  for (const auto &op : operators)
    if (dynamic_cast<DefaultGuiOperator *>(op.get()))
      return;
  operators.emplace_back(std::make_shared<DefaultGuiOperator>(*this));
}

int TWin::handleCommand(const char *ops, int len)
{
  std::string_view op(ops, len);
  auto js = nlohmann::json::parse(op);
  auto iter = js.find("Name");
  if (iter == js.end())
    return -1;

  auto cmdId = std::hash<std::string>{}(iter.value());
  auto citer = _handlers.find(cmdId);
  if (citer == _handlers.end())
    return -1;

  return citer->second->handle(*downcast(this), op);
}

void TWin::resize(int w, int h)
{
  _width = w;
  _height = h;

  downcast(this)->configCamera();
}

void TWin::realizeContext()
{
  downcast(this)->realizeContext();

  downcast(this)->configCamera();
}

} // namespace fv
