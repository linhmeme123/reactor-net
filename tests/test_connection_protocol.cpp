#include "connection.hpp"
#include "protocol.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
    void check(bool condition, const char *description)
    {
        if (!condition)
            throw std::runtime_error(description);
    }

    struct SocketPair
    {
        int fds[2]{-1, -1};
        SocketPair()
        {
            check(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0, "socketpair");
            for (int fd : fds)
            {
                int flags = fcntl(fd, F_GETFL, 0);
                check(flags != -1 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0, "non-blocking fd");
            }
            int size = 1024;
            check(setsockopt(fds[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size)) == 0,
                  "small send buffer");
        }
        ~SocketPair()
        {
            for (int fd : fds)
                if (fd != -1) close(fd);
        }
    };

    void feed(Connection &connection, int peer, const std::vector<std::uint8_t> &bytes,
              std::size_t chunk_size)
    {
        std::size_t offset = 0;
        while (offset < bytes.size())
        {
            auto size = std::min(chunk_size, bytes.size() - offset);
            ssize_t n = send(peer, bytes.data() + offset, size, 0);
            check(n > 0, "send request chunk");
            offset += static_cast<std::size_t>(n);
            check(connection.handle_read(), "read valid request chunk");
        }
    }

    std::vector<std::uint8_t> drain(Connection &connection, int peer)
    {
        std::vector<std::uint8_t> result;
        std::array<std::uint8_t, 4096> buffer{};
        int iterations = 0;
        while (connection.has_pending_output())
        {
            check(++iterations < 10000 && connection.handle_write(), "write pending response");
            while (true)
            {
                ssize_t n = recv(peer, buffer.data(), buffer.size(), 0);
                if (n == -1)
                {
                    check(errno == EAGAIN || errno == EWOULDBLOCK, "read response");
                    break;
                }
                check(n > 0, "unexpected EOF");
                result.insert(result.end(), buffer.begin(), buffer.begin() + n);
            }
        }
        return result;
    }
}

int main()
{
    std::signal(SIGPIPE, SIG_IGN);
    try
    {
        SocketPair pair;
        Connection connection(pair.fds[0]);
        check(connection.handle_read() && !connection.has_pending_output(), "idle read/EAGAIN");

        auto ping = rnp::encode(rnp::MessageType::PING, {});
        feed(connection, pair.fds[1], ping, 1);
        check(drain(connection, pair.fds[1]) == rnp::encode(rnp::MessageType::PONG, {}),
              "fragmented header and PING response");

        auto echo = rnp::encode(rnp::MessageType::ECHO, {'a', 0, 255});
        auto upper = rnp::encode(rnp::MessageType::UPPERCASE, {'a', 'B', 'z'});
        auto pipeline = ping;
        pipeline.insert(pipeline.end(), echo.begin(), echo.end());
        pipeline.insert(pipeline.end(), upper.begin(), upper.end());
        auto expected = rnp::encode(rnp::MessageType::PONG, {});
        expected.insert(expected.end(), echo.begin(), echo.end());
        auto uppercase_reply = rnp::encode(rnp::MessageType::UPPERCASE, {'A', 'B', 'Z'});
        expected.insert(expected.end(), uppercase_reply.begin(), uppercase_reply.end());
        feed(connection, pair.fds[1], pipeline, pipeline.size());
        check(drain(connection, pair.fds[1]) == expected, "coalesced requests preserve response order");

        std::vector<std::uint8_t> binary(rnp::MAX_PAYLOAD_SIZE);
        for (std::size_t i = 0; i < binary.size(); ++i)
            binary[i] = static_cast<std::uint8_t>(i % 256);
        auto maximum = rnp::encode(rnp::MessageType::ECHO, binary);
        feed(connection, pair.fds[1], maximum, 1024);
        check(drain(connection, pair.fds[1]) == maximum, "64 KiB payload and partial writes");

        for (const auto &invalid : {
                 std::vector<std::uint8_t>{0x52, 0x4E, 1, 3, 0, 1, 0, 1},
                 rnp::encode(rnp::MessageType::PING, {'x'}),
                 rnp::encode(rnp::MessageType::PONG, {})})
        {
            SocketPair rejected;
            Connection client(rejected.fds[0]);
            check(send(rejected.fds[1], invalid.data(), invalid.size(), 0) ==
                      static_cast<ssize_t>(invalid.size()), "send invalid frame");
            check(!client.handle_read(), "invalid frame/request must close the connection");
        }

        SocketPair incomplete;
        Connection truncated(incomplete.fds[0]);
        feed(truncated, incomplete.fds[1], {0x52, 0x4E, 1}, 3);
        close(incomplete.fds[1]);
        incomplete.fds[1] = -1;
        check(!truncated.handle_read(), "EOF in incomplete frame");

        std::cout << "PASS: fragmented/coalesced frames, 64 KiB binary payload, partial writes, invalid requests and EOF\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
