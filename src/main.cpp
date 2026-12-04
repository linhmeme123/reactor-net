// ReactorNet – Milestone 1: Blocking TCP Echo Server
//
// Mô hình: một luồng, socket chặn (blocking). Server phục vụ TUẦN TỰ
// từng client: trong lúc đang ở handle_client(), nó không gọi accept()
// nên client thứ hai phải chờ trong hàng đợi listen (backlog).
//
// Dùng: ./reactor-net [port]     (mặc định 8080)

#include <iostream>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdlib>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_utils.hpp"

namespace {

constexpr std::uint16_t DEFAULT_PORT = 8080;
constexpr int BUFFER_SIZE = 4096;

// Cờ dừng, được đặt trong signal handler (chỉ được dùng kiểu sig_atomic_t).
volatile std::sig_atomic_t g_stop = 0;

void on_signal(int) { g_stop = 1; }

// Cài handler cho SIGINT/SIGTERM KHÔNG có SA_RESTART: khi Ctrl+C,
// accept()/recv() đang chặn sẽ trả về -1 với errno = EINTR,
// nhờ đó vòng lặp kiểm tra g_stop và thoát gọn gàng.
void install_signal_handlers() {
    struct sigaction sa {};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    // Ghi vào socket đã bị đóng sẽ sinh SIGPIPE (mặc định giết tiến trình).
    // Bỏ qua để send() trả về lỗi EPIPE thay vào đó.
    std::signal(SIGPIPE, SIG_IGN);
}

std::string peer_to_string(const sockaddr_in& addr) {
    char ip[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
    return std::string(ip) + ":" + std::to_string(ntohs(addr.sin_port));
}

// Xử lý dữ liệu của một client: nhận bao nhiêu, gửi lại bấy nhiêu.
void handle_client(int client_fd, const std::string& peer) {
    char buffer[BUFFER_SIZE];
    std::size_t total = 0;

    while (!g_stop) {
        // 7a. recv() chặn cho tới khi có dữ liệu, FIN (trả 0) hoặc lỗi.
        //     Gọi recv() trực tiếp (không dùng recv_some) để khi Ctrl+C,
        //     EINTR đưa ta về đầu vòng lặp kiểm tra g_stop.
        ssize_t bytes_received = recv(client_fd, buffer, sizeof(buffer), 0);

        if (bytes_received < 0 && errno == EINTR) {
            continue;
        }

        if (bytes_received == 0) {
            std::cout << "[" << peer << "] Client disconnected ("
                      << total << " bytes echoed)\n";
            break;
        }

        if (bytes_received < 0) {
            std::cerr << "[" << peer << "] "
                      << net::errno_message("recv") << '\n';
            break;
        }

        std::cout << "[" << peer << "] Received "
                  << bytes_received << " bytes\n";

        // 7b. send() có thể chỉ gửi một phần -> send_all() lặp tới khi đủ
        if (!net::send_all(client_fd, buffer,
                           static_cast<std::size_t>(bytes_received))) {
            std::cerr << "[" << peer << "] "
                      << net::errno_message("send") << '\n';
            break;
        }
        total += static_cast<std::size_t>(bytes_received);
    }

    // 8a. Đóng socket của client (gửi FIN)
    close(client_fd);
}

}  // namespace

int main(int argc, char* argv[]) {
    std::uint16_t port = DEFAULT_PORT;
    if (argc > 1 && !net::parse_port(argv[1], port)) {
        std::cerr << "Usage: " << argv[0] << " [port 1-65535]\n";
        return EXIT_FAILURE;
    }

    // Đẩy log ra ngay (kể cả khi stdout là file/pipe, ví dụ docker logs)
    std::cout.setf(std::ios::unitbuf);

    install_signal_handlers();

    // 1. Create socket (IPv4, TCP)
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        std::cerr << net::errno_message("socket") << '\n';
        return EXIT_FAILURE;
    }

    // 2. SO_REUSEADDR: cho phép bind lại cổng ngay cả khi còn kết nối
    //    cũ ở trạng thái TIME_WAIT (khởi động lại server không bị EADDRINUSE)
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1) {
        std::cerr << net::errno_message("setsockopt(SO_REUSEADDR)") << '\n';
        close(server_fd);
        return EXIT_FAILURE;
    }

    // 3. Configure server address: 0.0.0.0:<port>
    //    (INADDR_ANY cần thiết để Docker port publishing hoạt động)
    sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    // 4. Bind
    if (bind(server_fd, reinterpret_cast<sockaddr*>(&server_addr),
             sizeof(server_addr)) == -1) {
        std::cerr << net::errno_message("bind") << '\n';
        close(server_fd);
        return EXIT_FAILURE;
    }

    // 5. Listen: chuyển socket sang trạng thái LISTEN.
    //    Kernel tự hoàn tất bắt tay 3 bước và xếp kết nối vào hàng đợi.
    if (listen(server_fd, SOMAXCONN) == -1) {
        std::cerr << net::errno_message("listen") << '\n';
        close(server_fd);
        return EXIT_FAILURE;
    }

    std::cout << "ReactorNet listening on 0.0.0.0:" << port << '\n';

    // 6. Accept connections (tuần tự, từng client một)
    while (!g_stop) {
        std::cout << "Waiting for client...\n";

        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd,
                               reinterpret_cast<sockaddr*>(&client_addr),
                               &client_len);

        if (client_fd == -1) {
            if (errno == EINTR) {
                continue;  // bị tín hiệu ngắt; vòng lặp sẽ kiểm tra g_stop
            }
            // Lỗi tạm thời (client hủy kết nối trước khi accept, hết fd...):
            // ghi log rồi tiếp tục phục vụ, không dừng cả server.
            int err = errno;  // lưu lại trước khi in log
            std::cerr << net::errno_message("accept") << '\n';
            if (err == ECONNABORTED || err == EMFILE || err == ENFILE ||
                err == ENOBUFS || err == ENOMEM || err == EPROTO) {
                continue;
            }
            break;
        }

        std::string peer = peer_to_string(client_addr);
        std::cout << "Client connected: " << peer
                  << " (fd " << client_fd << ")\n";

        // 7. Receive and echo data – chặn tại đây cho tới khi client đóng
        handle_client(client_fd, peer);
    }

    // 8. Release listening socket
    close(server_fd);
    std::cout << "Server stopped\n";
    return EXIT_SUCCESS;
}
