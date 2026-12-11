#pragma once
#include <cstdint>
#include <string>

struct ServerMetrics {
    std::uint64_t accepted = 0, closed = 0, active = 0, peak_connections = 0;
    std::uint64_t rejected_connections = 0, bytes_received = 0, bytes_sent = 0;
    std::uint64_t submitted = 0, completed = 0, rejected = 0;
    std::uint64_t inflight = 0, peak_inflight = 0, peak_task_queue = 0, peak_completion_queue = 0;
    std::uint64_t stale = 0, discarded_on_shutdown = 0, pending_responses_on_shutdown = 0;
    std::uint64_t task_queue_depth = 0, completion_queue_depth = 0, protocol_errors = 0, socket_errors = 0;
    bool write(const std::string& path) const;
};
