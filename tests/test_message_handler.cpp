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

    // Gọi handle_request rồi decode frame trả về để kiểm tra header + payload.
    rnp::Message respond(const rnp::Message &req)
    {
        auto bytes = rnp::handle_request(req);
        rnp::Message response{};
        std::size_t consumed = 0;
        check(rnp::try_decode(bytes, response, consumed) == rnp::DecodeResult::Complete &&
              consumed == bytes.size(), "Response is exactly one valid frame");
        return response;
    }

    bool rejects(const rnp::Message &req)
    {
        try
        {
            rnp::handle_request(req);
        }
        catch (const std::invalid_argument &)
        {
            return true;
        }
        return false;
    }
}

int main()
{
    try
    {
        auto pong = respond(request(rnp::MessageType::PING));
        check(pong.header.type == rnp::MessageType::PONG &&
              pong.payload.empty() && pong.header.payload_length == 0, "PING -> PONG");
        check(rejects(request(rnp::MessageType::PING, {'x'})), "Reject PING payload");

        std::vector<std::uint8_t> binary{0, 1, 'a', 127, 128, 255};
        auto echo = respond(request(rnp::MessageType::ECHO, binary));
        check(echo.payload == binary && echo.header.type == rnp::MessageType::ECHO &&
              echo.header.magic == rnp::MAGIC && echo.header.version == rnp::VERSION &&
              echo.header.payload_length == binary.size(), "Binary ECHO and response header");

        auto input = request(rnp::MessageType::UPPERCASE, {'a', 'Z', '0', 0, 0xC3, 0xA9});
        auto upper = respond(input);
        check(upper.header.type == rnp::MessageType::UPPERCASE &&
              upper.payload == std::vector<std::uint8_t>({'A', 'Z', '0', 0, 0xC3, 0xA9}),
              "UPPERCASE transforms ASCII only");
        check(input.payload.front() == 'a', "Handler does not mutate request");

        for (auto type : {rnp::MessageType::ECHO, rnp::MessageType::UPPERCASE})
        {
            check(respond(request(type)).payload.empty(), "Empty payload is supported");
            auto maximum = respond(request(type,
                std::vector<std::uint8_t>(rnp::MAX_PAYLOAD_SIZE, 'x')));
            check(maximum.payload.size() == rnp::MAX_PAYLOAD_SIZE,
                  "Maximum payload is supported");
        }
        for (auto type : {rnp::MessageType::PONG, rnp::MessageType::ERROR,
                          static_cast<rnp::MessageType>(0x42)})
            check(rejects(request(type)), "Reject unsupported request type");
        check(rejects(request(rnp::MessageType::ECHO,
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
