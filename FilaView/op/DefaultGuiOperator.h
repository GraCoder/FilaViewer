#pragma once

#include "TOperator.h"
#include <mutex>
#include <string>

namespace fv {

class TWin;

class DefaultGuiOperator : public TOperator {
public:
  explicit DefaultGuiOperator(TWin &win) : _win(win) {}
  void newFrame(TView *view, const Frame &frame) override;

private:
  struct FileDialog {
    std::mutex mutex;
    bool open = false;
    std::string file;
    std::string error;
  };

  TWin &_win;
  std::shared_ptr<FileDialog> _fileDialog = std::make_shared<FileDialog>();
};

} // namespace fv
