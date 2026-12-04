#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <sys/types.h>

namespace net {

// Gửi toàn bộ `length` byte, lặp lại khi send() chỉ gửi được một phần
// hoặc bị ngắt bởi tín hiệu (EINTR).
// Trả về true nếu gửi đủ; false nếu lỗi (errno được giữ nguyên).
bool send_all(int fd, const char* data, std::size_t length);

// Gọi recv() một lần, tự thử lại khi gặp EINTR.
// Trả về: >0 số byte nhận được, 0 khi phía bên kia đóng kết nối, -1 khi lỗi.
ssize_t recv_some(int fd, char* buffer, std::size_t capacity);

// Nhận đúng `length` byte (lặp lại khi recv() trả về ít hơn).
// Trả về true nếu nhận đủ; false nếu lỗi hoặc kết nối bị đóng giữa chừng.
bool recv_exact(int fd, char* buffer, std::size_t length);

// Chuyển chuỗi thành số cổng hợp lệ (1..65535). Trả về false nếu không hợp lệ.
bool parse_port(const char* text, std::uint16_t& port);

// Mô tả errno hiện tại dạng "<tên hàm>: <thông điệp> (errno=N)".
std::string errno_message(const char* what);

}  // namespace net
