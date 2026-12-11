// Benchmark baseline: sequential blocking RNP, one persistent peer at a time.
#include "server_config.hpp"
#include "server_metrics.hpp"
#include "message_handler.hpp"
#include "net_utils.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t stop = 0;
void signal_stop(int) { stop = 1; }
struct Socket {
    int fd;
    ~Socket() { if (fd >= 0) close(fd); }
};

// Stop-aware blocking transfer. A short read is not a complete RNP frame.
bool transfer(int fd, std::uint8_t* data, std::size_t n, bool writing,
              std::uint64_t& bytes, ServerMetrics& metrics, bool inside_frame = false)
{
    std::size_t offset = 0;
    while (offset < n && !stop)
    {
        ssize_t count = writing ? send(fd, data+offset, n-offset, 0)
                                : recv(fd, data+offset, n-offset, 0);
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (count <= 0)
        {
            if (count < 0 && !stop) ++metrics.socket_errors;
            else if (!writing && (offset || inside_frame) && !stop) ++metrics.protocol_errors;
            return false;
        }
        bytes += count;
        offset += count;
    }
    return offset == n;
}

void serve(int fd, const ServerConfig& config, ServerMetrics& m)
{
    while (!stop)
    {
        std::vector<std::uint8_t> frame(rnp::HEADER_SIZE);
        if (!transfer(fd, frame.data(), frame.size(), false, m.bytes_received, m)) return;
        rnp::Message req{};
        std::size_t consumed;
        bool bench = config.cpu_rounds != 0;
        auto result = rnp::try_decode(frame, req, consumed, bench);
        if (result == rnp::DecodeResult::Invalid) { ++m.protocol_errors; return; }
        if (result == rnp::DecodeResult::NeedMore)
        {
            std::uint32_t len;
            std::memcpy(&len, frame.data()+4, sizeof(len));
            frame.resize(rnp::HEADER_SIZE + ntohl(len));
            if (!transfer(fd, frame.data()+rnp::HEADER_SIZE, frame.size()-rnp::HEADER_SIZE,
                          false, m.bytes_received, m, true)) return;
            if (rnp::try_decode(frame, req, consumed, bench) != rnp::DecodeResult::Complete)
                { ++m.protocol_errors; return; }
        }
        ++m.submitted;
        m.peak_inflight = 1;
        try
        {
            auto response = rnp::handle_request(req, config.cpu_rounds);
            ++m.completed;
            if (!transfer(fd, response.data(), response.size(), true, m.bytes_sent, m)) {
                if (stop) ++m.pending_responses_on_shutdown;
                return;
            }
        }
        catch (...) { ++m.completed; ++m.protocol_errors; return; }
    }
}
}

int main(int argc, char** argv)
{
    ServerConfig config;
    auto parsed = parse_server_config(argc, argv, config);
    if (parsed != ConfigResult::Ok) return parsed == ConfigResult::Help ? 0 : 1;
    struct sigaction sa{};
    sa.sa_handler = signal_stop;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, nullptr) || sigaction(SIGTERM, &sa, nullptr)) return 1;
    std::signal(SIGPIPE, SIG_IGN);
    Socket listener{socket(AF_INET, SOCK_STREAM, 0)};
    int yes = 1;
    timeval wake{1, 0};
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(config.port);
    address.sin_addr.s_addr = htonl(config.cpu_rounds ? INADDR_LOOPBACK : INADDR_ANY);
    socklen_t len = sizeof(address);
    if (listener.fd < 0 || setsockopt(listener.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) ||
        setsockopt(listener.fd, SOL_SOCKET, SO_RCVTIMEO, &wake, sizeof(wake)) ||
        bind(listener.fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) ||
        listen(listener.fd, SOMAXCONN) ||
        getsockname(listener.fd, reinterpret_cast<sockaddr*>(&address), &len))
    {
        std::cerr << net::errno_message("blocking listener") << '\n';
        return 1;
    }
    std::cout << "READY " << ntohs(address.sin_port) << std::endl;
    ServerMetrics m;
    bool ok = true;
    while (!stop)
    {
        Socket peer{accept(listener.fd, nullptr, nullptr)};
        if (peer.fd < 0)
        {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            ++m.socket_errors;
            ok = false;
            break;
        }
        if (setsockopt(peer.fd, SOL_SOCKET, SO_RCVTIMEO, &wake, sizeof(wake)) ||
            setsockopt(peer.fd, SOL_SOCKET, SO_SNDTIMEO, &wake, sizeof(wake)))
        {
            ++m.socket_errors;
            continue;
        }
        ++m.accepted;
        m.active = m.peak_connections = 1;
        if (config.verbose) std::cout << "Client connected\n";
        serve(peer.fd, config, m);
        ++m.closed;
        m.active = 0;
    }
    return (m.write(config.metrics_path) && ok) ? 0 : 1;
}
