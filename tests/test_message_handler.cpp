#include "message_handler.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace
{
    void check(bool condition, const char *description)
    {
        if (!condition)
            throw std::runtime_error(description);
    }

    rnp::Message request(rnp::MessageType type, std::vector<std::uint8_t> payload = {})
    {
        return {{rnp::MAGIC, rnp::VERSION, type,
                 static_cast<std::uint32_t>(payload.size())}, payload};
    }
}

int main()
{
    try
    {
        auto pong = rnp::handle_message(request(rnp::MessageType::PING));
        check(pong && pong->header.type == rnp::MessageType::PONG &&
              pong->payload.empty() && pong->header.payload_length == 0, "PING -> PONG");
        check(!rnp::handle_message(request(rnp::MessageType::PING, {'x'})), "Reject PING payload");

        std::vector<std::uint8_t> binary{0, 1, 'a', 127, 128, 255};
        auto echo = rnp::handle_message(request(rnp::MessageType::ECHO, binary));
        check(echo && echo->payload == binary && echo->header.type == rnp::MessageType::ECHO &&
              echo->header.magic == rnp::MAGIC && echo->header.version == rnp::VERSION &&
              echo->header.payload_length == binary.size(), "Binary ECHO and response header");

        auto input = request(rnp::MessageType::UPPERCASE, {'a', 'Z', '0', 0, 0xC3, 0xA9});
        auto upper = rnp::handle_message(input);
        check(upper && upper->header.type == rnp::MessageType::UPPERCASE &&
              upper->payload == std::vector<std::uint8_t>({'A', 'Z', '0', 0, 0xC3, 0xA9}),
              "UPPERCASE transforms ASCII only");
        check(input.payload.front() == 'a', "Handler does not mutate request");

        for (auto type : {rnp::MessageType::ECHO, rnp::MessageType::UPPERCASE})
        {
            auto empty = rnp::handle_message(request(type));
            check(empty && empty->payload.empty(), "Empty payload is supported");
            auto maximum = rnp::handle_message(request(type,
                std::vector<std::uint8_t>(rnp::MAX_PAYLOAD_SIZE, 'x')));
            check(maximum && maximum->payload.size() == rnp::MAX_PAYLOAD_SIZE,
                  "Maximum payload is supported");
        }
        for (auto type : {rnp::MessageType::PONG, rnp::MessageType::ERROR,
                          static_cast<rnp::MessageType>(0x42)})
            check(!rnp::handle_message(request(type)), "Reject unsupported request type");
        check(!rnp::handle_message(request(rnp::MessageType::ECHO,
            std::vector<std::uint8_t>(rnp::MAX_PAYLOAD_SIZE + 1))), "Reject oversized payload");

        std::cout << "PASS: PING, binary ECHO, ASCII UPPERCASE, empty/max payloads and invalid requests\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
