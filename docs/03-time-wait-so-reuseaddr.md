# 03 – TIME_WAIT và SO_REUSEADDR

## TIME_WAIT là gì

Bên **đóng kết nối trước** (active close) sau khi gửi ACK cuối cùng sẽ giữ
kết nối ở trạng thái `TIME_WAIT` trong 2×MSL (trên Linux cố định 60 giây).
Hai lý do:

1. Nếu ACK cuối bị mất, bên kia gửi lại FIN; bên ở TIME_WAIT còn trạng thái
   để trả lời lại ACK (thay vì RST).
2. Đảm bảo các gói cũ còn lạc trên mạng của kết nối vừa đóng hết hạn, không bị
   nhầm sang một kết nối mới có cùng bộ 4 (IP nguồn, cổng nguồn, IP đích, cổng đích).

## Vì sao server cần SO_REUSEADDR

Khi server bị dừng trong lúc còn client (server đóng trước), các kết nối trên
cổng 8080 nằm ở TIME_WAIT. Nếu khởi động lại ngay, `bind()` vào cổng 8080 sẽ
thất bại với `EADDRINUSE` – trừ khi socket đặt `SO_REUSEADDR` trước `bind()`.

Trên Linux, `SO_REUSEADDR` cho phép `bind()` thành công miễn là **không có
socket nào đang LISTEN** trên đúng địa chỉ:cổng đó. Nó **không** cho phép hai
server cùng lắng nghe một cổng (đó là `SO_REUSEPORT`, ngoài phạm vi Milestone 1).

## Thí nghiệm thực tế (trong container)

1. Chạy server, kết nối một client bằng `nc` và giữ kết nối.
2. Ctrl+C server → server đóng kết nối trước → TIME_WAIT phía server:

```
$ ss -tan state time-wait '( sport = :8080 )'
Recv-Q Send-Q Local Address:Port Peer Address:Port
0      0          127.0.0.1:8080    127.0.0.1:33454
```

3. Ngay lập tức `bind()` cổng 8080 bằng một chương trình **không** đặt
   SO_REUSEADDR, rồi bằng `reactor-net` (có SO_REUSEADDR):

```
bind WITHOUT SO_REUSEADDR: Address already in use
reactor-net WITH SO_REUSEADDR: ReactorNet listening on 0.0.0.0:8080
```

Test số 5–6 trong `tests/test_echo.sh` tự động hóa thí nghiệm này.

## Lưu ý

- Trong kịch bản echo thông thường, **client** đóng trước nên TIME_WAIT nằm ở
  phía client (cổng tạm của client), không ảnh hưởng tới server.
- Không nên "chữa" TIME_WAIT bằng cách giảm thời gian hay dùng `SO_LINGER`
  với timeout 0 (gửi RST): TIME_WAIT là cơ chế bảo vệ đúng đắn của TCP.
