#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "protocol.hpp"

class Connection
{
public:
    static constexpr std::size_t BUFFER_SIZE = 4096;
    explicit Connection(int fd);
    bool handle_read();
    bool handle_write();
    bool has_pending_output() const noexcept;
    int fd() const;

private:
    int fd_;
    std::vector<std::uint8_t> input_buffer_;
    std::vector<std::uint8_t> output_buffer_;

    std::size_t write_offset_ = 0;
    bool process_messages();
    bool handle_message(const rnp::Message& message);
};
