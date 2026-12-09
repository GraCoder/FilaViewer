#pragma once

#include <unordered_map>
#include <string_view>
#include <memory>

#include "FilaViewExport.h"
#include "IWin.h"
#include "TView.h"

namespace fv {

class Handler;
class TWinContext;

class FILAVIEW_EXPORT TWin : public IWin
{
protected:
  TWin();

public:
  virtual ~TWin();

  TWin(const TWin &) = delete;
  TWin &operator=(const TWin &) = delete;

  TWinContext &winc() { return *_winc; }

  void resize(int w, int h);

  void realizeContext();
  void setupDefaultGui();

public:
  TView *view(int id = 0) override;

  uint64_t exec(bool thread = false) override;

  int handleCommand(const char *ops, int len) override;

protected:
  uint32_t _width = 800, _height = 600;

protected:
  std::shared_ptr<TWinContext> _winc;
  std::unordered_map<uint64_t, std::unique_ptr<Handler>> _handlers;
};

} // namespace fv
