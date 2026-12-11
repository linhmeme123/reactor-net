# ReactorNet

Dự án xây dựng TCP server bằng C++ trên Linux.

## Cấu trúc thư mục

```
.
├── src/main.cpp            # Server mặc định: đọc tham số, cài signal handler, chạy ReactorServer
├── src/reactor_server.cpp  # Socket lắng nghe, epoll, ThreadPool, CompletionQueue, quản lý client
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
├── tests/test_echo.sh      # Kiểm thử blocking server Milestone 1 (không còn chạy qua ctest)
├── tests/test_reactor.py   # Protocol trên server epoll: nhiều client, pipeline, shutdown
├── tests/test_protocol.cpp # Codec
├── tests/test_message_handler.cpp # Logic request/response
├── tests/test_connection_protocol.cpp # Ghép frame và partial I/O qua socketpair
├── tests/test_protocol_client.py # Client C++ với TCP peer kiểm soát được
├── scripts/                # build.sh, run_server.sh, run_client.sh
├── docs/                   # Ghi chú lý thuyết + bằng chứng ss/tcpdump
├── benchmark/              # benchmark client, profiles và reports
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

Kết quả: `build/reactor-net` (server mặc định: đa luồng + non-blocking, dùng
binary protocol), `build/protocol_client` (protocol client C++) và
`build/echo_client` (raw echo client của Milestone 1).

## 3. Chạy

```bash
./scripts/run_server.sh             # cổng mặc định 8080; hoặc ./build/reactor-net 9000
./scripts/run_client.sh             # 127.0.0.1 8080; hoặc ./build/protocol_client <host> <port>
```

Server dùng binary protocol (mục 7), nên gõ raw text qua `nc` không tạo được
request hợp lệ; hãy dùng `protocol_client`.

Ctrl+C để dừng server (thoát gọn, mã thoát 0).

## 4. Kiểm thử

```bash
ctest --test-dir build --output-on-failure
```

| Test | Nội dung |
|---|---|
| `protocol_unit` | Codec: encode/decode, frame lỗi, nhiều frame liền nhau |
| `message_handler_unit` | `handle_request`: PING/ECHO/UPPERCASE, payload rỗng/tối đa, request không hỗ trợ |
| `connection_protocol_unit` | `take_request`/`set_response`, ghép frame, partial write, EOF qua socketpair |
| `thread_pool_unit`, `completion_queue_unit` | ThreadPool có giới hạn, CompletionQueue + eventfd |
| `reactor_integration` | Server thật: nhiều client, pipeline, client đọc chậm, Ctrl+C, khởi động lại cùng cổng |
| `protocol_client_integration` | Client C++ với TCP peer kiểm soát được |

## 5. Quan sát bằng công cụ hệ thống

```bash
ss -tlnp                                   # socket đang LISTEN và tiến trình sở hữu
ss -tanp '( sport = :8080 )'               # các kết nối tới server
tcpdump -i lo -nn -S 'tcp port 8080'       # xem bắt tay 3 bước, dữ liệu, FIN
```

## 6. Milestone 2: tách main thành ReactorServer và Connection

| File | Trách nhiệm |
|---|---|
| `src/main.cpp` | Đọc cổng, cài signal handler, tạo server và gọi `run(g_stop)` |
| `include/reactor_server.hpp`, `src/reactor_server.cpp` | Sở hữu socket lắng nghe, epoll descriptor và map các client; nhận kết nối, phân phối sự kiện, đóng socket |
| `include/connection.hpp`, `src/connection.cpp` | Giữ FD, input/output buffer và offset đã gửi; thực hiện `recv()`/`send()` và ghép frame cho từng client |

`ReactorServer` tìm `Connection` theo connection ID (Milestone 4); trước đó dùng file descriptor. Khi chưa có dữ liệu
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
./build/reactor-net 8080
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
với TCP peer kiểm soát được và tích hợp server thật. Các test tự chọn cổng riêng, không dùng
cổng server bạn đang mở để thử thủ công.

Đặc tả wire format, kiến trúc, kết quả kiểm chứng và giới hạn hiện tại nằm
trong [Báo cáo Milestone 3](docs/BAO_CAO_MILESTONE3.md).

## 8. Milestone 4: Đa luồng + non-blocking

Server mặc định là `build/reactor-net` (`src/main.cpp`). Luồng reactor chạy
epoll trên socket non-blocking; mỗi `Connection` có trạng thái
`READING → PROCESSING → WRITING`.

1. `handle_read()` chỉ nhận byte vào input buffer.
2. Reactor gọi `connection.take_request(message)`; khi đủ một frame, kết nối
   chuyển sang `PROCESSING` và request được đẩy vào `ThreadPool`.
3. Worker gọi `rnp::handle_request(message)` và đẩy kết quả vào
   `CompletionQueue` (đánh thức reactor qua `eventfd`).
4. Reactor gọi `connection.set_response(bytes)`, chuyển sang `WRITING` và theo
   dõi `EPOLLOUT` tới khi gửi hết, rồi quay về `READING`.

Request không hỗ trợ làm `handle_request` ném lỗi; worker trả response rỗng,
`set_response` từ chối và reactor đóng kết nối. API cũ `handle_message` đã bị bỏ.

## 9. Milestone 5: Benchmark và Performance Engineering

Milestone 4 vẫn là mặc định (`reactor-net`). Milestone 5 bổ sung ba baseline
RNP có thể so sánh công bằng:

- `reactor-net-blocking`: blocking, 1 thread, một persistent client mỗi lúc.
- `reactor-net-single`: epoll, xử lý handler ngay trên reactor thread.
- `reactor-net-epoll`: epoll + bounded thread pool + eventfd; tương đương
  executable mặc định `reactor-net`.
- `reactor-net-raw-echo`: server raw echo của Milestone 1, không đưa vào
  bảng so sánh RNP.

Trong container Linux:

```bash
cd /workspace
./scripts/milestone5.sh smoke       # build Release, CTest, benchmark pipeline
./scripts/milestone5.sh standard    # 3 repetitions, dữ liệu portfolio
./scripts/milestone5.sh extended    # tùy chọn: tới 10,000 connections, soak
./scripts/milestone5.sh reliability
./scripts/milestone5.sh sanitizers
```

Các lệnh sử dụng `build-release/`, không ghi đè `build/` Debug. Kết quả
mỗi run có thư mục riêng trong `benchmark/results/`, gồm JSON, CSV, biểu đồ
SVG và Markdown report. Để tái tạo báo cáo:

```bash
./scripts/milestone5.sh report benchmark/results/<run-id>
```

**Trạng thái:** benchmark Linux hiện còn chờ xác minh trong container;
không có số liệu throughput/P95/P99 chính thức hoặc khẳng định production
readiness. Xem [Milestone 5](docs/milestone_5.md),
[benchmark workflow](benchmark/README.md),
[methodology](docs/benchmark_methodology.md),
[validation/results](docs/benchmark_results.md) và
[performance analysis](docs/performance_analysis.md).
