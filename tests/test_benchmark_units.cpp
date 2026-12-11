#include "benchmark_metrics.hpp"
#include "benchmark_config.hpp"
#include "message_handler.hpp"
#include "server_config.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <vector>

int main()
{
    bench::Latency histogram;
    for (std::uint64_t i=1;i<=100;++i) histogram.add(i*1000000);
    assert(histogram.count==100 && histogram.min_ns==1000000 && histogram.max_ns==100000000);
    assert(histogram.percentile(.5)>=50 && histogram.percentile(.5)<=51.6);
    assert(histogram.percentile(.95)>=95 && histogram.percentile(.95)<=98);
    assert(histogram.percentile(.99)>=99 && histogram.percentile(.99)<=100);
    histogram.add(UINT64_MAX);
    assert(histogram.count==101);
    bench::Metrics empty;
    std::ostringstream stream;
    empty.json(stream);
    assert(stream.str().find("\"error_rate\":null")!=std::string::npos);
    assert(stream.str().find("\"p99_ms\":null")!=std::string::npos);

    using namespace rnp;
    const std::vector<std::uint8_t> payload{'a','B','c',0,255};
    const auto encoded=encode(MessageType::BENCH_CPU,payload,true);
    Message request{};
    std::size_t consumed=0;
    assert(try_decode(encoded,request,consumed)==DecodeResult::Invalid);
    assert(try_decode(encoded,request,consumed,true)==DecodeResult::Complete);
    bool rejected=false;
    try { handle_request(request); } catch(const std::invalid_argument&) { rejected=true; }
    assert(rejected);
    auto response=handle_request(request,1000);
    Message decoded{};
    assert(try_decode(response,decoded,consumed,true)==DecodeResult::Complete);
    assert(decoded.header.type==MessageType::BENCH_CPU);
    assert((decoded.payload==std::vector<std::uint8_t>{0xe8,0x1b,0x84,0x6d,0x9c,0xd0,0xa0,0xb4}));

    ServerConfig sc;
    char executable[]="test", port[]="--port", zero[]="0", workers[]="--workers", four[]="4";
    char* valid[]={executable,port,zero,workers,four};
    assert(parse_server_config(5,valid,sc)==ConfigResult::Ok && sc.port==0 && sc.workers==4);
    char* invalid[]={executable,workers,zero};
    assert(parse_server_config(3,invalid,sc)==ConfigResult::Invalid);
    std::cout<<"PASS: histogram, null statistics, opt-in CPU codec/handler and server config\n";
}
