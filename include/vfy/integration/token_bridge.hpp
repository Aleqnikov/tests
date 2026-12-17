#pragma once

#include "vfy/lexer/token.hpp"

#include <stdexcept>
#include <vector>

namespace vfy {

struct LexingError : std::runtime_error {
    LexingError(const std::string& message, SourceLocation position)
        : std::runtime_error(message), location(position) {}

    SourceLocation location;
};

std::vector<Token> tokenize(const std::string& source);

} // namespace vfy
