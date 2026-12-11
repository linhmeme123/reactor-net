#pragma once

#include "protocol.hpp"

#include <cstdint>
#include <vector>

namespace rnp
{
    // Xử lý một request hợp lệ, trả về frame response đã encode.
    // Ném std::invalid_argument nếu request không được hỗ trợ.
    std::vector<std::uint8_t> handle_request(
        const Message& message, std::uint32_t cpu_rounds = 0
    );
}
