#include "server_config.hpp"
#include "net_utils.hpp"
#include <charconv>
#include <iostream>
#include <string_view>

namespace {
bool number(std::string_view text, std::uint64_t min, std::uint64_t max, std::uint64_t& value)
{
    auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           value >= min && value <= max;
}
void usage(const char* exe)
{
    std::cerr << "Usage: " << exe << " [port] [--port 0..65535] [--workers 1..256]"
        " [--max-inflight 1..65536] [--queue-capacity 1..65536]"
        " [--max-connections 1..10000] [--log-level info|quiet]"
        " [--benchmark-cpu-rounds 1..10000000] [--metrics PATH]\n"
        "Named port 0 selects an OS-assigned port. CPU workload binds loopback only.\n";
}
}
ConfigResult parse_server_config(int argc, char** argv, ServerConfig& c)
{
    bool port_seen = false;
    for (int i = 1; i < argc; ++i)
    {
        std::string_view flag(argv[i]);
        if (flag == "--help") { usage(argv[0]); return ConfigResult::Help; }
        if (i == 1 && !flag.empty() && flag[0] != '-')
        {
            if (!net::parse_port(argv[i], c.port)) break;
            port_seen = true;
            if (i + 1 == argc) return ConfigResult::Ok;
            continue;
        }
        if (i + 1 >= argc) break;
        std::string_view val(argv[++i]);
        std::uint64_t n = 0;
        if (flag == "--port" && !port_seen && number(val, 0, 65535, n))
            { c.port = static_cast<std::uint16_t>(n); port_seen = true; }
        else if (flag == "--workers" && number(val, 1, 256, n)) c.workers = n;
        else if (flag == "--max-inflight" && number(val, 1, 65536, n)) c.max_inflight = n;
        else if (flag == "--queue-capacity" && number(val, 1, 65536, n)) c.queue_capacity = n;
        else if (flag == "--max-connections" && number(val, 1, 10000, n)) c.max_connections = n;
        else if (flag == "--benchmark-cpu-rounds" && number(val, 1, 10000000, n)) c.cpu_rounds = n;
        else if (flag == "--metrics" && !val.empty()) c.metrics_path = val;
        else if (flag == "--log-level" && (val == "info" || val == "quiet")) c.verbose = val == "info";
        else break;
        if (i + 1 == argc) return ConfigResult::Ok;
    }
    if (argc == 1) return ConfigResult::Ok;
    usage(argv[0]);
    return ConfigResult::Invalid;
}
