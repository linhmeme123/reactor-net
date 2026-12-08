#pragma once

#include <cstddef>
#include <functional>
#include <vector>
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>

class ThreadPool
{
public:
    using Task = std::function<void()>;

    explicit ThreadPool(
        std::size_t thread_count,
        std::size_t max_queue_size = 128);

    ~ThreadPool();

    ThreadPool(const ThreadPool &) = delete;
    ThreadPool &operator=(const ThreadPool &) = delete;

    bool submit(Task task);//đưa task vào queue 

    void shutdown();

private:
    std::vector<std::thread> workers_;
    std::queue<Task> tasks_;

    std::mutex mutex_;
    std::condition_variable condition_;

    bool stopping_ = false;

    const std::size_t max_queue_size_;

    void worker_loop();//lấy task ra và thực thi 
};