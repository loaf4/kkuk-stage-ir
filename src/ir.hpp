#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace ir {

using Json = nlohmann::json;

class Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

enum class Type { I64, Bool, Ref };

struct Operand {
  enum class Kind { Var, I64, Bool };

  Kind kind = Kind::I64;
  std::string name;
  std::int64_t i64 = 0;
  bool b = false;

  static Operand variable(std::string name);
  static Operand integer(std::int64_t value);
  static Operand boolean(bool value);

  bool is_var() const { return kind == Kind::Var; }
  bool is_const() const { return kind != Kind::Var; }

  friend bool operator==(const Operand& lhs, const Operand& rhs);
};

struct Binding {
  std::string name;
  Type type = Type::I64;
};

enum class Op {
  Copy, Add, Sub, Mul, Div, Rem,
  Eq, Ne, Lt, Le, Gt, Ge,
  Not, And, Or, Xor,
  Call, Run, Runtime, Phi,
};

bool is_scalar(Op op);
bool is_effectful(Op op);

struct PhiInput {
  std::string pred;
  Operand value;
};

struct Instr {
  Op op = Op::Copy;
  std::vector<Operand> args;
  std::vector<Binding> results;
  std::string callee;
  Json attributes;
  std::vector<PhiInput> incoming;

  bool is_phi() const { return op == Op::Phi; }
  PhiInput* input_from(const std::string& pred);
  const PhiInput* input_from(const std::string& pred) const;
};

enum class TermOp { Jump, Branch, Return, Tail, TailEntry, Resume, Fail };

struct Terminator {
  TermOp op = TermOp::Return;
  std::vector<Operand> args;
  std::string target;
  std::string then_block;
  std::string else_block;
  std::vector<Type> signature;
  std::string error;

  static Terminator jump(std::string target);

  std::vector<std::string> successors() const;
  void retarget(const std::string& from, const std::string& to);
};

struct Block {
  std::string name;
  std::vector<Instr> instrs;
  Terminator term;

  std::size_t phi_count() const;
};

enum class Kind { Function, Routine };
enum class Form { Cfg, Ssa, Functional };

struct Callable {
  Kind kind = Kind::Function;
  std::string name;
  std::vector<Binding> params;
  std::optional<Type> result;
  std::vector<Binding> locals;
  std::string entry;
  std::vector<Block> blocks;
};

struct Module {
  std::string version;
  std::string profile;
  Form form = Form::Cfg;
  Json exports = Json::array();
  Json layouts = Json::array();
  Json frames = Json::array();
  std::vector<Callable> callables;
};

std::string_view to_string(Type type);
std::string_view to_string(Op op);
std::string_view to_string(TermOp op);
std::string_view to_string(Form form);

std::int64_t parse_i64(std::string_view text);

Module read_module(const Json& json);
Json write_module(const Module& module);
Json write_callable(const Callable& callable, Form form);

template <class F>
void visit_operands(Instr& instr, F&& f) {
  if (instr.is_phi()) {
    for (auto& input : instr.incoming) f(input.value);
  } else {
    for (auto& arg : instr.args) f(arg);
  }
}

template <class F>
void visit_operands(const Instr& instr, F&& f) {
  if (instr.is_phi()) {
    for (const auto& input : instr.incoming) f(input.value);
  } else {
    for (const auto& arg : instr.args) f(arg);
  }
}

template <class F>
void visit_operands(Block& block, F&& f) {
  for (auto& instr : block.instrs) visit_operands(instr, f);
  for (auto& arg : block.term.args) f(arg);
}

template <class F>
void visit_operands(const Block& block, F&& f) {
  for (const auto& instr : block.instrs) visit_operands(instr, f);
  for (const auto& arg : block.term.args) f(arg);
}

}  // namespace ir
