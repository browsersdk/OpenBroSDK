#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace libsys::detail {

// Process-bounded ownership for speculative network observations.  A
// promise-backed future does not join on destruction, so a successful global
// probe can return immediately while the already-started domestic observation
// finishes inside this executor.  The worker count and queue are bounded, and
// the static destructor joins active work before libsys is unloaded.
class EgressProbeExecutor final {
public:
  EgressProbeExecutor() {
    constexpr std::size_t kWorkerCount = 4;
    workers_.reserve(kWorkerCount);
    try {
      for (std::size_t i = 0; i < kWorkerCount; ++i)
        workers_.emplace_back([this]() { WorkerLoop(); });
    } catch (...) {
      // A partially constructed vector still owns joinable threads. Joining
      // them before rethrowing prevents vector destruction from terminating
      // the process after a transient thread-creation failure.
      {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
      }
      cv_.notify_all();
      for (auto &worker : workers_) {
        if (worker.joinable())
          worker.join();
      }
      throw;
    }
  }

  EgressProbeExecutor(const EgressProbeExecutor &) = delete;
  EgressProbeExecutor &operator=(const EgressProbeExecutor &) = delete;

  ~EgressProbeExecutor() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
      // Queued calls have no live API owner during static destruction. Drop
      // them so unload waits only for the bounded platform calls already in
      // progress.
      work_.clear();
    }
    cv_.notify_all();
    for (auto &worker : workers_) {
      if (worker.joinable())
        worker.join();
    }
  }

  template <typename Fn>
  auto Submit(Fn &&fn) -> std::future<std::invoke_result_t<std::decay_t<Fn>>> {
    using Result = std::invoke_result_t<std::decay_t<Fn>>;
    auto task =
        std::make_shared<std::packaged_task<Result()>>(std::forward<Fn>(fn));
    auto future = task->get_future();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      constexpr std::size_t kMaxQueuedWork = 64;
      if (stopping_)
        throw std::runtime_error("egress_probe_executor_stopping");
      if (work_.size() >= kMaxQueuedWork)
        throw std::runtime_error("egress_probe_executor_queue_full");
      work_.emplace_back([task]() { (*task)(); });
    }
    cv_.notify_one();
    return future;
  }

  void WaitForIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_cv_.wait(lock, [this]() { return work_.empty() && active_ == 0; });
  }

  bool WaitForIdleFor(std::chrono::milliseconds timeout) {
    if (timeout.count() < 0)
      timeout = std::chrono::milliseconds(0);
    std::unique_lock<std::mutex> lock(mutex_);
    return idle_cv_.wait_for(
        lock, timeout, [this]() { return work_.empty() && active_ == 0; });
  }

private:
  void WorkerLoop() {
    for (;;) {
      std::function<void()> task;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this]() { return stopping_ || !work_.empty(); });
        if (stopping_ && work_.empty())
          return;
        task = std::move(work_.front());
        work_.pop_front();
        ++active_;
      }
      task();
      {
        std::lock_guard<std::mutex> lock(mutex_);
        --active_;
      }
      idle_cv_.notify_all();
    }
  }

  std::mutex mutex_;
  std::condition_variable cv_;
  std::condition_variable idle_cv_;
  std::deque<std::function<void()>> work_;
  std::vector<std::thread> workers_;
  std::size_t active_ = 0;
  bool stopping_ = false;
};

inline EgressProbeExecutor &GetEgressProbeExecutor() {
  static EgressProbeExecutor executor;
  return executor;
}

void WaitForEgressProbeIdle();

} // namespace libsys::detail
