#include "server_metrics.hpp"
#include <fstream>

bool ServerMetrics::write(const std::string& path) const
{
    if (path.empty()) return true;
    std::ofstream out(path);
    out << "{\n";
#define FIELD(name) out << "  \"" #name "\": " << name << ",\n"
    FIELD(accepted); FIELD(closed); FIELD(active); FIELD(peak_connections);
    FIELD(rejected_connections); FIELD(bytes_received); FIELD(bytes_sent);
    FIELD(submitted); FIELD(completed); FIELD(rejected);
    FIELD(inflight); FIELD(peak_inflight); FIELD(peak_task_queue); FIELD(peak_completion_queue);
    FIELD(stale); FIELD(discarded_on_shutdown); FIELD(pending_responses_on_shutdown);
    FIELD(task_queue_depth); FIELD(completion_queue_depth); FIELD(protocol_errors);
#undef FIELD
    out << "  \"socket_errors\": " << socket_errors << "\n}\n";
    out.close();
    return static_cast<bool>(out);
}
