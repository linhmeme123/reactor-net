
#include <iostream>
#include <cstring>
#include <cerrno>

#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

constexpr int PORT = 8080;
constexpr int BUFFER_SIZE = 4096;

// Gửi toàn bộ dữ liệu, kể cả khi send() chỉ gửi được một phần
bool send_all(int fd, const char* data, size_t length) {
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(
            fd,
            data + total_sent,
            length - total_sent,
            MSG_NOSIGNAL
        );

        if (sent < 0 && errno == EINTR) {
            continue;
        }

        if (sent <= 0) {
            return false;
        }

        total_sent += static_cast<size_t>(sent);
    }

    return true;
}

// Xử lý dữ liệu của một client
void handle_client(int client_fd) {
    char buffer[BUFFER_SIZE];

    while (true) {
        ssize_t bytes_received = recv(
            client_fd,
            buffer,
            sizeof(buffer),
            0
        );

        if (bytes_received == 0) {
            std::cout << "Client disconnected\n";
            break;
        }

        if (bytes_received < 0) {
            if (errno == EINTR) {
                continue;
            }

            std::cerr << "Receive error: "
                      << strerror(errno) << '\n';
            break;
        }

        std::cout << "Received "
                  << bytes_received << " bytes\n";

        if (!send_all(
                client_fd,
                buffer,
                static_cast<size_t>(bytes_received))) {
            std::cerr << "Send failed\n";
            break;
        }
    }

    close(client_fd);
}

int main() {
    // 1. Create socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1) {
        std::cerr << strerror(errno) << '\n';
        return 1;
    }

    // 2. Allow local address reuse
    int opt = 1;

    if (setsockopt(
            server_fd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &opt,
            sizeof(opt)) == -1) {
        std::cerr << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    // 3. Configure server address
    sockaddr_in server_addr{};

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    // 4. Bind
    if (bind(
            server_fd,
            reinterpret_cast<sockaddr*>(&server_addr),
            sizeof(server_addr)) == -1) {
        std::cerr << "Bind failed: "
                  << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    // 5. Listen
    if (listen(server_fd, SOMAXCONN) == -1) {
        std::cerr << "Listen failed: "
                  << strerror(errno) << '\n';
        close(server_fd);
        return 1;
    }

    std::cout << "ReactorNet listening on port "
              << PORT << '\n';

    // 6. Accept connections
    while (true) {
        std::cout << "Waiting for client...\n";

        int client_fd = accept(
            server_fd,
            nullptr,
            nullptr
        );

        if (client_fd == -1) {
            if (errno == EINTR) {
                continue;
            }

            std::cerr << "Accept failed: "
                      << strerror(errno) << '\n';
            break;
        }

        std::cout << "Client connected. FD: "
                  << client_fd << '\n';

        // 7. Receive and echo data
        handle_client(client_fd);
    }

    // 8. Release listening socket
    close(server_fd);

    return 0;
}
