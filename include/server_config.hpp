#pragma once
#include <cstdint>
#include <cstddef>
#include <string>

struct ServerConfig
{
    std::uint16_t port = 8080;
    std::size_t workers = 4;
    std::size_t max_inflight = 128;
    std::size_t queue_capacity = 128;
    std::size_t max_connections = 10000;
    std::uint32_t cpu_rounds = 0; // disabled by default; enabled only on loopback
    bool verbose = true;
    std::string metrics_path;
};

enum class ConfigResult { Ok, Help, Invalid };
ConfigResult parse_server_config(int argc, char** argv, ServerConfig& config);
