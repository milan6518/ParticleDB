#include "pool.hpp"
namespace pdb {
Pool::Pool(unsigned n) {
  if (!n || n > 256)
    invalid("Invalid pool size");
  try {
    for (unsigned i = 0; i < n; i++)
      threads.emplace_back([this] { worker(); });
  } catch (...) {
    stop();
    throw;
  }
}
Pool::~Pool() { stop(); }
void Pool::stop() {
  {
    std::lock_guard lock(mutex);
    stopping = true;
  }
  ready.notify_all();
  for (auto &t : threads)
    if (t.joinable())
      t.join();
}
void Pool::worker() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock lock(mutex);
      ready.wait(lock, [&] { return stopping || !jobs.empty(); });
      if (jobs.empty())
        return;
      job = std::move(jobs.front());
      jobs.pop();
    }
    job();
  }
}
} // namespace pdb
