#include "arith.hpp"

#include <limits>

namespace arith {
namespace {

using ir::Op;
using ir::Operand;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

std::int64_t wrap(std::uint64_t value) { return static_cast<std::int64_t>(value); }
std::uint64_t bits(std::int64_t value) { return static_cast<std::uint64_t>(value); }

bool all_of_kind(const std::vector<Operand>& args, std::size_t arity, Operand::Kind kind) {
  if (args.size() != arity) return false;
  for (const auto& arg : args) {
    if (arg.kind != kind) return false;
  }
  return true;
}

std::optional<Operand> integer(std::optional<std::int64_t> value) {
  if (!value) return std::nullopt;
  return Operand::integer(*value);
}

}  // namespace

std::int64_t add(std::int64_t a, std::int64_t b) { return wrap(bits(a) + bits(b)); }
std::int64_t sub(std::int64_t a, std::int64_t b) { return wrap(bits(a) - bits(b)); }
std::int64_t mul(std::int64_t a, std::int64_t b) { return wrap(bits(a) * bits(b)); }

std::optional<std::int64_t> div(std::int64_t a, std::int64_t b) {
  if (b == 0) return std::nullopt;
  if (a == kMin && b == -1) return kMin;
  return a / b;
}

std::optional<std::int64_t> rem(std::int64_t a, std::int64_t b) {
  if (b == 0) return std::nullopt;
  if (b == -1) return 0;
  return a % b;
}

std::optional<Operand> fold(Op op, const std::vector<Operand>& args) {
  using Kind = Operand::Kind;
  const bool ints = all_of_kind(args, 2, Kind::I64);
  const bool bools = all_of_kind(args, 2, Kind::Bool);
  switch (op) {
    case Op::Copy:
      if (args.size() == 1 && args[0].is_const()) return args[0];
      break;
    case Op::Add:
      if (ints) return Operand::integer(add(args[0].i64, args[1].i64));
      break;
    case Op::Sub:
      if (ints) return Operand::integer(sub(args[0].i64, args[1].i64));
      break;
    case Op::Mul:
      if (ints) return Operand::integer(mul(args[0].i64, args[1].i64));
      break;
    case Op::Div:
      if (ints) return integer(div(args[0].i64, args[1].i64));
      break;
    case Op::Rem:
      if (ints) return integer(rem(args[0].i64, args[1].i64));
      break;
    case Op::Eq:
      if (ints || bools) return Operand::boolean(args[0] == args[1]);
      break;
    case Op::Ne:
      if (ints || bools) return Operand::boolean(!(args[0] == args[1]));
      break;
    case Op::Lt:
      if (ints) return Operand::boolean(args[0].i64 < args[1].i64);
      break;
    case Op::Le:
      if (ints) return Operand::boolean(args[0].i64 <= args[1].i64);
      break;
    case Op::Gt:
      if (ints) return Operand::boolean(args[0].i64 > args[1].i64);
      break;
    case Op::Ge:
      if (ints) return Operand::boolean(args[0].i64 >= args[1].i64);
      break;
    case Op::Not:
      if (all_of_kind(args, 1, Kind::Bool)) return Operand::boolean(!args[0].b);
      break;
    case Op::And:
      if (bools) return Operand::boolean(args[0].b && args[1].b);
      break;
    case Op::Or:
      if (bools) return Operand::boolean(args[0].b || args[1].b);
      break;
    case Op::Xor:
      if (bools) return Operand::boolean(args[0].b != args[1].b);
      break;
    case Op::Call:
    case Op::Run:
    case Op::Runtime:
    case Op::Phi:
      break;
  }
  return std::nullopt;
}

}  // namespace arith
