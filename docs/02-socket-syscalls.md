# 02 – 8 system call socket cơ bản

| # | Syscall | Phía | Vai trò | Lỗi hay gặp |
|---|---|---|---|---|
| 1 | `socket(AF_INET, SOCK_STREAM, 0)` | cả hai | Tạo endpoint, trả về file descriptor | `EMFILE` (hết fd) |
| 2 | `bind(fd, addr, len)` | server | Gắn socket vào địa chỉ IP:cổng | `EADDRINUSE`, `EACCES` (cổng < 1024) |
| 3 | `listen(fd, backlog)` | server | Chuyển sang trạng thái LISTEN; kernel bắt đầu nhận SYN | |
| 4 | `accept(fd, addr, len)` | server | Lấy 1 kết nối đã bắt tay xong khỏi accept queue; trả về **fd mới** cho kết nối đó | `EINTR`, `ECONNABORTED`, `EMFILE` |
| 5 | `connect(fd, addr, len)` | client | Gửi SYN, chặn tới khi bắt tay xong | `ECONNREFUSED`, `ETIMEDOUT`, `EINTR` |
| 6 | `send()` / `write()` | cả hai | Chép dữ liệu vào bộ đệm gửi của kernel | `EPIPE`, `ECONNRESET`, `EINTR` |
| 7 | `recv()` / `read()` | cả hai | Lấy dữ liệu từ bộ đệm nhận | trả **0** = bên kia đã đóng; `EINTR` |
| 8 | `close(fd)` | cả hai | Giải phóng fd; khi là tham chiếu cuối cùng, kernel gửi FIN | |

## Trình tự trong dự án

```
Server (src/main.cpp)                    Client (client/echo_client.cpp)
socket → setsockopt(SO_REUSEADDR)        getaddrinfo
bind  → listen                           socket
loop: accept  ◄──── bắt tay 3 bước ────  connect
      recv  ◄────────── dữ liệu ───────  send   (send_all)
      send  ─────────── echo ─────────►  recv   (recv_exact)
      recv = 0 ◄──────── FIN ──────────  close
      close
```

Server có **hai loại socket**: socket lắng nghe (`server_fd`, chỉ dùng để
`accept`) và socket kết nối (`client_fd`, mỗi client một cái, dùng để
`recv/send`).

## Những điểm dễ sai và cách dự án xử lý

1. **Gửi/nhận một phần (partial I/O).** `send()` có thể chỉ chép được một phần
   dữ liệu vào bộ đệm; `recv()` có thể trả ít hơn số byte đã gửi vì TCP là
   *luồng byte*, không giữ ranh giới thông điệp. → `net::send_all()` và
   `net::recv_exact()` lặp tới khi đủ (`src/net_utils.cpp`). Test 8 MiB trong
   `tests/test_echo.sh` kiểm chứng điều này.
2. **`EINTR`.** Lời gọi chặn bị tín hiệu ngắt trả về -1 với `errno = EINTR`;
   đây không phải lỗi thật, cần gọi lại. Server cố ý *không* dùng `SA_RESTART`
   để Ctrl+C làm `accept()/recv()` trả `EINTR` và server thoát gọn.
3. **`recv()` trả 0** nghĩa là bên kia đã gửi FIN, không phải lỗi.
4. **`SIGPIPE`.** Ghi vào kết nối đã bị đóng sinh tín hiệu SIGPIPE, mặc định
   giết tiến trình. Dự án dùng `MSG_NOSIGNAL` (Linux) và `signal(SIGPIPE, SIG_IGN)`
   để nhận lỗi `EPIPE` thay thế.
5. **Luôn in `errno`** (`net::errno_message`) để biết lỗi gì, và lưu `errno`
   ngay sau lời gọi lỗi trước khi gọi hàm khác.
6. **Thứ tự byte mạng.** Cổng và địa chỉ phải đổi sang big-endian bằng
   `htons()/htonl()`; đọc ra bằng `ntohs()` và `inet_ntop()`.
7. **`send` vs `write`:** với socket, `write(fd, buf, n)` tương đương
   `send(fd, buf, n, 0)`; `send` cho phép thêm cờ như `MSG_NOSIGNAL`.
   Tương tự `read` và `recv`.
8. **`close()` khi còn dữ liệu chưa đọc** trong bộ đệm nhận: Linux gửi RST thay
   vì FIN, bên kia có thể nhận `ECONNRESET`.

Tài liệu tham khảo: `man 2 socket`, `man 2 bind`, `man 2 listen`, `man 2 accept`,
`man 2 connect`, `man 2 send`, `man 2 recv`, `man 2 close`, `man 7 tcp`, `man 7 socket`.
