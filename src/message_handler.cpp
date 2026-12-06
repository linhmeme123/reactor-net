#include "message_handler.hpp"

namespace rnp
{
    std::optional<Message> handle_message(const Message &request)
    {
        if (request.payload.size() > MAX_PAYLOAD_SIZE)
            return std::nullopt;

        Message response{};
        response.header = {MAGIC, VERSION, request.header.type, 0};

        switch (request.header.type)
        {
        case MessageType::PING:
            if (!request.payload.empty())
                return std::nullopt;
            response.header.type = MessageType::PONG;
            break;

        case MessageType::ECHO:
            response.payload = request.payload;
            break;

        case MessageType::UPPERCASE:
            response.payload = request.payload;
            for (auto &byte : response.payload)
            {
                if (byte >= 'a' && byte <= 'z')
                    byte = static_cast<std::uint8_t>(byte - 'a' + 'A');
            }
            break;

        default:
            return std::nullopt;
        }

        response.header.payload_length =
            static_cast<std::uint32_t>(response.payload.size());
        return response;
    }
}
