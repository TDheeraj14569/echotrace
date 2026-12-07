#ifndef ECHOTRACE_UTILITIES_THREAD_POOL_HPP
#define ECHOTRACE_UTILITIES_THREAD_POOL_HPP

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace echotrace
{

/// Fixed-size worker pool. Never allocates unbounded per-item futures when
/// driven via bounded chunked work distribution (parallel_for_indices).
class ThreadPool
{
public:
    explicit ThreadPool(std::size_t threads)
    {
        if (threads == 0)
        {
            throw std::invalid_argument("ThreadPool requires at least one thread");
        }
        workers_.reserve(threads);
        for (std::size_t i = 0; i < threads; ++i)
        {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    ~ThreadPool()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        cv_.notify_all();
        for (auto& w : workers_)
        {
            if (w.joinable())
            {
                w.join();
            }
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    template <typename F, typename... Args>
    auto submit(F&& f, Args&&... args) -> std::future<std::invoke_result_t<F, Args...>>
    {
        using R = std::invoke_result_t<F, Args...>;

        auto task = std::make_shared<std::packaged_task<R()>>(
            [f = std::forward<F>(f), args_tuple = std::make_tuple(std::forward<Args>(args)...)]() mutable -> R
            {
                return std::apply(std::move(f), std::move(args_tuple));
            });

        std::future<R> fut = task->get_future();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_)
            {
                throw std::runtime_error("cannot submit to a stopped ThreadPool");
            }
            tasks_.emplace([task]() { (*task)(); });
        }
        cv_.notify_one();
        return fut;
    }

    std::size_t worker_count() const noexcept
    {
        return workers_.size();
    }

private:
    void worker_loop()
    {
        while (true)
        {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                if (stop_ && tasks_.empty())
                {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop();
            }
            task();
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_ = false;
};

/// Resolve effective thread count (0 -> hardware_concurrency, clamped to >= 1 and <= cap).
inline std::size_t resolve_worker_count(std::size_t requested, std::size_t cap = 64)
{
    std::size_t workers = requested;
    if (workers == 0)
    {
        const auto hw = std::thread::hardware_concurrency();
        workers = (hw == 0) ? 1 : std::min<std::size_t>(hw, 16);
    }
    if (workers > cap)
    {
        workers = cap;
    }
    return workers;
}

/// Bounded parallel work distribution over [0, total) in chunks.
/// Submits at most [worker_count] futures regardless of [total], preventing
/// O(N^2) task/future allocation on massive workloads.
template <typename Fn>
void parallel_for_indices(std::size_t total,
                          std::size_t requested_threads,
                          Fn&& fn,
                          std::size_t chunk_size = 64)
{
    if (total == 0)
    {
        return;
    }
    const std::size_t workers = resolve_worker_count(requested_threads);
    if (workers <= 1 || total <= 1)
    {
        for (std::size_t idx = 0; idx < total; ++idx)
        {
            fn(idx);
        }
        return;
    }

    const std::size_t effective_workers = std::min(workers, total);
    const std::size_t step = std::max<std::size_t>(1, chunk_size);
    ThreadPool pool(effective_workers);
    std::vector<std::future<void>> futures;
    futures.reserve(effective_workers);
    std::atomic<std::size_t> cursor{0};

    for (std::size_t w = 0; w < effective_workers; ++w)
    {
        futures.push_back(pool.submit(
            [&cursor, &fn, total, step]()
            {
                while (true)
                {
                    const std::size_t start = cursor.fetch_add(step, std::memory_order_relaxed);
                    if (start >= total)
                    {
                        break;
                    }
                    const std::size_t end = (total - start < step) ? total : (start + step);
                    for (std::size_t i = start; i < end; ++i)
                    {
                        fn(i);
                    }
                }
            }));
    }

    for (auto& f : futures)
    {
        f.get();
    }
}

} // namespace echotrace

#endif // ECHOTRACE_UTILITIES_THREAD_POOL_HPP
