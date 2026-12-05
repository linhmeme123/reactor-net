#include <iostream>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstdint>
#include <array>
#include <unordered_map>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <unistd.h>

#include "net_utils.hpp"
namespace
{
    constexpr std::uint16_t DEFAULT_PORT = 8080;
    constexpr int BUFFER_SIZE = 4096;
    constexpr int MAX_EVENTS = 64; // mỗi lần gọi epoll_wait có thể nhận về tối đa 64 event

    volatile std::sig_atomic_t g_stop = 0;

    void on_signal(int)
    {
        g_stop = 1;
    }

    bool install_signal_handlers()
    {
        struct sigaction sa{};

        sa.sa_handler = on_signal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0;

        return sigaction(SIGINT, &sa, nullptr) == 0 &&
               sigaction(SIGTERM, &sa, nullptr) == 0;
    }

    struct Connection
    {
        std::array<char, BUFFER_SIZE> output_buffer{};
        std::size_t size = 0;
        std::size_t write_offset = 0; // để lần sau server biết mà gửi từ chỗ đó
    };

    int create_server_socket(std::uint16_t port)
    {
        int server_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

        if (server_fd == -1)
        {
            std::cerr << net::errno_message("socket") << '\n';
            return -1;
        }

        int opt = 1;

        if (setsockopt(
                server_fd,
                SOL_SOCKET,
                SO_REUSEADDR,
                &opt,
                sizeof(opt)) == -1)
        {
            std::cerr << net::errno_message("setsockopt") << '\n';
            close(server_fd);
            return -1;
        }

        sockaddr_in server_addr{};

        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port);
        server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(
                server_fd,
                reinterpret_cast<sockaddr *>(&server_addr),
                sizeof(server_addr)) == -1)
        {
            std::cerr << net::errno_message("bind") << '\n';
            close(server_fd);
            return -1;
        }

        if (listen(server_fd, SOMAXCONN) == -1)
        {
            std::cerr << net::errno_message("listen") << '\n';
            close(server_fd);
            return -1;
        }

        return server_fd;
    }

    bool add_to_epoll(
        int epoll_fd,
        int fd,
        std::uint32_t events)
    {
        epoll_event event{};

        event.events = events;
        event.data.fd = fd;

        return epoll_ctl(
                   epoll_fd,
                   EPOLL_CTL_ADD,
                   fd,
                   &event) == 0;
    }

    bool modify_epoll(
        int epoll_fd,
        int fd,
        std::uint32_t events)
    {
        epoll_event event{};

        event.events = events;
        event.data.fd = fd;

        return epoll_ctl(
                   epoll_fd,
                   EPOLL_CTL_MOD,
                   fd,
                   &event) == 0;
    }

    void close_connection(
        int epoll_fd,
        int fd,
        std::unordered_map<int, Connection> &connections)
    {
        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);

        close(fd);

        connections.erase(fd);

        std::cout << "Client disconnected. FD: "
                  << fd << '\n';
    }

    // tiếp nhận client mới
    bool handle_accept(int server_fd, int epoll_fd, std::unordered_map<int, Connection> &connections)
    {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept4(
            server_fd,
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

        if (!add_to_epoll(epoll_fd, client_fd, EPOLLIN))
        {
            std::cerr << net::errno_message("epoll ADD") << '\n';
            close(client_fd);
            return true;
        }

        connections.try_emplace(client_fd);

        std::cout << "Client connected. FD: "
                  << client_fd << '\n';

        return true;
    }

    // nhận dữ liệu, chỉ đọc dữ liệu 1 lần rồi trả quyền điều khiển về event loop
    bool handle_read(int fd, Connection &conn)
    {
        ssize_t n = recv(
            fd,
            conn.output_buffer.data(),
            conn.output_buffer.size(),
            0);

        if (n > 0)
        {
            conn.size = static_cast<std::size_t>(n);
            conn.write_offset = 0;

            return true;
        }

        if (n == 0)
        {
            return false;
        }

        if (errno == EAGAIN ||
            errno == EWOULDBLOCK ||
            errno == EINTR)
        {
            return true;
        }

        std::cerr << net::errno_message("recv") << '\n';

        return false;
    }

    // gửi dữ liệu
    bool handle_write(int fd, Connection &conn)
    {
        ssize_t n = send(
            fd,
            conn.output_buffer.data() + conn.write_offset,
            conn.size - conn.write_offset,
            MSG_NOSIGNAL);

        if (n > 0)
        {
            conn.write_offset += static_cast<std::size_t>(n);

            // Đã gửi hết dữ liệu
            if (conn.write_offset == conn.size)
            {
                conn.size = 0;
                conn.write_offset = 0;
            }

            return true;
        }

        if (n == -1 &&
            (errno == EAGAIN ||
             errno == EWOULDBLOCK ||
             errno == EINTR))
        {
            return true;
        }

        return false;
    }

} 


int main(int argc, char* argv[])
{
    // 1. Parse port
    std::uint16_t port = DEFAULT_PORT;

    if (argc > 1 && !net::parse_port(argv[1], port))
    {
        std::cerr << "Usage: "
                  << argv[0]
                  << " [port 1-65535]\n";

        return EXIT_FAILURE;
    }

    std::cout.setf(std::ios::unitbuf);

    if (!install_signal_handlers())
    {
        std::cerr << net::errno_message("sigaction")
                  << '\n';
        return EXIT_FAILURE;
    }

    // 2. Create non-blocking listening socket
    int server_fd = create_server_socket(port);

    if (server_fd == -1)
        return EXIT_FAILURE;

    // 3. Create epoll instance
    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd == -1)
    {
        std::cerr << net::errno_message("epoll_create1")
                  << '\n';

        close(server_fd);
        return EXIT_FAILURE;
    }

    // 4. Register listening socket
    if (!add_to_epoll(epoll_fd, server_fd, EPOLLIN))
    {
        std::cerr << net::errno_message("epoll ADD")
                  << '\n';

        close(epoll_fd);
        close(server_fd);

        return EXIT_FAILURE;
    }

    // 5. Connection Manager
    std::unordered_map<int, Connection> connections;

    epoll_event events[MAX_EVENTS];

    std::cout << "ReactorNet Non-blocking Server "
              << "listening on 0.0.0.0:"
              << port << '\n';

    bool failed = false;

    // 6. Reactor Event Loop
    while (!g_stop && !failed)
    {
        int ready = epoll_wait(
            epoll_fd,
            events,
            MAX_EVENTS,
            1000
        );

        if (ready == -1)
        {
            if (errno == EINTR)
                continue;

            std::cerr << net::errno_message("epoll_wait")
                      << '\n';

            failed = true;
            break;
        }

        for (int i = 0; i < ready && !g_stop; ++i)
        {
            int fd = events[i].data.fd;

            std::uint32_t event = events[i].events;

            // A. New client connection
            if (fd == server_fd)
            {
                if (event & (EPOLLERR | EPOLLHUP))
                {
                    failed = true;
                    break;
                }

                if (event & EPOLLIN)
                {
                    if (!handle_accept(
                            server_fd,
                            epoll_fd,
                            connections))
                    {
                        failed = true;
                        break;
                    }
                }

                continue;
            }

            // B. Find existing connection
            auto it = connections.find(fd);

            if (it == connections.end())
                continue;

            Connection& conn = it->second;

            // C. Fatal error or full hang-up
            if (event & (EPOLLERR | EPOLLHUP))
            {
                close_connection(
                    epoll_fd, fd, connections
                );

                continue;
            }

            bool alive = true;

            bool was_pending = conn.size > 0;

            // D. Read incoming data
            if (!was_pending && (event & EPOLLIN))
            {
                alive = handle_read(fd, conn);
            }

            // E. Write pending data
            else if (was_pending && (event & EPOLLOUT))
            {
                alive = handle_write(fd, conn);
            }

            // F. Client disconnected
            if (!alive)
            {
                close_connection(
                    epoll_fd, fd, connections
                );

                continue;
            }

            // G. Switch between READ and WRITE
            bool has_pending = conn.size > 0;

            if (was_pending != has_pending)
            {
                std::uint32_t next_event =
                    has_pending ? EPOLLOUT : EPOLLIN;

                if (!modify_epoll(
                        epoll_fd,
                        fd,
                        next_event))
                {
                    close_connection(
                        epoll_fd, fd, connections
                    );
                }
            }
        }
    }

    // 7. Cleanup
    for (const auto& entry : connections)
    {
        close(entry.first);
    }

    connections.clear();

    close(epoll_fd);
    close(server_fd);

    std::cout << "Server stopped\n";

    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
