# ReactorNet

Dự án xây dựng TCP server bằng C++ trên Linux.

## Cấu trúc thư mục

```
.
├── src/main.cpp            # Blocking echo server (8 bước socket)
├── src/reactor_main.cpp    # Đọc tham số, cài signal handler, chạy ReactorServer
├── src/reactor_server.cpp  # Socket lắng nghe, epoll, quản lý các client
├── src/connection.cpp      # Buffer, ghép frame, đọc/ghi của một client
├── src/net_utils.cpp       # send_all, recv_exact, parse_port, errno_message
├── src/message_handler.cpp # Xử lý PING, ECHO, UPPERCASE
├── src/protocol.cpp        # Encode, decode, kiểm tra frame
├── include/reactor_server.hpp
├── include/connection.hpp
├── include/net_utils.hpp
├── include/protocol.hpp    # khai báo cấu trúc và kiểu message
├── include/message_handler.hpp # API xử lý request, độc lập socket/epoll
├── client/echo_client.cpp  # Blocking echo client
├── client/protocol_client.cpp # Client C++ dùng protocol Milestone 3
├── tests/test_echo.sh      # Kiểm thử tích hợp (chạy qua ctest)
├── tests/test_reactor.py   # Protocol trên server epoll: nhiều client, pipeline, shutdown
├── tests/test_protocol.cpp # Codec
├── tests/test_message_handler.cpp # Logic request/response
├── tests/test_connection_protocol.cpp # Ghép frame và partial I/O qua socketpair
├── tests/test_protocol_client.py # Client C++ với TCP peer kiểm soát được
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

Kết quả: `build/reactor-net` (blocking echo server), `build/reactor-net-epoll`
(protocol server), `build/echo_client` (raw echo client) và
`build/protocol_client` (protocol client C++).

## 3. Chạy

```bash
./scripts/run_server.sh             # cổng mặc định 8080; hoặc ./build/reactor-net 9000
./scripts/run_client.sh             # 127.0.0.1 8080; hoặc ./build/echo_client <host> <port>
```

Kiểm tra blocking server Milestone 1 bằng netcat:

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
| `include/connection.hpp`, `src/connection.cpp` | Giữ FD, input/output buffer và offset đã gửi; thực hiện `recv()`/`send()` và ghép frame cho từng client |

`ReactorServer` tìm `Connection` theo file descriptor. Khi chưa có dữ liệu
chờ gửi, server theo dõi `EPOLLIN` và gọi `connection.handle_read()`.
Khi buffer có dữ liệu, server chuyển sang `EPOLLOUT` và gọi
`connection.handle_write()` tới khi gửi hết, rồi xử lý frame đã tích lũy tiếp theo
hoặc quay lại `EPOLLIN`.
`Connection` không thao tác với epoll hay đóng socket; việc đó do `ReactorServer`
quản lý. Destructor của server cũng dọn tài nguyên nếu đối tượng kết thúc.

## 7. Milestone 3: Protocol và Message Handler

Server epoll hiện dùng binary protocol với header 8 byte và payload tối đa
65536 byte. Dùng `protocol_client` để tạo đúng frame; gõ raw text qua `nc`
không tạo được một request hợp lệ cho server này.

Trong terminal server (bên trong container Linux):

```bash
./scripts/build.sh
./build/reactor-net-epoll 8080
```

Trong terminal client, cũng bên trong container:

```bash
./build/protocol_client 127.0.0.1 8080
```

Gõ từng lệnh rồi Enter:

```text
PING
ECHO hello reactor
UPPERCASE Mixed Case
QUIT
```

Kết quả phản hồi:

```text
PONG
ECHO hello reactor
UPPERCASE MIXED CASE
```

Client hỗ trợ `HELP`, tên lệnh không phân biệt hoa/thường, `Ctrl+D` để thoát,
và nhiều request liên tiếp trên cùng một kết nối. Phần sau dấu cách đầu tiên
của `ECHO`/`UPPERCASE` là payload; ký tự xuống dòng kết thúc lệnh không nằm
trong payload. `UPPERCASE` chỉ chuyển chữ ASCII `a-z`.

Chạy nhanh bằng stdin:

```bash
printf 'PING\nECHO hello reactor\nUPPERCASE Mixed Case\nQUIT\n' | ./build/protocol_client 127.0.0.1 8080
```

Chạy toàn bộ kiểm thử hoặc chỉ các phần Milestone 3:

```bash
ctest --test-dir build --output-on-failure
ctest --test-dir build -R 'protocol|message_handler|reactor_integration' --output-on-failure
```

Bộ kiểm thử gồm codec, Message Handler, Connection qua socketpair, client C++
với TCP peer kiểm soát được và tích hợp server epoll thật. CTest vẫn giữ bài
kiểm tra blocking server Milestone 1. Các test tự chọn cổng riêng, không dùng
cổng server bạn đang mở để thử thủ công.

Đặc tả wire format, kiến trúc, kết quả kiểm chứng và giới hạn hiện tại nằm
trong [Báo cáo Milestone 3](docs/BAO_CAO_MILESTONE3.md).
