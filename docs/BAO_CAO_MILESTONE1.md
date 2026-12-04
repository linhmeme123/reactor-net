# Báo cáo Milestone 1 – Blocking TCP Server

- **Dự án:** ReactorNet (VCS DevCore – Network track)
- **Ngày thực hiện:** 04/12/2026
- **Ngôn ngữ:** C++17 (giữ theo mã nguồn `src/main.cpp` đã có sẵn)
- **Môi trường kiểm thử:** container Ubuntu 24.04.5 LTS, GCC 13.3.0, CMake 3.28.3, Linux 6.18
- **Kết quả tổng:** build không cảnh báo (`-Wall -Wextra -Wpedantic`), kiểm thử tích hợp **8/8 PASS**

> Ghi chú: Kết quả do trợ lý AI thực hiện và tự kiểm chứng bằng cách chạy thật;
> cần giáo viên/người học xem lại trước khi nộp.

## 1. Đối chiếu checklist

| Hạng mục | Trạng thái | Bằng chứng |
|---|---|---|
| Kiểm tra/cài Docker | ✅ | `docker build` thành công, `docker compose up` chạy được |
| Khởi tạo Git repo | ✅ | 11 commit trên nhánh `main` (mục 2) |
| Cấu trúc thư mục | ✅ | `src/ include/ client/ tests/ scripts/ docs/ benchmark/` |
| Dockerfile Ubuntu | ✅ | Dockerfile sẵn có (Ubuntu 24.04), bổ sung compose + .dockerignore |
| Build & run container | ✅ | Mục 3.1 |
| Kiểm tra GCC/CMake/Linux | ✅ | Mục 3.1 |
| Bắt tay 3 bước | ✅ | `docs/01-tcp-three-way-handshake.md` + tcpdump thật |
| 8 syscall socket | ✅ | `docs/02-socket-syscalls.md` |
| Blocking echo server | ✅ | `src/main.cpp`, `src/net_utils.cpp` |
| Test bằng netcat | ✅ | Test 1, 3, 4 |
| *Bổ sung:* client blocking | ✅ | `client/echo_client.cpp`, test 2 |
| *Bổ sung:* xử lý lỗi (errno, EINTR, partial I/O) | ✅ | `net_utils`, test 3 (8 MiB) |
| *Bổ sung:* SO_REUSEADDR | ✅ | Test 8, `docs/03-...` (thí nghiệm có/không có) |
| *Bổ sung:* CMake + script | ✅ | `CMakeLists.txt`, `scripts/*.sh`, `ctest` |
| *Bổ sung:* port publishing, compose, .dockerignore | ✅ | Mục 3.4 |
| *Bổ sung:* .gitignore, README | ✅ | `README.md` |
| *Bổ sung:* tcpdump, `ss -tlnp` | ✅ | Mục 3.3, docs 01, 04 |
| *Bổ sung:* hạn chế 1 client/lần | ✅ | Test 4–6, `docs/04-...` |

## 2. Các bước và commit

| # | Commit | Nội dung | Kiểm chứng |
|---|---|---|---|
| 1 | `7387357` chore: initial project skeleton | Nhập **nguyên văn** công việc sẵn có: Dockerfile, README, .gitignore, `src/main.cpp`, các thư mục | – |
| 2 | `709eee0` build: add docker-compose.yml and .dockerignore | Compose: mount `/workspace`, publish `127.0.0.1:8080`, cấp `NET_ADMIN/NET_RAW` cho tcpdump; mở rộng .gitignore | Image build OK; có nc, tcpdump, ss |
| 3 | `3c49b35` build: add CMakeLists.txt and build/run scripts | CMake C++17, cờ cảnh báo; `build.sh`, `run_server.sh` | Build OK |
| 4 | `1a0f31d` feat(server): harden … error handling | Tách `send_all` ra `net_utils`; thêm `recv_exact`, `parse_port`, `errno_message`; tham số cổng; log địa chỉ client; SIGINT/SIGTERM không `SA_RESTART`; bỏ qua SIGPIPE; `accept()` gặp lỗi tạm thời thì tiếp tục | Echo qua nc; cổng 70000 bị từ chối; bind trùng → `EADDRINUSE`; Ctrl+C thoát mã 0 |
| 5 | `6386fbe` feat(client): add blocking TCP echo client | `getaddrinfo` + `connect`, `send_all` rồi `recv_exact` từng dòng | Echo 2 dòng; `localhost` OK; cổng đóng → `ECONNREFUSED`, mã 1 |
| 6 | `adce644` fix(server): let Ctrl+C stop … | Sửa lỗi phát hiện khi test: Ctrl+C bị bỏ qua khi đang có client vì `EINTR` bị thử lại bên trong | Test 7 |
| 7 | `d423427` test: add echo integration tests | `tests/test_echo.sh` + đăng ký `ctest` | 8/8 PASS |
| 8 | `a568fbf` fix(server): flush log output immediately | Phát hiện khi chạy trong Docker: log bị đệm khi stdout là file | Dòng "listening" hiện ngay |
| 9 | `844745d` docs: add theory notes … | 4 tài liệu lý thuyết kèm số liệu thật | – |
| 10 | `1d72a62` docs: expand README … | Hướng dẫn build/run/test/quan sát, giữ phần Docker gốc | – |
| 11 | (commit này) docs: add Milestone 1 report | Báo cáo này | – |

Thay đổi tổng so với commit gốc: 20 tệp, +879/−99 dòng (trước báo cáo).

## 3. Kết quả kiểm chứng

### 3.1 Môi trường container

```
PRETTY_NAME="Ubuntu 24.04.5 LTS"
gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
cmake version 3.28.3
Linux 6.18.44
/usr/bin/nc  /usr/bin/tcpdump  /usr/bin/ss
```

### 3.2 Kiểm thử tích hợp (`ctest` trong container)

```
  PASS  nc echo
  PASS  echo_client multi-line
  PASS  8 MiB binary echo is byte-exact
  PASS  client B gets no reply while A is connected
  PASS  client B served after A disconnects
  PASS  client A echo
  PASS  SIGINT with a connected client -> clean exit (status 0)
  PASS  immediate restart on the same port (no EADDRINUSE)
Result: 8 passed, 0 failed
100% tests passed, 0 tests failed out of 1
```

### 3.3 `ss -tlnp` khi server chạy

```
State  Recv-Q Send-Q Local Address:Port Peer Address:Port Process
LISTEN 0      4096         0.0.0.0:8080      0.0.0.0:*    users:(("reactor-net",pid=125,fd=3))
```

tcpdump của một phiên echo (bắt tay 3 bước → dữ liệu → đóng) được phân tích
từng dòng trong `docs/01-tcp-three-way-handshake.md`.

### 3.4 Docker port publishing (từ máy host vào container)

```
$ printf 'qua Docker port publishing\n' | nc -N 127.0.0.1 8080
qua Docker port publishing
$ printf 'client tu host\n' | ./build/echo_client 127.0.0.1 8080
client tu host
```

### 3.5 TIME_WAIT và SO_REUSEADDR

```
$ ss -tan state time-wait '( sport = :8080 )'
0      0          127.0.0.1:8080    127.0.0.1:33454
bind WITHOUT SO_REUSEADDR: Address already in use
reactor-net WITH SO_REUSEADDR: ReactorNet listening on 0.0.0.0:8080
```

### 3.6 Hạn chế blocking server (2 client)

`ss` cho thấy client B đã bắt tay xong, nằm trong accept queue (`Recv-Q = 1`
ở dòng LISTEN) và dữ liệu `"B\n"` nằm trong bộ đệm kernel, nhưng chưa được
`accept()` cho tới khi A đóng. Chi tiết: `docs/04-blocking-server-limitation.md`.

## 4. Lỗi phát hiện và đã sửa trong quá trình làm

1. Ctrl+C không dừng server khi đang có client (commit 6).
2. Log server bị đệm khi chạy nền/trong Docker (commit 8).
3. Script test ban đầu bị treo do tiến trình con kế thừa đầu ghi của FIFO;
   đã sửa trước khi commit test (`3>&-`, `nc -N`).

## 5. Ghi chú và hạn chế

- Mã nguồn là **C++17** (theo file `main.cpp` có sẵn), dùng trực tiếp API socket
  POSIX của C. Nếu yêu cầu bắt buộc C thuần: **CHỜ XÁC NHẬN**.
- Chỉ hỗ trợ IPv4 ở server (client hỗ trợ cả IPv6 qua `getaddrinfo`).
- Server phục vụ tuần tự từng client – đúng mục tiêu Milestone 1; Milestone sau
  chuyển sang non-blocking + `epoll` (Reactor).
- Thư mục `benchmark/` để trống cho các milestone sau.

## 6. Hướng dẫn tự kiểm tra lại

```bash
docker compose up -d --build
docker compose exec dev bash
./scripts/build.sh
ctest --test-dir build --output-on-failure
```
