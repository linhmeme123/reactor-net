#include "completion_queue.hpp"

#include <poll.h>
#include <thread>
#include <iostream>
#include <set>
#include <vector>
#include <chrono>

int main()
{
    CompletionQueue queue;

    std::thread worker([&queue]()
                       { queue.push({100,
                                     {'H', 'E', 'L', 'L', 'O'}}); });

    pollfd event{};
    event.fd = queue.fd();
    event.events = POLLIN;

    int ready = poll(&event, 1, 2000);

    worker.join();

    if (ready != 1 || !(event.revents & POLLIN))
        return 1;

    if (!queue.consume_signal())
        return 1;

    auto results = queue.take_all();

    if (results.size() != 1)
        return 1;

    const auto &result = results.front();

    if (result.connection_id != 100)
        return 1;

    if (result.response !=
        std::vector<std::uint8_t>{'H', 'E', 'L', 'L', 'O'})
        return 1;

    // Multiple producers race with consuming eventfd and swapping the queue.
    // Spurious wakeups are allowed; lost or duplicate completions are not.
    CompletionQueue stress(true);
    constexpr std::uint64_t producers = 4, per_producer = 250;
    std::vector<std::thread> threads;
    for (std::uint64_t i=0; i<producers; ++i)
        threads.emplace_back([i,&stress]() {
            for (std::uint64_t j=0; j<per_producer; ++j)
                stress.push({i*per_producer+j, {}});
        });
    std::set<std::uint64_t> seen;
    bool valid = true;
    const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (seen.size()<producers*per_producer && std::chrono::steady_clock::now()<until)
    {
        pollfd fd{stress.fd(), POLLIN, 0};
        const int n = poll(&fd, 1, 100);
        if (n<0) { valid=false; break; }
        if (n==0) continue;
        if (!(fd.revents & POLLIN) || !stress.consume_signal()) { valid=false; break; }
        auto batch=stress.take_all();
        while (!batch.empty())
        {
            if (batch.front().connection_id>=producers*per_producer ||
                !seen.insert(batch.front().connection_id).second) valid=false;
            batch.pop();
        }
    }
    for (auto& thread:threads) thread.join();
    if (!valid || seen.size()!=producers*per_producer || !stress.take_all().empty() ||
        stress.peak_depth()==0)
        return 1;

    std::cout << "PASS: Completion queue, concurrent producers and no lost completions\n";

    return 0;
}