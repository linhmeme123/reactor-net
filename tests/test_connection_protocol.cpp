#include "connection.hpp"
#include "message_handler.hpp"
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
    // Mô phỏng vòng reactor -> worker -> reactor cho từng frame đã đủ:
    // take_request() lấy request, handle_request() xử lý, set_response() nạp output.
    std::vector<std::uint8_t> serve_all(Connection &connection, int peer, std::size_t expected_requests)
    {
        std::vector<std::uint8_t> result;
        for (std::size_t i = 0; i < expected_requests; ++i)
        {
            rnp::Message request{};
            check(connection.take_request(request) == rnp::DecodeResult::Complete,
                  "take_request returns a complete frame");
            check(connection.state() == ConnectionState::PROCESSING, "state PROCESSING after take_request");
            rnp::Message ignored{};
            check(connection.take_request(ignored) == rnp::DecodeResult::Invalid,
                  "no second request while PROCESSING");
            check(connection.set_response(rnp::handle_request(request)), "set_response accepts response");
            check(connection.state() == ConnectionState::WRITING, "state WRITING after set_response");
            auto bytes = drain(connection, peer);
            result.insert(result.end(), bytes.begin(), bytes.end());
            check(connection.state() == ConnectionState::READING, "state READING after full write");
        }
        rnp::Message none{};
        check(connection.take_request(none) == rnp::DecodeResult::NeedMore, "input buffer fully consumed");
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
        rnp::Message none{};
        check(connection.take_request(none) == rnp::DecodeResult::NeedMore, "no request yet");

        auto ping = rnp::encode(rnp::MessageType::PING, {});
        feed(connection, pair.fds[1], ping, 1);
        check(serve_all(connection, pair.fds[1], 1) == rnp::encode(rnp::MessageType::PONG, {}),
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
        check(serve_all(connection, pair.fds[1], 3) == expected, "coalesced requests preserve response order");

        std::vector<std::uint8_t> binary(rnp::MAX_PAYLOAD_SIZE);
        for (std::size_t i = 0; i < binary.size(); ++i)
            binary[i] = static_cast<std::uint8_t>(i % 256);
        auto maximum = rnp::encode(rnp::MessageType::ECHO, binary);
        feed(connection, pair.fds[1], maximum, 1024);
        check(serve_all(connection, pair.fds[1], 1) == maximum, "64 KiB payload and partial writes");

        {
            // Header sai (type không hợp lệ ở mức protocol) -> take_request báo Invalid.
            SocketPair rejected;
            Connection client(rejected.fds[0]);
            std::vector<std::uint8_t> bad{0x52, 0x4E, 1, 0x42, 0, 0, 0, 0};
            check(send(rejected.fds[1], bad.data(), bad.size(), 0) ==
                      static_cast<ssize_t>(bad.size()), "send invalid frame");
            check(client.handle_read(), "read invalid frame bytes");
            rnp::Message message{};
            check(client.take_request(message) == rnp::DecodeResult::Invalid, "invalid frame is rejected");
        }

        for (const auto &unsupported : {rnp::encode(rnp::MessageType::PING, {'x'}),
                                        rnp::encode(rnp::MessageType::PONG, {})})
        {
            // Frame hợp lệ nhưng request không được hỗ trợ: handle_request ném lỗi,
            // worker trả response rỗng và set_response từ chối -> reactor đóng kết nối.
            SocketPair rejected;
            Connection client(rejected.fds[0]);
            check(send(rejected.fds[1], unsupported.data(), unsupported.size(), 0) ==
                      static_cast<ssize_t>(unsupported.size()), "send unsupported request");
            check(client.handle_read(), "read unsupported request bytes");
            rnp::Message message{};
            check(client.take_request(message) == rnp::DecodeResult::Complete, "frame decodes");
            bool threw = false;
            try { rnp::handle_request(message); }
            catch (const std::invalid_argument &) { threw = true; }
            check(threw, "handle_request rejects unsupported request");
            check(!client.set_response({}), "empty response is refused");
        }

        SocketPair incomplete;
        Connection truncated(incomplete.fds[0]);
        feed(truncated, incomplete.fds[1], {0x52, 0x4E, 1}, 3);
        close(incomplete.fds[1]);
        incomplete.fds[1] = -1;
        check(!truncated.handle_read(), "EOF in incomplete frame");

        std::cout << "PASS: take_request/set_response, fragmented/coalesced frames, 64 KiB binary payload, partial writes, invalid requests and EOF\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
