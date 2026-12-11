
#include "reactor_server.hpp"
#include "net_utils.hpp"
#include "message_handler.hpp"

#include <cerrno>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <limits>
#include <algorithm>

ReactorServer::ReactorServer(ServerConfig config, bool single)
    : config_(std::move(config)), single_(single)
{
    if (!single_)
    {
        completions_ = std::make_unique<CompletionQueue>(!config_.metrics_path.empty());
        thread_pool_ = std::make_unique<ThreadPool>(config_.workers,
            config_.queue_capacity, !config_.metrics_path.empty());
    }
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
    address.sin_port = htons(config_.port);
    address.sin_addr.s_addr = htonl(config_.cpu_rounds ? INADDR_LOOPBACK : INADDR_ANY);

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

    socklen_t length = sizeof(address);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) != 0)
    {
        close(fd);
        return -1;
    }
    config_.port = ntohs(address.sin_port);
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
        std::cerr << net::errno_message("epoll_create1")
                  << '\n';

        return false;
    }

    if (!add_to_epoll(
            server_fd_,
            EPOLLIN,
            LISTENER_TOKEN))
    {
        return false;
    }

    // NEW: Monitor worker completion notifications.
    if (!single_ && !add_to_epoll(
            completions_->fd(),
            EPOLLIN,
            COMPLETION_TOKEN))
    {
        std::cerr << net::errno_message("eventfd ADD")
                  << '\n';

        return false;
    }

    return true;
}

bool ReactorServer::add_to_epoll(
    int fd,
    std::uint32_t events,
    std::uint64_t token)
{
    epoll_event event{};

    event.events = events;

    event.data.u64 = token;

    return epoll_ctl(
               epoll_fd_,
               EPOLL_CTL_ADD,
               fd,
               &event) == 0;
}

bool ReactorServer::modify_epoll(
    int fd,
    std::uint32_t events,
    std::uint64_t token)
{
    epoll_event event{};

    event.events = events;

    event.data.u64 = token;

    return epoll_ctl(
               epoll_fd_,
               EPOLL_CTL_MOD,
               fd,
               &event) == 0;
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

        ++metrics_.socket_errors;
        std::cerr << net::errno_message("accept4")
                  << '\n';

        return false;
    }

    if (next_connection_id_ ==
        std::numeric_limits<std::uint64_t>::max())
    {
        close(client_fd);
        return false;
    }

    ++metrics_.accepted;
    if (connections_.size() >= config_.max_connections)
    {
        ++metrics_.rejected_connections;
        ++metrics_.closed;
        close(client_fd);
        return true;
    }

    // NEW: Generate unique connection ID
    std::uint64_t connection_id =
        next_connection_id_++;

    connections_.try_emplace(
        connection_id,
        client_fd, config_.cpu_rounds != 0,
        config_.metrics_path.empty() ? nullptr : &metrics_);

    if (!add_to_epoll(
            client_fd,
            EPOLLIN,
            connection_id))
    {
        connections_.erase(connection_id);

        close(client_fd);
        ++metrics_.closed;
        ++metrics_.socket_errors;

        return true;
    }

    metrics_.active = connections_.size();
    metrics_.peak_connections = std::max(metrics_.peak_connections, metrics_.active);
    if (config_.verbose) std::cout << "Client connected. FD: "
              << client_fd
              << ", ID: "
              << connection_id
              << '\n';

    return true;
}

void ReactorServer::close_connection(std::uint64_t connection_id)
{
    auto it = connections_.find(connection_id);

    if (it == connections_.end())
        return;

    int fd = it->second.fd();

    epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);

    close(fd);

    connections_.erase(it);

    ++metrics_.closed;
    metrics_.active = connections_.size();
    if (config_.verbose) std::cout << "Client disconnected. FD: " << fd << ", ID: " << connection_id << '\n';
}

void ReactorServer::handle_client_event(std::uint64_t connection_id, std::uint32_t events)
{
    auto it = connections_.find(connection_id);

    if (it == connections_.end())
        return;

    if (events & (EPOLLERR | EPOLLHUP))
    {
        if (events & EPOLLERR) ++metrics_.socket_errors;
        close_connection(connection_id);
        return;
    }

    Connection &connection = it->second;

    auto previous_state = connection.state();

    bool alive = true;

    if (connection.state() == ConnectionState::READING && (events & EPOLLIN))
    {
        alive = connection.handle_read();
    }
    else if (connection.state() == ConnectionState::WRITING && (events & EPOLLOUT))
    {
        alive = connection.handle_write();
    }
    else
    {
        return;
    }

    // Sau khi nhận dữ liệu hoặc gửi hết response,
    // kiểm tra Input Buffer còn request hay không.
    if (alive && connection.state() == ConnectionState::READING)
    {
        alive = dispatch_request(
            connection_id,
            connection);
    }

    if (!alive)
    {
        close_connection(connection_id);
        return;
    }

    if (previous_state != connection.state())
    {
        if (!update_interest(
                connection_id,
                connection))
        {
            close_connection(connection_id);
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

    if (config_.verbose)
        std::cout << "ReactorNet " << (single_ ? "Single Reactor" : "Multi-worker Reactor")
                  << " listening on port " << config_.port << ", workers: "
                  << (single_ ? 0 : config_.workers) << '\n';
    std::cout << "READY " << config_.port << std::endl;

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

            std::cerr
                << net::errno_message("epoll_wait")
                << '\n';

            failed = true;

            break;
        }

        for (int i = 0; i < ready && !stop; ++i)
        {
            std::uint64_t token =
                events[i].data.u64;

            std::uint32_t event =
                events[i].events;

            // 1. New TCP connection
            if (token == LISTENER_TOKEN)
            {
                if (event & (EPOLLERR | EPOLLHUP))
                {
                    failed = true;
                    break;
                }

                if ((event & EPOLLIN) &&
                    !handle_accept())
                {
                    failed = true;
                    break;
                }
            }

            // 2. Worker completion
            else if (token == COMPLETION_TOKEN)
            {
                if (event & (EPOLLERR | EPOLLHUP))
                {
                    failed = true;
                    break;
                }

                if ((event & EPOLLIN) &&
                    !handle_completion())
                {
                    failed = true;
                    break;
                }
            }

            // 3. Client socket event
            else
            {
                handle_client_event(
                    token,
                    event);
            }
        }
    }

    cleanup();

    if (config_.verbose) std::cout << "Server stopped\n";
    if (!metrics_.write(config_.metrics_path))
    {
        std::cerr << "Cannot write server metrics\n";
        return false;
    }
    return !failed;
}

void ReactorServer::cleanup()
{
    // Stop accepting new tasks and join workers.
    if (thread_pool_)
    {
        thread_pool_->shutdown();
        auto discarded = completions_->take_all();
        metrics_.completed += discarded.size();
        metrics_.discarded_on_shutdown += discarded.size();
        metrics_.peak_task_queue = thread_pool_->peak_depth();
        metrics_.peak_completion_queue = completions_->peak_depth();
    }

    inflight_ = 0;
    metrics_.inflight = 0;

    for (const auto &entry : connections_)
    {
        if (entry.second.has_pending_output()) ++metrics_.pending_responses_on_shutdown;
        close(entry.second.fd());
    }

    metrics_.closed += connections_.size();
    connections_.clear();
    metrics_.active = 0;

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

bool ReactorServer::dispatch_request(
    std::uint64_t connection_id,
    Connection &connection)
{
    if (connection.state() !=
        ConnectionState::READING)
    {
        return true;
    }

    rnp::Message message{};

    auto result = connection.take_request(message);

    if (result == rnp::DecodeResult::NeedMore)
    {
        return true;
    }

    if (result == rnp::DecodeResult::Invalid)
    {
        ++metrics_.protocol_errors;
        return false;
    }

    // Same codec/Connection/epoll path; inline execution is the single-thread baseline.
    if (single_)
    {
        ++metrics_.submitted;
        metrics_.peak_inflight = 1;
        try
        {
            auto response = rnp::handle_request(message, config_.cpu_rounds);
            ++metrics_.completed;
            return connection.set_response(std::move(response));
        }
        catch (...)
        {
            ++metrics_.completed;
            ++metrics_.protocol_errors;
            return false;
        }
    }

    // Global backpressure.
    if (inflight_ >= config_.max_inflight)
    {
        ++metrics_.rejected;
        if (config_.verbose) std::cerr << "Server overloaded\n";

        return false;
    }

    bool accepted = thread_pool_->submit(
        [queue = completions_.get(),
         cpu_rounds = config_.cpu_rounds,
         connection_id,
         message = std::move(message)]()
        {
            std::vector<std::uint8_t> response;

            try
            {
                response = rnp::handle_request(message, cpu_rounds);
            }
            catch (...)
            {
                // Empty response tells Reactor
                // to close this connection.
            }

            queue->push({connection_id,
                         std::move(response)});
        });

    if (!accepted)
    {
        ++metrics_.rejected;
        if (config_.verbose) std::cerr << "Task queue full or stopped\n";

        return false;
    }

    ++inflight_;
    ++metrics_.submitted;
    metrics_.inflight = inflight_;
    metrics_.peak_inflight = std::max(metrics_.peak_inflight, metrics_.inflight);

    return true;
}

bool ReactorServer::update_interest(
    std::uint64_t connection_id,
    const Connection &connection)
{
    std::uint32_t events = 0;

    switch (connection.state())
    {
    case ConnectionState::READING:
    {
        events = EPOLLIN;
        break;
    }

    case ConnectionState::PROCESSING:
    {
        events = 0;
        break;
    }

    case ConnectionState::WRITING:
    {
        events = EPOLLOUT;
        break;
    }
    }

    if (!modify_epoll(
            connection.fd(),
            events,
            connection_id))
    {
        ++metrics_.socket_errors;
        std::cerr << net::errno_message("epoll MOD")
                  << '\n';

        return false;
    }

    return true;
}

bool ReactorServer::handle_completion()
{
    if (!completions_->consume_signal())
    {
        return false;
    }

    auto results = completions_->take_all();

    while (!results.empty())
    {
        Completion completion =
            std::move(results.front());

        results.pop();

        if (inflight_ == 0)
            return false;

        --inflight_;
        ++metrics_.completed;
        metrics_.inflight = inflight_;
        if (completion.response.empty()) ++metrics_.protocol_errors;

        auto it = connections_.find(
            completion.connection_id);

        // Connection has already been closed.
        if (it == connections_.end())
        {
            ++metrics_.stale;
            continue;
        }

        Connection &connection = it->second;

        if (!connection.set_response(
                std::move(completion.response)))
        {
            close_connection(
                completion.connection_id);

            continue;
        }

        if (!update_interest(
                completion.connection_id,
                connection))
        {
            close_connection(
                completion.connection_id);
        }
    }

    return true;
}