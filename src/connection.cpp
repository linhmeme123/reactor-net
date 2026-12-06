#include "connection.hpp"
#include "net_utils.hpp"

#include <cerrno>
#include <iostream>

#include <sys/socket.h>

Connection::Connection(int fd) : fd_(fd)
{
    input_buffer_.reserve(BUFFER_SIZE); // cấp trước dung lượng để có thể chứa ít nhất 4096 phần tử
    output_buffer_.reserve(BUFFER_SIZE);
}

int Connection::fd() const
{
    return fd_;
}

bool Connection::has_pending_output() const noexcept
{
    return write_offset_ < output_buffer_.size();
}

bool Connection::handle_read()
{
    if (has_pending_output())
        return true;

    std::uint8_t buffer[BUFFER_SIZE];

    ssize_t n = recv(fd_, buffer, sizeof(buffer), 0);

    if (n > 0)
    {
        constexpr std::size_t MAX_INPUT_BUFFER = rnp::HEADER_SIZE + rnp::MAX_PAYLOAD_SIZE + BUFFER_SIZE;
        if (input_buffer_.size() + static_cast<std::size_t>(n) > MAX_INPUT_BUFFER)
        {
            std::cerr << "Input buffer limit exceeded\n";
            return false;
        }

        input_buffer_.insert(input_buffer_.end(), buffer, buffer + n);
        return process_messages();
    }

    if (n == 0)
    {
        if (!input_buffer_.empty())
            std::cerr << "Incomplete message at EOF";
        return false;
    }

    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
        return true;

    return false;
}

bool Connection::handle_write()
{
    if(!has_pending_output()) return true;
    ssize_t n = send(fd_, output_buffer_.data() + write_offset_, output_buffer_.size() - write_offset_, MSG_NOSIGNAL);

    if (n > 0)
    {
        write_offset_ += static_cast<std::size_t>(n);
        std::cout << "[FD " << fd_ << "] Sent " << n << " bytes\n";

        if (write_offset_ == output_buffer_.size())
        {
            output_buffer_.clear();
            write_offset_ = 0;

            return process_messages();
        }

        return true;
    }

    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return true;

    return false;
}

bool Connection::process_messages()
{
    if (has_pending_output())
        return true;

    rnp::Message message{};
    std::size_t consumed = 0;

    auto result = rnp::try_decode(
        input_buffer_,
        message,
        consumed);

    if (result == rnp::DecodeResult::NeedMore)
    {
        return true;
    }

    if (result == rnp::DecodeResult::Invalid)
    {
        std::cerr << "[FD " << fd_
                  << "] Invalid protocol message\n";

        return false;
    }

    if (consumed == 0 ||
        consumed > input_buffer_.size())
    {
        return false;
    }

    // Remove the decoded message from input buffer
    input_buffer_.erase(
        input_buffer_.begin(),
        input_buffer_.begin() + consumed);

    return handle_message(message);
}

bool Connection::handle_message(const rnp::Message &message)
{
    switch (message.header.type)
    {
    case rnp::MessageType::PING:
    {
        if (!message.payload.empty())
            return false;

        output_buffer_ = rnp::encode(
            rnp::MessageType::PONG,
            {});

        break;
    }

    case rnp::MessageType::ECHO:
    {
        output_buffer_ = rnp::encode(
            rnp::MessageType::ECHO,
            message.payload);

        break;
    }

    case rnp::MessageType::UPPERCASE:
    {
        auto payload = message.payload;

        for (auto &byte : payload)
        {
            if (byte >= 'a' && byte <= 'z')
            {
                byte = byte - 'a' + 'A';
            }
        }

        output_buffer_ = rnp::encode(
            rnp::MessageType::UPPERCASE,
            payload);

        break;
    }

    default:
    {
        std::cerr << "Unsupported message type\n";
        return false;
    }
    }

    write_offset_ = 0;

    return true;
}
