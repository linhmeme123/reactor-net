#pragma once

#include "connection.hpp"
#include "server_config.hpp"
#include "server_metrics.hpp"
#include <memory>
#include "thread_pool.hpp"
#include "completion_queue.hpp"

#include <csignal>
#include <cstdint>
#include <unordered_map>

class ReactorServer
{
public:
    explicit ReactorServer(ServerConfig config, bool single = false);
    ~ReactorServer();

    // Tránh sao chép đối tượng đang sở hữu các socket và epoll descriptor.
    ReactorServer(const ReactorServer &) = delete;
    ReactorServer &operator=(const ReactorServer &) = delete;

    // Theo dõi cờ do signal handler cập nhật. false nếu khởi tạo/event loop lỗi.
    bool run(const volatile std::sig_atomic_t &stop);

private:
    bool initialize();
    int create_server_socket();
    bool add_to_epoll(int fd, std::uint32_t events, std::uint64_t token);
    bool modify_epoll(int fd, std::uint32_t events, std::uint64_t token);
    bool handle_accept();
    void handle_client_event(std::uint64_t connection_id, std::uint32_t events);
    void close_connection(std::uint64_t connection_id);
    bool dispatch_request(std::uint64_t connection_id, Connection& connection);
    bool handle_completion();
    bool update_interest(std::uint64_t connection_id, const Connection& connection);
    void cleanup();

    static constexpr int MAX_EVENTS = 64;
    static constexpr std::uint64_t LISTENER_TOKEN = 0;
    static constexpr std::uint64_t COMPLETION_TOKEN = 1;

    ServerConfig config_;
    bool single_;
    ServerMetrics metrics_;
    int server_fd_ = -1;
    int epoll_fd_ = -1;
    std::unordered_map<std::uint64_t, Connection> connections_;// ánh xạ FD của client -> trạng thái của client
    std::uint64_t next_connection_id_ = 2;
    std::size_t inflight_ = 0;
    std::unique_ptr<CompletionQueue> completions_;
    std::unique_ptr<ThreadPool> thread_pool_;
};
