# 04 – Hạn chế của blocking server: mỗi lúc chỉ phục vụ một client

## Nguyên nhân

`src/main.cpp` chạy một luồng duy nhất:

```
while (true) {
    client_fd = accept(...);   // chặn tới khi có kết nối
    handle_client(client_fd);  // chặn ở recv() tới khi client này đóng
}
```

Trong khi đang ở `handle_client()` của client A, server không quay lại gọi
`accept()`. Client B vẫn **kết nối thành công** (kernel đã bắt tay xong và đặt
B vào accept queue), dữ liệu của B được kernel nhận vào bộ đệm, nhưng B **không
nhận được echo** cho tới khi A ngắt kết nối.

## Demo bằng hai netcat

```bash
./build/reactor-net                 # terminal 1
nc 127.0.0.1 8080                   # terminal 2 (A): gõ gì cũng được echo
nc 127.0.0.1 8080                   # terminal 3 (B): gõ 'B' – không có phản hồi
# Đóng A (Ctrl+C ở terminal 2) → B lập tức nhận lại 'B'
```

## Bằng chứng từ `ss` (A đang kết nối, B đang chờ)

```
State      Recv-Q Send-Q Local Address:Port  Peer Address:Port Process
LISTEN     1      4096         0.0.0.0:8080       0.0.0.0:*     reactor-net fd=3
ESTAB      0      0          127.0.0.1:8080     127.0.0.1:47588 reactor-net fd=4   ← A
CLOSE-WAIT 3      0          127.0.0.1:8080     127.0.0.1:47602                     ← B
```

- Dòng `LISTEN` có `Recv-Q = 1`: một kết nối (B) đã bắt tay xong, đang nằm trong
  accept queue chờ `accept()`. `Send-Q = 4096` là kích thước tối đa của hàng đợi
  (backlog = `SOMAXCONN`).
- Kết nối của B **chưa thuộc tiến trình nào** (cột Process trống) và có
  `Recv-Q = 3`: 3 byte `"B\n"` đã nằm trong bộ đệm kernel. (B dùng `nc -N` nên đã
  gửi FIN, vì vậy trạng thái là CLOSE-WAIT.)

Test số 4 trong `tests/test_echo.sh` kiểm chứng tự động: B không nhận được gì
trong 1,5 giây khi A còn kết nối, và nhận đúng `B` ngay sau khi A đóng.

## Hướng giải quyết (các milestone sau)

| Cách | Ý tưởng | Nhược điểm |
|---|---|---|
| Process/thread per client | `fork()` hoặc tạo thread cho mỗi kết nối | Tốn bộ nhớ, chuyển ngữ cảnh khi nhiều client |
| I/O multiplexing (`select`/`poll`/`epoll`) + non-blocking socket | Một luồng theo dõi nhiều fd, chỉ xử lý fd đã sẵn sàng | Phức tạp hơn: phải quản lý bộ đệm, trạng thái từng kết nối |

Mô hình thứ hai chính là **Reactor pattern**, mục tiêu của dự án ReactorNet.
