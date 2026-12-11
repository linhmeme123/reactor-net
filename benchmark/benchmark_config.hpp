#pragma once
#include <cstdint>
#include <cstddef>
#include <string>

namespace bench {
struct Config {
    std::string host = "127.0.0.1", type = "echo", output = "-";
    unsigned port = 8080, connections = 1, duration = 0, warmup = 0, timeout_ms = 2000;
    std::uint64_t requests = 0, seed = 1;
    std::size_t payload = 64;
    unsigned cpu_rounds = 100000;
};
Config parse(int argc, char** argv);
void usage();
}
