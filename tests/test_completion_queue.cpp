#include "completion_queue.hpp"

#include <poll.h>
#include <thread>
#include <iostream>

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

    std::cout << "PASS: Completion queue\n";

    return 0;
}