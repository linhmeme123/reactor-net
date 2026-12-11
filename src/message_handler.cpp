#include "message_handler.hpp"

#include <stdexcept>

namespace rnp
{
    std::vector<std::uint8_t> handle_request(
        const Message &message, std::uint32_t cpu_rounds)
    {
        switch (message.header.type)
        {
        case MessageType::PING:
        {
            if (!message.payload.empty())
            {
                throw std::invalid_argument(
                    "PING payload must be empty");
            }

            return encode(
                MessageType::PONG,
                {});
        }

        case MessageType::ECHO:
        {
            return encode(
                MessageType::ECHO,
                message.payload);
        }

        case MessageType::UPPERCASE:
        {
            auto payload = message.payload;

            for (auto &byte : payload)
            {
                if (byte >= 'a' && byte <= 'z')
                {
                    byte = byte - 'a' + 'A';
                }
            }

            return encode(
                MessageType::UPPERCASE,
                payload);
        }

        case MessageType::BENCH_CPU:
        {
            if (cpu_rounds == 0 || cpu_rounds > 10000000)
                throw std::invalid_argument("Benchmark workload disabled");
            // Fixed unsigned arithmetic; no platform-dependent hash or sleep.
            std::uint64_t hash = 14695981039346656037ULL;
            for (auto byte : message.payload)
                hash = (hash ^ byte) * 1099511628211ULL;
            for (std::uint32_t i = 0; i < cpu_rounds; ++i)
            {
                hash ^= hash >> 12;
                hash ^= hash << 25;
                hash ^= hash >> 27;
                hash *= 2685821657736338717ULL;
            }
            std::vector<std::uint8_t> digest(8);
            for (unsigned i = 0; i < 8; ++i)
                digest[i] = static_cast<std::uint8_t>(hash >> (56 - 8*i));
            return encode(MessageType::BENCH_CPU, digest, true);
        }
        default:
        {
            throw std::invalid_argument(
                "Unsupported request type");
        }
        }
    }
}