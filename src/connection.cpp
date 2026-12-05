#include "connection.hpp"
#include "net_utils.hpp"

#include <cerrno>
#include <iostream>

#include <sys/socket.h>

bool Connection::handle_read(int fd)
{
    // ReactorServer chỉ gọi hàm này khi buffer cũ đã được gửi hết.
    ssize_t n = recv(fd, output_buffer_.data(), output_buffer_.size(), 0);

    if (n > 0)
    {
        size_ = static_cast<std::size_t>(n);
        write_offset_ = 0;
        std::cout << "[FD " << fd << "] Received " << n << " bytes\n";
        return true;
    }

    if (n == 0)
        return false;

    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
        return true;

    std::cerr << net::errno_message("recv") << '\n';
    return false;
}

bool Connection::handle_write(int fd)
{
    ssize_t n = send(fd,
                     output_buffer_.data() + write_offset_,
                     size_ - write_offset_,
                     MSG_NOSIGNAL);

    if (n > 0)
    {
        write_offset_ += static_cast<std::size_t>(n);
        std::cout << "[FD " << fd << "] Sent " << n << " bytes\n";

        if (write_offset_ == size_)
        {
            size_ = 0;
            write_offset_ = 0;
        }

        return true;
    }

    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return true;

    return false;
}

bool Connection::has_pending_output() const noexcept
{
    return size_ > 0;
}
