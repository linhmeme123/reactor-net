#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "protocol.hpp"
#include "server_metrics.hpp"

enum class ConnectionState
{
    READING,
    PROCESSING,
    WRITING
};

class Connection
{
public:
    static constexpr std::size_t BUFFER_SIZE = 4096;
    static constexpr std::size_t MAX_INPUT_BUFFER = rnp::HEADER_SIZE + rnp::MAX_PAYLOAD_SIZE + BUFFER_SIZE;
    explicit Connection(int fd, bool benchmark = false, ServerMetrics* metrics = nullptr);
    bool handle_read();
    bool handle_write();
    bool has_pending_output() const noexcept;
    int fd() const;
    ConnectionState state() const noexcept;

    rnp::DecodeResult take_request(
        rnp::Message& message
    );

    bool set_response(
        std::vector<std::uint8_t> response
    );

private:
    int fd_;
    bool benchmark_;
    ServerMetrics* metrics_;
    ConnectionState state_ = ConnectionState::READING;
    std::vector<std::uint8_t> input_buffer_;
    std::vector<std::uint8_t> output_buffer_;

    std::size_t write_offset_ = 0;
};
