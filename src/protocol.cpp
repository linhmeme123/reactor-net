
#include "protocol.hpp"

#include <arpa/inet.h>
#include <cstring>
#include <stdexcept>

namespace rnp
{
    namespace
    {
        bool is_valid_type(MessageType type, bool benchmark)
        {
            switch (type)
            {
            case MessageType::PING:
            case MessageType::PONG:
            case MessageType::ECHO:
            case MessageType::UPPERCASE:
            case MessageType::ERROR:
                return true;
            case MessageType::BENCH_CPU:
                return benchmark;

            default:
                return false;
            }
        }
    }

    std::vector<std::uint8_t> encode(
        MessageType type,
        const std::vector<std::uint8_t> &payload, bool benchmark)
    {
        // 1. Validate message
        if (!is_valid_type(type, benchmark))
        {
            throw std::invalid_argument(
                "Invalid message type");
        }

        if (payload.size() > MAX_PAYLOAD_SIZE)
        {
            throw std::invalid_argument(
                "Payload too large");
        }

        // 2. Allocate buffer
        std::vector<std::uint8_t> buffer(
            HEADER_SIZE + payload.size());

        // 3. Convert to Network Byte Order
        std::uint16_t magic = htons(MAGIC);

        std::uint32_t length = htonl(
            static_cast<std::uint32_t>(payload.size()));

        // 4. Encode header
        std::memcpy(
            buffer.data(),
            &magic,
            sizeof(magic));

        buffer[2] = VERSION;

        buffer[3] = static_cast<std::uint8_t>(type);

        std::memcpy(
            buffer.data() + 4,
            &length,
            sizeof(length));

        // 5. Encode payload
        if (!payload.empty())
        {
            std::memcpy(
                buffer.data() + HEADER_SIZE,
                payload.data(),
                payload.size());
        }

        return buffer;
    }

    DecodeResult try_decode(
        const std::vector<std::uint8_t> &buffer,
        Message &message,
        std::size_t &consumed, bool benchmark)
    {
        consumed = 0;

        // 1. Check header size
        if (buffer.size() < HEADER_SIZE)
        {
            return DecodeResult::NeedMore;
        }

        MessageHeader header{};

        // 2. Extract Magic
        std::uint16_t network_magic;

        std::memcpy(
            &network_magic,
            buffer.data(),
            sizeof(network_magic));

        header.magic = ntohs(network_magic);

        // 3. Extract Version and Type
        header.version = buffer[2];

        header.type =
            static_cast<MessageType>(buffer[3]);

        // 4. Extract Payload Length
        std::uint32_t network_length;

        std::memcpy(
            &network_length,
            buffer.data() + 4,
            sizeof(network_length));

        header.payload_length = ntohl(network_length);

        // 5. Validate header
        if (header.magic != MAGIC ||
            header.version != VERSION ||
            !is_valid_type(header.type, benchmark) ||
            header.payload_length > MAX_PAYLOAD_SIZE)
        {
            return DecodeResult::Invalid;
        }

        // 6. Check complete frame
        std::size_t frame_size =
            HEADER_SIZE + header.payload_length;

        if (buffer.size() < frame_size)
        {
            return DecodeResult::NeedMore;
        }

        // 7. Extract message
        message.header = header;

        message.payload.assign(
            buffer.begin() + HEADER_SIZE,
            buffer.begin() + frame_size);

        // 8. Report consumed bytes
        consumed = frame_size;

        return DecodeResult::Complete;
    }
}
