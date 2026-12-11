#include "thread_pool.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <thread>

int main()
{
    using namespace std::chrono;

    std::atomic<int> completed{0};

    ThreadPool pool(4, 128);

    auto start = steady_clock::now();

    for (int i = 0; i < 8; ++i)
    {
        if (!pool.submit([&completed]()
                         {
            std::this_thread::sleep_for(
                milliseconds(500)
            );

            ++completed; }))
        {
            return 1;
        }
    }

    pool.shutdown();

    auto elapsed = duration_cast<milliseconds>(
        steady_clock::now() - start);

    std::cout << "Completed: " << completed << '\n';
    std::cout << "Elapsed: "
              << elapsed.count() << " ms\n";

    if (completed != 8 || pool.submit([] {}))
        return 1;

    // Kiểm tra queue đầy một cách có kiểm soát.
    std::promise<void> started;
    std::promise<void> release;
    auto gate = release.get_future();

    ThreadPool bounded_pool(1, 1, true);

    if (!bounded_pool.submit([&]()
                             {
        started.set_value();
        gate.wait(); }))
        return 1;

    started.get_future().wait();

    bool accepted = bounded_pool.submit([] {});
    bool rejected = !bounded_pool.submit([] {});

    release.set_value();
    bounded_pool.shutdown();

    if (!accepted || !rejected || bounded_pool.peak_depth()!=1)
        return 1;

    std::cout << "PASS: Thread pool tests\n";

    return 0;
}