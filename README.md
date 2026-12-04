# ReactorNet

Dự án xây dựng TCP server bằng C++ trên Linux, đi từ blocking server tới
mô hình **Reactor** (I/O multiplexing với `epoll`).

**Trạng thái: Milestone 1 – Blocking TCP Echo Server** ✅

## Cấu trúc thư mục

```
.
├── src/main.cpp            # Blocking echo server (8 bước socket)
├── src/net_utils.cpp       # send_all, recv_exact, parse_port, errno_message
├── include/net_utils.hpp
├── client/echo_client.cpp  # Blocking echo client
├── tests/test_echo.sh      # Kiểm thử tích hợp (chạy qua ctest)
├── scripts/                # build.sh, run_server.sh, run_client.sh
├── docs/                   # Ghi chú lý thuyết + bằng chứng ss/tcpdump
├── benchmark/              # (các milestone sau)
├── Dockerfile              # Ubuntu 24.04 + build-essential, cmake, gdb, nc, tcpdump, ss
├── docker-compose.yml
└── CMakeLists.txt
```

## 1. Lệnh chạy để vào terminal bên trong môi trường Ubuntu

Cách 1 – Docker Compose (khuyên dùng):

```bash
docker compose up -d --build
docker compose exec dev bash        # vào shell trong container, thư mục /workspace
docker compose down                 # khi xong việc
```

Cách 2 – Docker thuần:

```bash
docker build -t reactornet-dev .
docker run -it \
  --name reactornet-dev \
  -p 127.0.0.1:8080:8080 \
  --cap-add NET_ADMIN --cap-add NET_RAW \
  -v "$PWD":/workspace \
  reactornet-dev
```

Cổng 8080 của container được publish ra `127.0.0.1:8080` trên máy host.

## 2. Build (trong container)

```bash
./scripts/build.sh            # hoặc: cmake -S . -B build && cmake --build build
```

Kết quả: `build/reactor-net` (server) và `build/echo_client` (client).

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

## 6. Hạn chế đã biết

Server **chặn** và **một luồng**: chỉ phục vụ một client tại một thời điểm.
Client thứ hai kết nối được nhưng không nhận echo cho tới khi client đầu
ngắt kết nối. Xem [docs/04-blocking-server-limitation.md](docs/04-blocking-server-limitation.md).

## Tài liệu

- [01 – Bắt tay 3 bước và đóng kết nối](docs/01-tcp-three-way-handshake.md)
- [02 – 8 system call socket](docs/02-socket-syscalls.md)
- [03 – TIME_WAIT và SO_REUSEADDR](docs/03-time-wait-so-reuseaddr.md)
- [04 – Hạn chế của blocking server](docs/04-blocking-server-limitation.md)
