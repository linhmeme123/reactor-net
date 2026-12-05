#pragma once

#include <array>
#include <cstddef>

// Giữ trạng thái echo của một client. ReactorServer sở hữu và đóng socket;
// Connection chỉ quản lý buffer và tiến độ đọc/ghi trên socket đó.
class Connection
{
public:
    // true: giữ kết nối; false: EOF hoặc lỗi, cần đóng kết nối.
    // Chỉ đọc khi không có output chờ gửi; chỉ ghi khi có output chờ gửi.
    bool handle_read(int fd);
    bool handle_write(int fd);

    bool has_pending_output() const noexcept;

private:
    static constexpr std::size_t BUFFER_SIZE = 4096;

    std::array<char, BUFFER_SIZE> output_buffer_{};
    std::size_t size_ = 0;
    std::size_t write_offset_ = 0;
};
