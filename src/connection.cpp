#include "connection.hpp"

#include <cerrno>
#include <iostream>
#include <utility>

#include <sys/socket.h>

Connection::Connection(int fd, bool benchmark, ServerMetrics* metrics)
    : fd_(fd), benchmark_(benchmark), metrics_(metrics)
{
    input_buffer_.reserve(BUFFER_SIZE);
    output_buffer_.reserve(BUFFER_SIZE);
}

int Connection::fd() const
{
    return fd_;
}

ConnectionState Connection::state() const noexcept {
    return state_;
}

bool Connection::has_pending_output() const noexcept
{
    return write_offset_ < output_buffer_.size();
}

bool Connection::handle_read()
{
    if (state_ != ConnectionState::READING)
        return false;

    std::uint8_t buffer[BUFFER_SIZE];

    ssize_t n = recv(
        fd_,
        buffer,
        sizeof(buffer),
        0);

    if (n > 0)
    {
        if (metrics_) metrics_->bytes_received += static_cast<std::size_t>(n);
        if (input_buffer_.size() + static_cast<std::size_t>(n) > MAX_INPUT_BUFFER) {
            if (metrics_) ++metrics_->protocol_errors;
            return false;
        }
        input_buffer_.insert(input_buffer_.end(), buffer, buffer + n);
        return true;
    }

    if (n == 0) {
        if (!input_buffer_.empty()) {
            if (metrics_) ++metrics_->protocol_errors;
        }
        return false;
    }

    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
    {
        return true; // khác với return process_messages: connection chỉ nhận và lưu dữ liệu, reactorServer sẽ điều phối bước decode và đưa request cho worker
    }

    if (metrics_) ++metrics_->socket_errors;
    return false;
}

bool Connection::handle_write()
{
    if (state_ != ConnectionState::WRITING || !has_pending_output())
    {
        return false;
    }

    ssize_t n = send(
        fd_,
        output_buffer_.data() + write_offset_,
        output_buffer_.size() - write_offset_,
        MSG_NOSIGNAL);

    if (n > 0)
    {
        if (metrics_) metrics_->bytes_sent += static_cast<std::size_t>(n);
        write_offset_ += static_cast<std::size_t>(n);

        if (write_offset_ == output_buffer_.size())
        {
            output_buffer_.clear();
            write_offset_ = 0;
            state_ = ConnectionState::READING;
        }

        return true;
    }

    if (n == -1 &&
        (errno == EAGAIN ||
         errno == EWOULDBLOCK ||
         errno == EINTR))
    {
        return true;
    }

    if (metrics_) ++metrics_->socket_errors;
    return false;
}

// được reactor thread gọi khi nhận completion
rnp::DecodeResult Connection::take_request(
    rnp::Message &message)
{
    if (state_ != ConnectionState::READING)
    {
        return rnp::DecodeResult::Invalid;
    }

    std::size_t consumed = 0;

    auto result = rnp::try_decode(
        input_buffer_,
        message,
        consumed, benchmark_);

    if (result != rnp::DecodeResult::Complete)
    {
        return result;
    }

    if (consumed == 0 ||
        consumed > input_buffer_.size())
    {
        return rnp::DecodeResult::Invalid;
    }

    input_buffer_.erase(
        input_buffer_.begin(),
        input_buffer_.begin() + consumed);

    state_ = ConnectionState::PROCESSING;

    return rnp::DecodeResult::Complete;
}

bool Connection::set_response(
    std::vector<std::uint8_t> response)
{
    if (state_ != ConnectionState::PROCESSING ||
        response.size() < rnp::HEADER_SIZE ||
        response.size() >
            rnp::HEADER_SIZE + rnp::MAX_PAYLOAD_SIZE)
    {
        return false;
    }

    output_buffer_ = std::move(response);

    write_offset_ = 0;

    state_ = ConnectionState::WRITING;

    return true;
}