// ReactorNet – Milestone 1: Blocking TCP Echo Client
//
// Đọc từng dòng từ stdin, gửi tới server, chờ nhận lại ĐÚNG số byte
// đã gửi rồi in ra màn hình. Mọi lời gọi đều chặn (blocking).
//
// Dùng: ./echo_client [host] [port]      (mặc định 127.0.0.1 8080)

#include <iostream>
#include <string>
#include <vector>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_utils.hpp"

namespace {

// Phân giải host (tên miền hoặc IP) rồi connect() tới địa chỉ đầu tiên
// thành công. Trả về fd đã kết nối, hoặc -1 nếu thất bại.
int connect_to(const char* host, const char* port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;      // IPv4 hoặc IPv6
    hints.ai_socktype = SOCK_STREAM;  // TCP

    addrinfo* result = nullptr;
    int rc = getaddrinfo(host, port, &hints, &result);
    if (rc != 0) {
        std::cerr << "getaddrinfo: " << gai_strerror(rc) << '\n';
        return -1;
    }

    int fd = -1;
    for (addrinfo* ai = result; ai != nullptr; ai = ai->ai_next) {
        // 1. socket()
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd == -1) {
            continue;
        }

        // 2. connect(): kernel gửi SYN và chặn tới khi bắt tay 3 bước xong
        //    (hoặc bị từ chối: ECONNREFUSED, hết thời gian: ETIMEDOUT).
        int c;
        do {
            c = connect(fd, ai->ai_addr, ai->ai_addrlen);
        } while (c == -1 && errno == EINTR);
        // Ghi chú: connect() bị EINTR thì kết nối vẫn tiếp tục ở nền; với
        // client đơn giản này ta thử lại, trường hợp xấu nhất nhận EISCONN.

        if (c == 0 || errno == EISCONN) {
            break;
        }

        std::cerr << net::errno_message("connect") << '\n';
        close(fd);
        fd = -1;
    }

    freeaddrinfo(result);
    return fd;
}

}  // namespace

int main(int argc, char* argv[]) {
    const char* host = (argc > 1) ? argv[1] : "127.0.0.1";
    const char* port_text = (argc > 2) ? argv[2] : "8080";

    std::uint16_t port = 0;
    if (argc > 3 || !net::parse_port(port_text, port)) {
        std::cerr << "Usage: " << argv[0] << " [host] [port 1-65535]\n";
        return EXIT_FAILURE;
    }

    // Server đóng kết nối mà ta vẫn gửi -> send() trả EPIPE thay vì chết vì SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);

    int fd = connect_to(host, port_text);
    if (fd == -1) {
        std::cerr << "Cannot connect to " << host << ':' << port << '\n';
        return EXIT_FAILURE;
    }
    std::cerr << "Connected to " << host << ':' << port
              << ". Type text, Ctrl+D to quit.\n";

    int status = EXIT_SUCCESS;
    std::string line;
    std::vector<char> reply;

    while (std::getline(std::cin, line)) {
        line.push_back('\n');

        // 3. send(): lặp tới khi gửi đủ (partial send)
        if (!net::send_all(fd, line.data(), line.size())) {
            std::cerr << net::errno_message("send") << '\n';
            status = EXIT_FAILURE;
            break;
        }

        // 4. recv(): TCP là luồng byte, một lần recv() có thể nhận thiếu
        //    -> lặp tới khi nhận đủ đúng số byte đã gửi.
        reply.resize(line.size());
        if (!net::recv_exact(fd, reply.data(), reply.size())) {
            std::cerr << net::errno_message("recv") << '\n';
            status = EXIT_FAILURE;
            break;
        }

        std::cout.write(reply.data(), static_cast<std::streamsize>(reply.size()));
        std::cout.flush();
    }

    // 5. close(): gửi FIN, kết thúc kết nối (phía client sẽ vào TIME_WAIT)
    close(fd);
    return status;
}
