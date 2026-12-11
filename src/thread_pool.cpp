#include "thread_pool.hpp"
#include <algorithm>

#include <utility>
#include <stdexcept>
#include <iostream>

ThreadPool::ThreadPool(
    std::size_t thread_count,
    std::size_t max_queue_size, bool metrics)
    : metrics_(metrics), max_queue_size_(max_queue_size)
{
    if (thread_count == 0 || max_queue_size == 0)
    {
        throw std::invalid_argument(
            "Invalid thread pool configuration");
    }

    workers_.reserve(thread_count);

    try
    {
        for (std::size_t i = 0; i < thread_count; ++i)
        {
            workers_.emplace_back(
                &ThreadPool::worker_loop,
                this);
        }
    }
    catch (...)
    {
        shutdown();
        throw;
    }
}

ThreadPool::~ThreadPool()
{
    shutdown();
}

bool ThreadPool::submit(Task task)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);

        if (stopping_ ||
            !task ||
            tasks_.size() >= max_queue_size_)
        {
            return false;
        }

        tasks_.push(std::move(task));
        if (metrics_) peak_ = std::max(peak_, tasks_.size());
    }

    condition_.notify_one();

    return true;
}

void ThreadPool::worker_loop()
{
    while (true)
    {
        Task task;

        {
            std::unique_lock<std::mutex> lock(mutex_);

            condition_.wait(lock, [this]()
                            { return stopping_ || !tasks_.empty(); });

            if (stopping_ && tasks_.empty())
            {
                return;
            }

            task = std::move(tasks_.front());

            tasks_.pop();
        }

        // Mutex đã được giải phóng.
        // Các worker khác có thể lấy task tiếp theo.
        try
        {
            task();
        }
        catch (const std::exception &e)
        {
            std::cerr << "Worker error: "
                      << e.what() << '\n';
        }
        catch (...)
        {
            std::cerr << "Unknown worker error\n";
        }
    }
}

void ThreadPool::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);

        stopping_ = true;
    }

    condition_.notify_all();

    for (auto &worker : workers_)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }

    workers_.clear();
}
std::size_t ThreadPool::peak_depth()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return peak_;
}
