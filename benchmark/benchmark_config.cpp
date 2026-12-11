#include "benchmark_config.hpp"
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace bench {
void usage()
{
    std::cout << "benchmark_client [--host HOST] [--port PORT] [--connections N]\n"
        "  (--requests TOTAL | --duration SECONDS) [--warmup SECONDS]\n"
        "  [--payload-size BYTES] [--type ping|echo|uppercase|cpu|mixed]\n"
        "  [--timeout MILLISECONDS] [--output FILE|-] [--seed N] [--cpu-rounds N]\n"
        "  --requests counts total attempted requests across connections; PING has no payload.\n";
}
namespace {
std::uint64_t number(std::string_view s, std::uint64_t min, std::uint64_t max)
{
    std::uint64_t value = 0;
    auto r = std::from_chars(s.data(), s.data()+s.size(), value);
    if (r.ec != std::errc{} || r.ptr != s.data()+s.size() || value < min || value > max)
        throw std::invalid_argument("Invalid numeric argument: "+std::string(s));
    return value;
}
}
Config parse(int argc, char** argv)
{
    Config c;
    for (int i=1; i<argc; ++i)
    {
        std::string_view key(argv[i]);
        if (++i >= argc) throw std::invalid_argument("Missing argument");
        std::string_view v(argv[i]);
        if (key=="--host" && !v.empty()) c.host=v;
        else if (key=="--port") c.port=number(v,1,65535);
        else if (key=="--connections") c.connections=number(v,1,10000);
        else if (key=="--requests") c.requests=number(v,1,1000000000);
        else if (key=="--duration") c.duration=number(v,1,3600);
        else if (key=="--warmup") c.warmup=number(v,0,600);
        else if (key=="--payload-size") c.payload=number(v,0,65536);
        else if (key=="--type" && (v=="ping"||v=="echo"||v=="uppercase"||v=="cpu"||v=="mixed")) c.type=v;
        else if (key=="--timeout") c.timeout_ms=number(v,1,60000);
        else if (key=="--output" && !v.empty()) c.output=v;
        else if (key=="--seed") c.seed=number(v,0,UINT64_MAX);
        else if (key=="--cpu-rounds") c.cpu_rounds=number(v,1,10000000);
        else throw std::invalid_argument("Invalid option: "+std::string(key));
    }
    if (!!c.requests == !!c.duration) throw std::invalid_argument("Choose exactly one of --requests or --duration");
    if (c.requests && c.requests < c.connections)
        throw std::invalid_argument("--requests must be >= --connections");
    return c;
}
}
