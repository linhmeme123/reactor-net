#pragma once

#include "protocol.hpp"

#include <optional>

namespace rnp
{
    std::optional<Message> handle_message(const Message &request);
}
