#include "ThreadPoolWrapper.h"

#include <BS_thread_pool.hpp>
#include <mutex>

struct ThreadPoolWrapper::Impl
{
  explicit Impl(int32_t numThreads_)
    : numThreads(numThreads_)
  {
  }

  std::unique_ptr<BS::light_thread_pool> pool;
  const int32_t numThreads;
  std::mutex initMutex;
};

ThreadPoolWrapper::ThreadPoolWrapper(int32_t numThreads_)
  : impl(std::make_unique<Impl>(numThreads_))
{
}

ThreadPoolWrapper::~ThreadPoolWrapper() = default;

std::future<void> ThreadPoolWrapper::Push(const std::function<void()>& task)
{
  {
    std::lock_guard l(impl->initMutex);
    if (!impl->pool) {
      impl->pool = std::make_unique<BS::light_thread_pool>(impl->numThreads);
    }
  }
  return impl->pool->submit_task(task);
}
