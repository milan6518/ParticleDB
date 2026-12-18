#pragma once
#include "particledb/options.hpp"
#include <condition_variable>
#include <future>
#include <queue>
#include <thread>
namespace pdb {
class Pool {
  std::mutex mutex;
  std::condition_variable ready;
  std::queue<std::function<void()>> jobs;
  bool stopping = false;
  std::vector<std::thread> threads;
  void worker();

public:
  explicit Pool(unsigned);
  ~Pool();
  void stop();
  template <class F> auto submit(F fn) {
    using Task = std::packaged_task<std::invoke_result_t<F>()>;
    auto task = std::make_shared<Task>(std::move(fn));
    auto future = task->get_future();
    {
      std::lock_guard lock(mutex);
      if (stopping)
        fail("Thread pool stopped");
      jobs.emplace([task] { (*task)(); });
    }
    ready.notify_one();
    return future;
  }
};
} // namespace pdb
