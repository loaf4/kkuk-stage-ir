#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ir.hpp"

struct Move {
  std::string dst;
  ir::Operand src;
  ir::Type type = ir::Type::I64;
};

std::vector<Move> sequentialize(std::vector<Move> moves,
                                const std::function<std::string(ir::Type)>& fresh);
