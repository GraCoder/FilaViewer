#include "TWinContext.h"

#include <utility>
#include <algorithm>

namespace fv {

void TWinContext::shutdown()
{
  {
    std::lock_guard<std::mutex> lock(_mutex);
    _stopping = true;
  }
  std::queue<Task> tasks;
  {
    std::lock_guard<std::mutex> lock(_mutex);
    tasks.swap(_tasks);
  }
}

void TWinContext::post(Task task)
{
  std::lock_guard<std::mutex> lock(_mutex);
  if (_stopping)
    return;
  _tasks.push(std::move(task));
}

void TWinContext::execute()
{
  size_t count;
  {
    std::lock_guard<std::mutex> lock(_mutex);
    count = std::min<size_t>(_tasks.size(), 4);
  }
  for (size_t i = 0; i < count; ++i) {
    Task task;
    {
      std::lock_guard<std::mutex> lock(_mutex);
      if (_tasks.empty())
        break;
      task = std::move(_tasks.front());
      _tasks.pop();
    }
    if (task() == 1) post(std::move(task));
  }
}

} // namespace fv
