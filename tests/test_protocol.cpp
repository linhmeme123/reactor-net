
#include "protocol.hpp"

#include <iostream>
#include <cassert>

int main()
{
    using namespace rnp;

    std::vector<std::uint8_t> payload{
        'h', 'e', 'l', 'l', 'o'
    };

    auto encoded = encode(
        MessageType::ECHO,
        payload
    );

    // Test 1: Encode
    assert(encoded.size() == 13);
    assert(encoded[0] == 0x52);
    assert(encoded[1] == 0x4E);
    assert(encoded[2] == 0x01);
    assert(encoded[3] == 0x03);
    assert(encoded[4] == 0x00);
    assert(encoded[5] == 0x00);
    assert(encoded[6] == 0x00);
    assert(encoded[7] == 0x05);

    std::cout << "PASS: Encode\n";

    Message message{};
    std::size_t consumed = 0;

    // Test 2: Decode
    assert(
        try_decode(encoded, message, consumed)
        == DecodeResult::Complete
    );

    assert(message.header.type == MessageType::ECHO);
    assert(message.payload == payload);
    assert(consumed == 13);

    std::cout << "PASS: Decode\n";

    // Test 3: Incomplete header/payload
    for (std::size_t n = 0; n < encoded.size(); ++n)
    {
        std::vector<std::uint8_t> partial(
            encoded.begin(),
            encoded.begin() + n
        );

        assert(
            try_decode(partial, message, consumed)
            == DecodeResult::NeedMore
        );

        assert(consumed == 0);
    }

    std::cout << "PASS: Fragmented message\n";

    // Test 4: Invalid magic
    auto invalid = encoded;
    invalid[0] = 0xFF;

    assert(
        try_decode(invalid, message, consumed)
        == DecodeResult::Invalid
    );

    std::cout << "PASS: Invalid magic\n";

    // Test 5: Multiple messages
    auto combined = encoded;

    combined.insert(
        combined.end(),
        encoded.begin(),
        encoded.end()
    );

    assert(
        try_decode(combined, message, consumed)
        == DecodeResult::Complete
    );

    assert(consumed == 13);
    assert(combined.size() == 26);

    std::cout << "PASS: Multiple messages\n";

    std::cout << "All protocol tests passed\n";

    return 0;
}
