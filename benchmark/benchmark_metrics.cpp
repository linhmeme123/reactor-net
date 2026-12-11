#include "benchmark_metrics.hpp"
#include <algorithm>
#include <cmath>

namespace bench {
void Latency::add(std::uint64_t ns)
{
    ns = std::max<std::uint64_t>(ns, 1);
    unsigned exponent = 0;
    for (auto bits=ns; bits >>= 1;) ++exponent;
    const auto rem = ns - (std::uint64_t{1} << exponent);
    // 32 subdivisions per power-of-two interval; no floating point index rounding.
    unsigned offset = static_cast<unsigned>(exponent >= 5 ? rem >> (exponent-5) : rem << (5-exponent));
    ++buckets[exponent*subdivisions+offset];
    if (!count || ns < min_ns) min_ns = ns;
    max_ns = std::max(max_ns, ns);
    ++count;
    sum_ns += ns;
}
double Latency::percentile(double fraction) const
{
    if (!count) return 0;
    auto rank = static_cast<std::uint64_t>(std::ceil(count * fraction));
    std::uint64_t seen = 0;
    for (unsigned i=0; i<buckets.size(); ++i)
    {
        seen += buckets[i];
        if (seen >= std::max<std::uint64_t>(rank, 1))
        {
            auto upper = std::ldexp(1.0 + (i%subdivisions + 1.0)/subdivisions, i/subdivisions);
            return std::min(upper, static_cast<double>(max_ns))/1e6;
        }
    }
    return max_ns/1e6;
}
void Latency::json(std::ostream& out) const
{
    out << "{\"count\":" << count;
    if (!count) {
        out << ",\"min_ms\":null,\"mean_ms\":null,\"p50_ms\":null,\"p90_ms\":null,"
               "\"p95_ms\":null,\"p99_ms\":null,\"max_ms\":null}";
        return;
    }
    out << ",\"min_ms\":" << min_ns/1e6 << ",\"mean_ms\":" << double(sum_ns/count/1e6)
        << ",\"p50_ms\":" << percentile(.5) << ",\"p90_ms\":" << percentile(.9)
        << ",\"p95_ms\":" << percentile(.95) << ",\"p99_ms\":" << percentile(.99)
        << ",\"max_ms\":" << max_ns/1e6 << "}";
}
void Metrics::json(std::ostream& out) const
{
    out << "{\"attempted\":" << attempted << ",\"successful\":" << successful
        << ",\"failed\":" << failed << ",\"timed_out\":" << timed_out
        << ",\"invalid_responses\":" << invalid_responses
        << ",\"connection_failures\":" << connection_failures << ",\"connected\":" << connected
        << ",\"sent_bytes\":" << sent_bytes << ",\"received_bytes\":" << received_bytes
        << ",\"duration_s\":" << seconds
        << ",\"start_monotonic_s\":" << start_monotonic_s
        << ",\"end_monotonic_s\":" << end_monotonic_s
        << ",\"throughput_rps\":" << (seconds > 0 ? successful/seconds : 0)
        << ",\"network_mib_s\":" << (seconds > 0 ? (sent_bytes+received_bytes)/seconds/1048576.0 : 0)
        << ",\"error_rate\":";
    if (attempted) out << double(failed+timed_out)/attempted;
    else out << "null";
    out << ",\"latency\":";
    latency.json(out);
    const char* names[] = {"ping","echo","uppercase","cpu"};
    out << ",\"by_type\":{";
    for (unsigned i=0; i<4; ++i)
    {
        if (i) out << ',';
        out << '"' << names[i] << "\":{\"attempted\":" << attempts_by_type[i]
            << ",\"failed\":" << failures_by_type[i] << ",\"timed_out\":" << timeouts_by_type[i]
            << ",\"latency\":";
        by_type[i].json(out);
        out << '}';
    }
    out << "}}";
}
}
