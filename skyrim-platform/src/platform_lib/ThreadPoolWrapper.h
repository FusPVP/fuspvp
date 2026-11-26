#pragma once
#include <cstdint>
#include <functional>
#include <future>
#include <memory>

// FusPvP: the BS::thread_pool type is hidden behind a pimpl on purpose.
// BS_thread_pool.hpp changes the layout of its task type depending on
// whether std::move_only_function is available (C++23). platform_lib is
// built as C++20 while skyrim_platform is built as C++latest, so including
// BS_thread_pool.hpp here made the two targets disagree on the pool layout
// (ODR violation) and crashed in BS::thread_pool::worker with newer MSVC STLs.
// All BS::thread_pool usage now lives in ThreadPoolWrapper.cpp only.
class ThreadPoolWrapper
{
public:
  explicit ThreadPoolWrapper(int32_t numThreads_ = 1);
  ~ThreadPoolWrapper();

  ThreadPoolWrapper(const ThreadPoolWrapper&) = delete;
  ThreadPoolWrapper& operator=(const ThreadPoolWrapper&) = delete;

  std::future<void> Push(const std::function<void()>& task);

  void PushAndWait(const std::function<void()>& task) { Push(task).wait(); }

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
