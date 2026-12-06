
#include "reactor_server.hpp"
#include "net_utils.hpp"

#include <cerrno>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

ReactorServer::ReactorServer(std::uint16_t port)
    : port_(port)
{
}

ReactorServer::~ReactorServer()
{
    cleanup();
}

int ReactorServer::create_server_socket()
{
    int fd = socket(
        AF_INET,
        SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
        0);

    if (fd == -1)
    {
        std::cerr << net::errno_message("socket") << '\n';
        return -1;
    }

    int opt = 1;

    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1)
    {
        std::cerr << net::errno_message("setsockopt") << '\n';
        close(fd);
        return -1;
    }

    sockaddr_in address{};

    address.sin_family = AF_INET;
    address.sin_port = htons(port_);
    address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(fd, reinterpret_cast<sockaddr *>(&address),
             sizeof(address)) == -1)
    {
        std::cerr << net::errno_message("bind") << '\n';
        close(fd);
        return -1;
    }

    if (listen(fd, SOMAXCONN) == -1)
    {
        std::cerr << net::errno_message("listen") << '\n';
        close(fd);
        return -1;
    }

    return fd;
}

bool ReactorServer::initialize()
{
    server_fd_ = create_server_socket();

    if (server_fd_ == -1)
        return false;

    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd_ == -1)
    {
        std::cerr << net::errno_message("epoll_create1") << '\n';
        return false;
    }

    if (!add_to_epoll(server_fd_, EPOLLIN))
    {
        std::cerr << net::errno_message("epoll ADD") << '\n';
        return false;
    }

    return true;
}

bool ReactorServer::add_to_epoll(
    int fd, std::uint32_t events)
{
    epoll_event event{};

    event.events = events;
    event.data.fd = fd;

    return epoll_ctl(
               epoll_fd_, EPOLL_CTL_ADD, fd, &event) == 0;
}

bool ReactorServer::modify_epoll(
    int fd, std::uint32_t events)
{
    epoll_event event{};

    event.events = events;
    event.data.fd = fd;

    return epoll_ctl(
               epoll_fd_, EPOLL_CTL_MOD, fd, &event) == 0;
}

bool ReactorServer::handle_accept()
{
    sockaddr_in client_addr{};
    socklen_t client_len = sizeof(client_addr);

    int client_fd = accept4(
        server_fd_,
        reinterpret_cast<sockaddr *>(&client_addr),
        &client_len,
        SOCK_NONBLOCK | SOCK_CLOEXEC);

    if (client_fd == -1)
    {
        if (errno == EAGAIN ||
            errno == EWOULDBLOCK ||
            errno == EINTR ||
            errno == ECONNABORTED)
        {
            return true;
        }

        std::cerr << net::errno_message("accept4") << '\n';
        return false;
    }

    if (!add_to_epoll(client_fd, EPOLLIN))
    {
        std::cerr << net::errno_message("epoll ADD") << '\n';
        close(client_fd);
        return true;
    }

    // CHANGED: Pass client_fd to Connection constructor
    connections_.try_emplace(client_fd, client_fd);

    std::cout << "Client connected. FD: "
              << client_fd << '\n';

    return true;
}

void ReactorServer::close_connection(int fd)
{
    epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);

    close(fd);

    connections_.erase(fd);

    std::cout << "Client disconnected. FD: "
              << fd << '\n';
}

void ReactorServer::handle_client_event(
    int fd, std::uint32_t events)
{
    auto it = connections_.find(fd);

    if (it == connections_.end())
        return;

    if (events & (EPOLLERR | EPOLLHUP))
    {
        close_connection(fd);
        return;
    }

    Connection &connection = it->second;

    bool alive = true;

    // Output state before handling the event
    bool was_pending = connection.has_pending_output();

    if (!was_pending && (events & EPOLLIN))
    {
        // CHANGED: Connection already stores fd_
        alive = connection.handle_read();
    }
    else if (was_pending && (events & EPOLLOUT))
    {
        // CHANGED: Connection already stores fd_
        alive = connection.handle_write();
    }

    if (!alive)
    {
        close_connection(fd);
        return;
    }

    // Recheck output state after processing
    bool has_pending = connection.has_pending_output();

    if (was_pending != has_pending)
    {
        std::uint32_t next_event =
            has_pending ? EPOLLOUT : EPOLLIN;

        if (!modify_epoll(fd, next_event))
        {
            std::cerr << net::errno_message("epoll MOD")
                      << '\n';

            close_connection(fd);
        }
    }
}

bool ReactorServer::run(
    const volatile std::sig_atomic_t &stop)
{
    if (!initialize())
    {
        cleanup();
        return false;
    }

    epoll_event events[MAX_EVENTS]{};

    std::cout << "ReactorNet Protocol Server listening on 0.0.0.0:"
              << port_ << '\n';

    bool failed = false;

    while (!stop && !failed)
    {
        int ready = epoll_wait(
            epoll_fd_,
            events,
            MAX_EVENTS,
            1000);

        if (ready == -1)
        {
            if (errno == EINTR)
                continue;

            std::cerr << net::errno_message("epoll_wait")
                      << '\n';

            failed = true;
            break;
        }

        for (int i = 0; i < ready && !stop; ++i)
        {
            int fd = events[i].data.fd;

            std::uint32_t event = events[i].events;

            if (fd == server_fd_)
            {
                if (event & (EPOLLERR | EPOLLHUP))
                {
                    failed = true;
                    break;
                }

                if ((event & EPOLLIN) && !handle_accept())
                {
                    failed = true;
                    break;
                }
            }
            else
            {
                handle_client_event(fd, event);
            }
        }
    }

    cleanup();

    std::cout << "Server stopped\n";

    return !failed;
}

void ReactorServer::cleanup()
{
    for (const auto &entry : connections_)
    {
        close(entry.first);
    }

    connections_.clear();

    if (epoll_fd_ != -1)
    {
        close(epoll_fd_);
        epoll_fd_ = -1;
    }

    if (server_fd_ != -1)
    {
        close(server_fd_);
        server_fd_ = -1;
    }
}
