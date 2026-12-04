# 01 – Bắt tay 3 bước (TCP three-way handshake) và đóng kết nối

## 1. Thiết lập kết nối

```
Client (connect)                         Server (đã listen)
   |  ---- SYN, seq = x ------------------>  |   SYN_SENT  → (SYN_RECV ở server)
   |  <--- SYN+ACK, seq = y, ack = x+1 ----  |
   |  ---- ACK, ack = y+1 ---------------->  |   ESTABLISHED ở cả hai phía
```

- `x`, `y` là số thứ tự khởi đầu (ISN) do mỗi bên chọn ngẫu nhiên.
- SYN và FIN mỗi cái "tiêu tốn" 1 số thứ tự, vì vậy ACK luôn là `ISN + 1`.
- **Kernel tự thực hiện bắt tay**, không phải `accept()`. Sau khi bắt tay
  xong, kết nối nằm trong *accept queue* của socket đang `listen()`;
  `accept()` chỉ lấy một kết nối đã sẵn sàng ra khỏi hàng đợi đó.
- Phía client, `connect()` gửi SYN và chặn tới khi nhận SYN+ACK (thành công),
  RST (`ECONNREFUSED`) hoặc hết thời gian (`ETIMEDOUT`).

## 2. Bằng chứng thực tế (tcpdump trong container)

Lệnh: `tcpdump -i lo -nn -S 'tcp port 8080'`, client: `printf 'hi\n' | nc -N 127.0.0.1 8080`
(`-S` in số thứ tự tuyệt đối). Rút gọn từ kết quả chạy thật:

```
1  44294 > 8080: Flags [S],  seq 1465695042
2  8080 > 44294: Flags [S.], seq 3790858683, ack 1465695043
3  44294 > 8080: Flags [.],  ack 3790858684
4  44294 > 8080: Flags [P.], seq 1465695043:1465695046, length 3   "hi\n"
5  8080 > 44294: Flags [.],  ack 1465695046
6  44294 > 8080: Flags [F.], seq 1465695046                       client FIN
7  8080 > 44294: Flags [P.], seq 3790858684:3790858687, length 3   echo "hi\n"
8  44294 > 8080: Flags [.],  ack 3790858687
9  8080 > 44294: Flags [F.], seq 3790858687                       server FIN
10 44294 > 8080: Flags [.],  ack 3790858688
```

Đọc kết quả:

| Dòng | Ý nghĩa |
|---|---|
| 1–3 | Bắt tay 3 bước: `ack = 1465695042 + 1`, `ack = 3790858683 + 1` |
| 4–5 | Client gửi 3 byte, server ACK |
| 6 | `nc -N` gọi `shutdown(SHUT_WR)` sau khi hết stdin → gửi FIN (*half-close*) |
| 7–8 | Server **vẫn gửi được** dữ liệu echo sau khi client đã FIN (half-close: chỉ chiều client→server đóng) |
| 9–10 | Server `recv()` trả 0 → `close()` → FIN; client ACK |

Ký hiệu cờ của tcpdump: `S` = SYN, `.` = ACK, `P` = PUSH, `F` = FIN, `R` = RST.
(tcpdump ghi "HTTP" ở cuối dòng chỉ vì cổng 8080 thường dùng cho HTTP.)

## 3. Đóng kết nối (4 bước) và các trạng thái

```
Bên đóng trước (active close)          Bên còn lại (passive close)
   FIN  ------------------------------>   CLOSE_WAIT  (recv() trả 0)
   FIN_WAIT_1 → FIN_WAIT_2  <--- ACK
                            <--- FIN ---  LAST_ACK    (ứng dụng gọi close())
   TIME_WAIT  ------------- ACK ------>   CLOSED
   (chờ 2*MSL rồi CLOSED)
```

Bên nào gọi `close()` trước sẽ vào `TIME_WAIT` – xem
[03-time-wait-so-reuseaddr.md](03-time-wait-so-reuseaddr.md).

## 4. Tự kiểm chứng

```bash
docker compose exec dev bash
tcpdump -i lo -nn -S 'tcp port 8080'        # terminal 1
./build/reactor-net                          # terminal 2
printf 'hi\n' | nc -N 127.0.0.1 8080         # terminal 3
```
