#pragma once
#include <array>
#include <cstdint>
#include <ostream>

namespace bench {
struct Latency {
    static constexpr unsigned subdivisions = 32;
    std::array<std::uint64_t, 64 * subdivisions> buckets{};
    std::uint64_t count = 0, min_ns = 0, max_ns = 0;
    long double sum_ns = 0;
    void add(std::uint64_t ns);
    double percentile(double fraction) const;
    void json(std::ostream& out) const;
};
struct Metrics {
    std::uint64_t attempted = 0, successful = 0, failed = 0, timed_out = 0, invalid_responses = 0;
    std::uint64_t connection_failures = 0, connected = 0, sent_bytes = 0, received_bytes = 0;
    double seconds = 0, start_monotonic_s = 0, end_monotonic_s = 0;
    Latency latency;
    // PING, ECHO, UPPERCASE, CPU, in that order.
    std::array<Latency, 4> by_type;
    std::array<std::uint64_t, 4> attempts_by_type{}, failures_by_type{}, timeouts_by_type{};
    void json(std::ostream& out) const;
};
}
