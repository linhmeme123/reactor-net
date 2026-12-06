# Báo cáo Milestone 3 – Application Protocol và Message Handler

- **Dự án:** ReactorNet, phiên bản CMake 0.3.0.
- **Ngày cập nhật:** 07/12/2026, theo giờ Việt Nam.
- **Ngôn ngữ:** C++17; server dùng socket non-blocking và epoll trên Linux.
- **Phạm vi:** hoàn thiện protocol đã có, tách Message Handler, bổ sung client C++, kiểm thử và hướng dẫn sử dụng.
- **Kết quả kiểm chứng:** ba executable kiểm thử C++ chạy thành công trên macOS; bảy bài kiểm tra client qua TCP chạy thành công. Bộ tích hợp server epoll Linux đã được cập nhật nhưng chưa chạy trong phiên này vì không truy cập được Docker daemon. Không xem kết quả native là bằng chứng chạy epoll.

## 1. Đối chiếu hạng mục

| Hạng mục | Kết quả và bằng chứng |
|---|---|
| Header, encode/decode, giới hạn frame | Giữ protocol hiện có tại `include/protocol.hpp`, `src/protocol.cpp`; `test_protocol` chạy thành công |
| Tách Message Handler | `include/message_handler.hpp`, `src/message_handler.cpp`; kiểm thử handler chạy thành công |
| Ghép frame, phân mảnh, nhiều message trong một lượt đọc | `Connection::process_messages()`; kiểm thử socketpair chạy thành công |
| Partial write và trạng thái từng client | `output_buffer_`, `write_offset_`; kiểm thử response 64 KiB với send buffer nhỏ chạy thành công |
| Protocol Client C++ | `client/protocol_client.cpp`; hỗ trợ PING/ECHO/UPPERCASE và dùng chung codec |
| Client kiểm tra phản hồi lỗi | Bảy bài trong `tests/test_protocol_client.py` chạy thành công với TCP peer kiểm soát được |
| Tích hợp server Linux | Chín bài trong `tests/test_reactor.py`; đã chuyển từ raw echo sang protocol, cần chạy trong container |
| Build và tài liệu | CMake đăng ký các source/target/test; README có hướng dẫn chạy và phân biệt hai loại server |

## 2. Wire format của protocol

Mỗi frame gồm **header 8 byte**, tiếp theo là đúng số byte payload đã khai báo.
TCP là byte stream: một `recv()` có thể nhận một phần frame hoặc nhiều frame.

| Offset | Kích thước | Trường | Giá trị/ý nghĩa |
|---|---:|---|---|
| 0 | 2 byte | Magic | `0x524E`, hai byte ASCII `RN` |
| 2 | 1 byte | Version | `1` |
| 3 | 1 byte | Type | Bảng loại message bên dưới |
| 4 | 4 byte | Payload length | Số byte payload, không tính header |
| 8 | 0–65536 byte | Payload | Dữ liệu nhị phân |

Magic và payload length dùng network byte order (big-endian). Codec ghi/đọc
từng trường, không gửi trực tiếp bộ nhớ của `MessageHeader` qua socket.
Frame lớn nhất dài **65544 byte**. Payload rỗng hợp lệ với các request phù hợp.

| Type | Mã | Request/response và quy tắc |
|---|---|---|
| PING | `0x01` | Request bắt buộc không có payload |
| PONG | `0x02` | Response của PING, không có payload |
| ECHO | `0x03` | Response giữ nguyên type và toàn bộ byte payload |
| UPPERCASE | `0x04` | Response đổi ASCII `a-z` thành `A-Z`; các byte khác giữ nguyên |
| ERROR | `0xFF` | Codec nhận diện type này; server hiện chưa sinh ERROR response |

Ví dụ ECHO payload `hello`:

```text
52 4E 01 03 00 00 00 05 68 65 6C 6C 6F
```

Header chiếm 8 byte, payload chiếm 5 byte, tổng cộng 13 byte. Client dùng
`getline()` nên Enter kết thúc lệnh, không tự thêm `\n` vào payload.

## 3. Kiến trúc sau refactor

| Module | Trách nhiệm |
|---|---|
| `reactor_main` | Đọc cổng, signal handler, chạy server |
| `ReactorServer` | Sở hữu/đóng socket, epoll, map FD → Connection và phân phối sự kiện |
| `Connection` | Tích lũy input, decode frame, gọi handler, encode response, giữ output và write offset |
| `protocol` | Wire format, encode/decode và kiểm tra header/giới hạn payload |
| `message_handler` | Logic PING/ECHO/UPPERCASE, độc lập socket và epoll |
| `protocol_client` | Đọc lệnh, encode request, gửi đủ byte, nhận/kiểm tra response và hiển thị |

API handler:

```cpp
std::optional<rnp::Message> rnp::handle_message(const rnp::Message &request);
```

Request truyền vào đã được decoder kiểm tra. Handler trả một response theo
nghĩa nghiệp vụ; `Connection` tiếp tục encode response thành byte. `std::nullopt`
nghĩa là request không được hỗ trợ hoặc payload không hợp lệ. Handler không
gọi `recv()`, `send()`, `epoll_ctl()` và không sửa request đầu vào.

```mermaid
flowchart TD
    A["EPOLLIN: recv và tích lũy input"] --> B{"try_decode"}
    B -->|NeedMore| C["Giữ input, chờ lần đọc tiếp"]
    C --> A
    B -->|Invalid| D["Đóng kết nối lỗi"]
    B -->|Complete| E{"Message Handler"}
    E -->|nullopt| D
    E -->|Response| F["Encode vào output_buffer"]
    F --> G["EPOLLOUT: gửi từ write_offset"]
    G -->|Chưa gửi hết| G
    G -->|Đã gửi hết| H["Thử decode frame còn lại"]
    H --> B
```

Trong code, việc thử decode phần input còn lại có thể xảy ra ngay sau khi
gửi xong response. Khi chưa đủ frame tiếp theo, `has_pending_output()` trở
thành false và ReactorServer chuyển từ EPOLLOUT về EPOLLIN. Khi vẫn còn
response tiếp theo, server tiếp tục theo dõi EPOLLOUT. Mỗi thời điểm chỉ giữ
một response đang chờ gửi, tránh tích lũy output không giới hạn.

## 4. Hành vi lỗi và giới hạn buffer

- Header sai magic/version/type hoặc payload length lớn hơn 65536: đóng kết nối đó.
- PING có payload, hoặc client gửi PONG/ERROR làm request: handler từ chối, đóng kết nối đó.
- EOF khi input còn frame chưa hoàn chỉnh: ghi lỗi và đóng kết nối.
- EAGAIN/EWOULDBLOCK/EINTR trong đọc/ghi: giữ trạng thái để xử lý tiếp.
- Input buffer bị giới hạn bởi `HEADER_SIZE + MAX_PAYLOAD_SIZE + BUFFER_SIZE`, hiện là 69640 byte.
- Server tạm ngừng đọc khi còn output. Khi gửi hết mới xử lý input còn lại hoặc chờ đọc tiếp.
- Không có ERROR response cho request lỗi trong phiên bản này; hành vi đóng kết nối được giữ từ phase 3 ban đầu.

## 5. Sử dụng Protocol Client

Build trong container Linux đang mount dự án tại `/workspace`:

```bash
cd /workspace
./scripts/build.sh
```

Terminal server:

```bash
./build/reactor-net-epoll 8080
```

Terminal client, trong cùng container:

```bash
./build/protocol_client 127.0.0.1 8080
```

| Lệnh nhập | Phản hồi hiển thị |
|---|---|
| `PING` | `PONG` |
| `ECHO hello reactor` | `ECHO hello reactor` |
| `UPPERCASE Mixed Case` | `UPPERCASE MIXED CASE` |
| `ECHO` | `ECHO`, với payload rỗng |
| `HELP` | Hướng dẫn lệnh, không gửi request |
| `QUIT` hoặc Ctrl+D | Đóng client |

Tên lệnh không phân biệt hoa/thường; payload giữ nguyên các byte người dùng
nhập sau dấu cách/tab đầu tiên phân tách lệnh. Client có thể gửi nhiều lệnh
tuần tự trên cùng kết nối. Khi stdin là terminal, có prompt `> ` trên stderr;
stdout chỉ chứa phản hồi để tiện kiểm tra bằng script.

```bash
printf 'PING\nECHO hello reactor\nUPPERCASE Mixed Case\nQUIT\n' | ./build/protocol_client 127.0.0.1 8080
```

Client dùng `send_all()`/`recv_exact()` để xử lý partial I/O, đọc và kiểm tra
header trước khi cấp phát payload, kiểm tra response type và PONG rỗng.
Mỗi thao tác socket đọc/ghi có timeout 5 giây; đây không phải deadline tổng
cho DNS, toàn bộ quá trình kết nối hay toàn bộ một response. Lệnh/payload
không hợp lệ báo lỗi cục bộ và không gửi lên server; exit status cuối cùng
là khác 0 nếu đã có lỗi. `--help` hoạt động mà không cần mở kết nối.

`reactor-net`/`echo_client` vẫn phục vụ raw echo Milestone 1. `reactor-net-epoll`
dùng protocol; raw text qua `nc` không thay thế được client này. Nếu truy cập
từ host qua Docker, cổng server phải khớp cổng container trong cấu hình publish.

## 6. Kiểm thử và bằng chứng thực thi

### 6.1 Đã chạy trong phiên này trên macOS

Các target portable được biên dịch trực tiếp bằng C++17 với
`-Wall -Wextra -Wpedantic`, không có cảnh báo:

| Kiểm tra | Kết quả thực tế |
|---|---|
| `test_protocol` | PASS: encode, decode, fragmented frame, invalid magic, multiple frames |
| `test_message_handler` | PASS: PING, binary ECHO, ASCII UPPERCASE, payload rỗng/tối đa, request không hợp lệ |
| `test_connection_protocol` | PASS qua socketpair non-blocking: header bị phân mảnh, pipeline ba request, response nhị phân 64 KiB, partial write, frame lỗi và EOF |
| `test_protocol_client.py` | 7 tests, OK; dùng TCP peer có kiểm soát, không dùng server epoll |

Trích kết quả đã chạy:

```text
All protocol tests passed
PASS: PING, binary ECHO, ASCII UPPERCASE, empty/max payloads and invalid requests
PASS: fragmented/coalesced frames, 64 KiB binary payload, partial writes, invalid requests and EOF
Ran 7 tests in 1.836s
OK
```

Kiểm thử Connection trên macOS dùng `-DMSG_NOSIGNAL=0` và bỏ qua SIGPIPE
trong executable test; server production vẫn nhắm Linux. `net_utils.cpp`
được khôi phục fallback MSG_NOSIGNAL cho client portable, và client bỏ qua
SIGPIPE. Kiểm tra này xác nhận phần Connection/codec/handler, không xác nhận epoll.

### 6.2 Chạy lại toàn bộ trên Linux

```bash
./scripts/build.sh
ctest --test-dir build --output-on-failure
```

CMake đăng ký sáu test entry:

| CTest name | Nội dung |
|---|---|
| `echo_integration` | Kiểm tra raw echo Milestone 1 giữ nguyên |
| `protocol_unit` | Codec của protocol |
| `message_handler_unit` | Logic request/response |
| `connection_protocol_unit` | Connection qua socketpair |
| `protocol_client_integration` | Bảy bài cho client C++ với TCP peer kiểm soát được |
| `reactor_integration` | Chín bài cho server epoll và client C++ thật |

Chín bài Reactor bao gồm ba command và payload rỗng, frame bị chia nhỏ/gộp,
nhiều client đồng thời cùng client idle, stream 2 MiB chia thành frame tối đa
64 KiB, slow reader 4 MiB, request lỗi chỉ ngắt client vi phạm, SIGINT/restart,
cổng lỗi/đã dùng và client C++ giao tiếp với server thật.

**Trạng thái Linux:** chưa thực thi lại trong phiên này. Docker API qua
Unix socket trả `permission denied`;
máy host không có CMake trong PATH. Vì vậy báo cáo không ghi “toàn bộ CTest
PASS” hoặc gán kết quả native cho server Linux. Sau khi chạy lệnh trên trong
container, cần ghi lại output CTest làm bằng chứng tích hợp cuối cùng.

## 7. Giới hạn hiện tại và hướng phát triển

- Server dùng IPv4, level-triggered epoll và một thread ứng dụng.
- Protocol chưa có request ID, authentication, TLS, heartbeat hay deadline server.
- Payload mỗi message tối đa 64 KiB; stream lớn cần chia thành nhiều message.
- UPPERCASE xử lý ASCII, không phải chuyển hoa Unicode.
- Client là CLI blocking, mỗi lần chỉ chờ một response; khả năng pipeline được kiểm tra riêng ở Connection/Reactor.
- Các log Sent ghi số byte socket, bao gồm header và có thể bị chia thành nhiều lần gửi.
- Chưa có số liệu benchmark throughput/latency hay bằng chứng tải production; kiểm thử chức năng không thay thế benchmark.
