#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "ir.hpp"

namespace arith {

std::int64_t add(std::int64_t a, std::int64_t b);
std::int64_t sub(std::int64_t a, std::int64_t b);
std::int64_t mul(std::int64_t a, std::int64_t b);
std::optional<std::int64_t> div(std::int64_t a, std::int64_t b);
std::optional<std::int64_t> rem(std::int64_t a, std::int64_t b);

std::optional<ir::Operand> fold(ir::Op op, const std::vector<ir::Operand>& args);

}  // namespace arith
