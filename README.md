# ReactorNet

Dự án xây dựng TCP server bằng C++ trên Linux.

## Cấu trúc thư mục

```
.
├── src/main.cpp            # Blocking echo server (8 bước socket)
├── src/reactor_main.cpp    # Đọc tham số, cài signal handler, chạy ReactorServer
├── src/reactor_server.cpp  # Socket lắng nghe, epoll, quản lý các client
├── src/connection.cpp      # Buffer và xử lý đọc/ghi của một client
├── src/net_utils.cpp       # send_all, recv_exact, parse_port, errno_message
├── include/message_handler.cpp # xử lý PING, ECHO, UPPERCASE 
├── include/protocol.cpp.   # encode, decode, validate message 
├── include/reactor_server.hpp
├── include/connection.hpp
├── include/net_utils.hpp
├── include/protocol.hpp    # khai báo cấu trúc và kiểu message
├── include/message_handler.hpp # Khai báo các hàm xử lý yêu cầu 
├── client/echo_client.cpp  # Blocking echo client
├── tests/test_echo.sh      # Kiểm thử tích hợp (chạy qua ctest)
├── tests/test_reactor.py   # Nhiều client, dữ liệu lớn, half-close và shutdown
├── scripts/                # build.sh, run_server.sh, run_client.sh
├── docs/                   # Ghi chú lý thuyết + bằng chứng ss/tcpdump
├── benchmark/              # (các milestone sau)
├── Dockerfile              # Ubuntu 24.04 + build-essential, cmake, gdb, nc, tcpdump, ss
├── docker-compose.yml
└── CMakeLists.txt
```

## 1. Lệnh chạy để vào terminal bên trong môi trường Ubuntu bằng terminal trên macOS 

Dừng container:
```bash
docker stop reactornet-dev
```
Mở lại container:
```bash
docker start reactornet-dev
```
Chạy trong workspace thì dùng cửa sổ vscode có workspace 

## 2. Build (trong container)

```bash
./scripts/build.sh            # hoặc: cmake -S . -B build && cmake --build build
```

Kết quả: `build/reactor-net` (blocking server), `build/reactor-net-epoll`
(non-blocking server) và `build/echo_client` (client).

## 3. Chạy

```bash
./scripts/run_server.sh             # cổng mặc định 8080; hoặc ./build/reactor-net 9000
./scripts/run_client.sh             # 127.0.0.1 8080; hoặc ./build/echo_client <host> <port>
```

Kiểm tra bằng netcat:

```bash
nc 127.0.0.1 8080                   # gõ một dòng, server gửi lại đúng dòng đó
printf 'hello\n' | nc -N 127.0.0.1 8080
```

Ctrl+C để dừng server (thoát gọn, mã thoát 0).

## 4. Kiểm thử

```bash
ctest --test-dir build --output-on-failure     # hoặc ./tests/test_echo.sh
```

| # | Nội dung |
|---|---|
| 1 | Echo qua `nc` |
| 2 | Echo qua `echo_client` (nhiều dòng) |
| 3 | 8 MiB dữ liệu nhị phân ngẫu nhiên, kết quả khớp từng byte (partial send/recv) |
| 4–6 | Hai client: B phải chờ khi A đang kết nối; B được phục vụ khi A đóng |
| 7 | Ctrl+C khi đang có client → thoát gọn |
| 8 | Khởi động lại ngay trên cùng cổng dù còn TIME_WAIT (SO_REUSEADDR) |

## 5. Quan sát bằng công cụ hệ thống

```bash
ss -tlnp                                   # socket đang LISTEN và tiến trình sở hữu
ss -tanp '( sport = :8080 )'               # các kết nối tới server
tcpdump -i lo -nn -S 'tcp port 8080'       # xem bắt tay 3 bước, dữ liệu, FIN
```

## 6. Milestone 2: tách main thành ReactorServer và Connection

| File | Trách nhiệm |
|---|---|
| `src/reactor_main.cpp` | Đọc cổng, cài signal handler, tạo server và gọi `run(g_stop)` |
| `include/reactor_server.hpp`, `src/reactor_server.cpp` | Sở hữu socket lắng nghe, epoll descriptor và map các client; nhận kết nối, phân phối sự kiện, đóng socket |
| `include/connection.hpp`, `src/connection.cpp` | Giữ buffer, số byte cần gửi và offset đã gửi; thực hiện `recv()`/`send()` cho từng client |

`ReactorServer` tìm `Connection` theo file descriptor. Khi chưa có dữ liệu
chờ gửi, server theo dõi `EPOLLIN` và gọi `connection.handle_read(fd)`.
Khi buffer có dữ liệu, server chuyển sang `EPOLLOUT` và gọi
`connection.handle_write(fd)` tới khi gửi hết, rồi quay lại `EPOLLIN`.
`Connection` không thao tác với epoll hay đóng socket; việc đó do `ReactorServer`
quản lý. Destructor của server cũng dọn tài nguyên nếu đối tượng kết thúc.
