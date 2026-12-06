#include "net_utils.hpp"
#include "protocol.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace
{
    constexpr const char *COMMANDS =
        "Commands: PING | ECHO [text] | UPPERCASE [text] | HELP | QUIT\n";

    class Socket
    {
    public:
        explicit Socket(int fd) : fd_(fd) {}
        ~Socket() { if (fd_ != -1) close(fd_); }
        Socket(const Socket &) = delete;
        Socket &operator=(const Socket &) = delete;
        int fd() const { return fd_; }

    private:
        int fd_;
    };

    int connect_to(const char *host, const char *port)
    {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo *result = nullptr;
        int error = getaddrinfo(host, port, &hints, &result);
        if (error != 0)
        {
            std::cerr << "getaddrinfo: " << gai_strerror(error) << '\n';
            return -1;
        }
        std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(result, freeaddrinfo);

        int saved_error = ECONNREFUSED;
        for (addrinfo *address = result; address; address = address->ai_next)
        {
            int fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
            if (fd == -1)
            {
                saved_error = errno;
                continue;
            }

            // Client blocking, nhưng mỗi lần chờ đọc/ghi có timeout 5 giây.
            timeval timeout{5, 0};
            if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0 &&
                setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0 &&
                connect(fd, address->ai_addr, address->ai_addrlen) == 0)
                return fd;

            saved_error = errno;
            close(fd);
        }
        errno = saved_error;
        std::cerr << net::errno_message("connect/socket setup") << '\n';
        return -1;
    }

    bool receive_message(int fd, rnp::Message &message)
    {
        std::vector<std::uint8_t> frame(rnp::HEADER_SIZE);
        if (!net::recv_exact(fd, reinterpret_cast<char *>(frame.data()), frame.size()))
        {
            std::cerr << "Cannot read response header: " << net::errno_message("recv") << '\n';
            return false;
        }

        std::size_t consumed = 0;
        auto result = rnp::try_decode(frame, message, consumed);
        if (result == rnp::DecodeResult::Invalid)
        {
            std::cerr << "Invalid response header\n";
            return false;
        }
        if (result == rnp::DecodeResult::Complete)
            return true;

        // Header đã được decoder kiểm tra trước khi cấp phát payload.
        std::uint32_t network_length = 0;
        std::memcpy(&network_length, frame.data() + 4, sizeof(network_length));
        std::size_t payload_size = ntohl(network_length);
        frame.resize(rnp::HEADER_SIZE + payload_size);
        if (!net::recv_exact(fd,
                             reinterpret_cast<char *>(frame.data() + rnp::HEADER_SIZE),
                             payload_size))
        {
            std::cerr << "Incomplete response payload: " << net::errno_message("recv") << '\n';
            return false;
        }
        return rnp::try_decode(frame, message, consumed) == rnp::DecodeResult::Complete &&
               consumed == frame.size();
    }

    const char *message_name(rnp::MessageType type)
    {
        switch (type)
        {
        case rnp::MessageType::PONG: return "PONG";
        case rnp::MessageType::ECHO: return "ECHO";
        case rnp::MessageType::UPPERCASE: return "UPPERCASE";
        default: return "ERROR";
        }
    }
}

int main(int argc, char *argv[])
{
    if (argc == 2 && std::string(argv[1]) == "--help")
    {
        std::cout << "Usage: " << argv[0] << " [host] [port 1-65535]\n" << COMMANDS;
        return EXIT_SUCCESS;
    }
    const char *host = argc > 1 ? argv[1] : "127.0.0.1";
    const char *port_text = argc > 2 ? argv[2] : "8080";
    std::uint16_t port = 0;
    if (argc > 3 || !net::parse_port(port_text, port))
    {
        std::cerr << "Usage: " << argv[0] << " [host] [port 1-65535]\n";
        return EXIT_FAILURE;
    }

    std::signal(SIGPIPE, SIG_IGN);
    int fd = connect_to(host, port_text);
    if (fd == -1)
        return EXIT_FAILURE;
    Socket socket(fd);
    std::cerr << "Connected to " << host << ':' << port << '\n' << COMMANDS;

    int status = EXIT_SUCCESS;
    bool interactive = isatty(STDIN_FILENO);
    std::string line;
    while (true)
    {
        if (interactive)
            std::cerr << "> ";
        if (!std::getline(std::cin, line))
            break;

        std::size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos)
            continue;
        std::size_t separator = line.find_first_of(" \t", start);
        std::string command = line.substr(start, separator - start);
        std::string text = separator == std::string::npos ? "" : line.substr(separator + 1);
        for (char &letter : command)
        {
            if (letter >= 'a' && letter <= 'z')
                letter = static_cast<char>(letter - 'a' + 'A');
        }

        if (command == "HELP")
        {
            std::cerr << COMMANDS;
            continue;
        }
        if (command == "QUIT" && text.empty())
            break;

        rnp::MessageType type;
        if (command == "PING" && text.empty())
            type = rnp::MessageType::PING;
        else if (command == "ECHO")
            type = rnp::MessageType::ECHO;
        else if (command == "UPPERCASE")
            type = rnp::MessageType::UPPERCASE;
        else
        {
            std::cerr << "Invalid command or PING payload. " << COMMANDS;
            status = EXIT_FAILURE;
            continue;
        }
        if (text.size() > rnp::MAX_PAYLOAD_SIZE)
        {
            std::cerr << "Payload exceeds 65536 bytes\n";
            status = EXIT_FAILURE;
            continue;
        }

        std::vector<std::uint8_t> payload(text.begin(), text.end());
        auto frame = rnp::encode(type, payload);
        if (!net::send_all(socket.fd(), reinterpret_cast<const char *>(frame.data()), frame.size()))
        {
            std::cerr << net::errno_message("send") << '\n';
            return EXIT_FAILURE;
        }

        rnp::Message response{};
        if (!receive_message(socket.fd(), response))
            return EXIT_FAILURE;
        rnp::MessageType expected = type == rnp::MessageType::PING ? rnp::MessageType::PONG : type;
        if (response.header.type != expected ||
            (expected == rnp::MessageType::PONG && !response.payload.empty()))
        {
            std::cerr << "Unexpected response type or PONG payload\n";
            return EXIT_FAILURE;
        }

        std::cout << message_name(response.header.type);
        if (!response.payload.empty())
        {
            std::cout << ' ';
            std::cout.write(reinterpret_cast<const char *>(response.payload.data()),
                            static_cast<std::streamsize>(response.payload.size()));
        }
        std::cout << '\n';
        std::cout.flush();
    }
    if (std::cin.bad())
    {
        std::cerr << "Cannot read commands from stdin\n";
        return EXIT_FAILURE;
    }
    return status;
}
