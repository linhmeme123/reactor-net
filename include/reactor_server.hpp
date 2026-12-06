#pragma once

#include "connection.hpp"

#include <csignal>
#include <cstdint>
#include <unordered_map>

class ReactorServer
{
public:
    explicit ReactorServer(std::uint16_t port);
    ~ReactorServer();

    // Tránh sao chép đối tượng đang sở hữu các socket và epoll descriptor.
    ReactorServer(const ReactorServer &) = delete;
    ReactorServer &operator=(const ReactorServer &) = delete;

    // Theo dõi cờ do signal handler cập nhật. false nếu khởi tạo/event loop lỗi.
    bool run(const volatile std::sig_atomic_t &stop);

private:
    bool initialize();
    int create_server_socket();
    bool add_to_epoll(int fd, std::uint32_t events);
    bool modify_epoll(int fd, std::uint32_t events);
    bool handle_accept();
    void handle_client_event(int fd, std::uint32_t events);
    void close_connection(int fd);
    void cleanup();

    static constexpr int MAX_EVENTS = 64;

    std::uint16_t port_;
    int server_fd_ = -1;
    int epoll_fd_ = -1;
    std::unordered_map<int, Connection> connections_;// ánh xạ FD của client -> trạng thái của client
};
