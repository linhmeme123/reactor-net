#include "net_utils.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <sys/socket.h>

// macOS không có MSG_NOSIGNAL; khi đó ta bỏ qua SIGPIPE bằng signal().
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace net {

bool send_all(int fd, const char* data, std::size_t length) {
    std::size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(fd,
                            data + total_sent,
                            length - total_sent,
                            MSG_NOSIGNAL);

        if (sent < 0) {
            if (errno == EINTR) {
                continue;  // bị tín hiệu ngắt: gửi lại phần còn thiếu
            }
            return false;
        }

        if (sent == 0) {  // không nên xảy ra với TCP, coi như lỗi
            errno = EIO;
            return false;
        }

        total_sent += static_cast<std::size_t>(sent);
    }

    return true;
}

ssize_t recv_some(int fd, char* buffer, std::size_t capacity) {
    while (true) {
        ssize_t n = recv(fd, buffer, capacity, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n;
    }
}

bool recv_exact(int fd, char* buffer, std::size_t length) {
    std::size_t total = 0;

    while (total < length) {
        ssize_t n = recv_some(fd, buffer + total, length - total);
        if (n <= 0) {
            if (n == 0) {
                errno = ECONNRESET;  // đóng giữa chừng
            }
            return false;
        }
        total += static_cast<std::size_t>(n);
    }

    return true;
}

bool parse_port(const char* text, std::uint16_t& port) {
    if (text == nullptr || *text == '\0') {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    long value = std::strtol(text, &end, 10);
    if (errno != 0 || *end != '\0' || value < 1 || value > 65535) {
        return false;
    }
    port = static_cast<std::uint16_t>(value);
    return true;
}

std::string errno_message(const char* what) {
    int saved = errno;
    return std::string(what) + ": " + std::strerror(saved) +
           " (errno=" + std::to_string(saved) + ")";
}

}  // namespace net
