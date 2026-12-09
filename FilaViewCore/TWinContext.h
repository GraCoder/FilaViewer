#pragma once

#include <functional>
#include <mutex>
#include <queue>
#include "FilaViewCoreExport.h"

namespace fv {

class FILAVIEWCORE_EXPORT TWinContext {
public:
  // Return 0 when complete, 1 to continue next frame.
  using Task = std::function<int()>;

  void post(Task task);
  void shutdown();
  void execute();

private:
  std::mutex _mutex;
  std::queue<Task> _tasks;
  bool _stopping = false;
};

} // namespace fv

