#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace rnp
{
    constexpr std::uint16_t MAGIC = 0x524E;

    constexpr std::uint8_t VERSION = 1;

    constexpr std::size_t HEADER_SIZE = 8;

    constexpr std::size_t MAX_PAYLOAD_SIZE = 64 * 1024;

    enum class MessageType : std::uint8_t
    {
        PING = 0x01,
        PONG = 0x02,
        ECHO = 0x03,
        UPPERCASE = 0x04,
        BENCH_CPU = 0x05, // opt-in benchmark extension
        ERROR = 0xFF
    };

    struct MessageHeader
    {
        std::uint16_t magic;
        std::uint8_t version;
        MessageType type;
        std::uint32_t payload_length;
    };

    struct Message
    {
        MessageHeader header;
        std::vector<std::uint8_t> payload;
    };

    enum class DecodeResult
    {
        Complete,
        NeedMore,
        Invalid
    };

    std::vector<std::uint8_t> encode(
        MessageType type,
        const std::vector<std::uint8_t> &payload, bool benchmark = false);

    DecodeResult try_decode(
        const std::vector<std::uint8_t> &buffer,
        Message &message,
        std::size_t &consumed, bool benchmark = false);
}