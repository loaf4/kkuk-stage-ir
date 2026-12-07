#include "ir.hpp"

#include <array>
#include <charconv>
#include <utility>

namespace ir {
namespace {

template <class E>
using Names = std::pair<E, std::string_view>;

constexpr std::array<Names<Type>, 3> kTypes{{
    {Type::I64, "i64"},
    {Type::Bool, "bool"},
    {Type::Ref, "ref"},
}};

constexpr std::array<Names<Op>, 20> kOps{{
    {Op::Copy, "copy"}, {Op::Add, "add"},   {Op::Sub, "sub"},   {Op::Mul, "mul"},
    {Op::Div, "div"},   {Op::Rem, "rem"},   {Op::Eq, "eq"},     {Op::Ne, "ne"},
    {Op::Lt, "lt"},     {Op::Le, "le"},     {Op::Gt, "gt"},     {Op::Ge, "ge"},
    {Op::Not, "not"},   {Op::And, "and"},   {Op::Or, "or"},     {Op::Xor, "xor"},
    {Op::Call, "call"}, {Op::Run, "run"},   {Op::Runtime, "runtime"},
    {Op::Phi, "phi"},
}};

constexpr std::array<Names<TermOp>, 7> kTermOps{{
    {TermOp::Jump, "jump"},
    {TermOp::Branch, "branch"},
    {TermOp::Return, "return"},
    {TermOp::Tail, "tail"},
    {TermOp::TailEntry, "tail-entry"},
    {TermOp::Resume, "resume"},
    {TermOp::Fail, "fail"},
}};

constexpr std::array<Names<Form>, 3> kForms{{
    {Form::Cfg, "cfg"},
    {Form::Ssa, "ssa"},
    {Form::Functional, "functional"},
}};

template <class E, std::size_t N>
std::string_view name_of(const std::array<Names<E>, N>& table, E value) {
  for (const auto& [e, name] : table) {
    if (e == value) return name;
  }
  throw Error("invalid enumeration value");
}

template <class E, std::size_t N>
E value_of(const std::array<Names<E>, N>& table, std::string_view name, std::string_view what) {
  for (const auto& [e, n] : table) {
    if (n == name) return e;
  }
  throw Error("unknown " + std::string(what) + " '" + std::string(name) + "'");
}

const Json& field(const Json& json, const char* key) {
  if (!json.is_object()) throw Error(std::string("expected an object with field '") + key + "'");
  auto it = json.find(key);
  if (it == json.end()) throw Error(std::string("missing field '") + key + "'");
  return *it;
}

std::string text(const Json& json, const char* key) {
  const Json& value = field(json, key);
  if (!value.is_string()) throw Error(std::string("field '") + key + "' must be a string");
  return value.get<std::string>();
}

const Json& list(const Json& json, const char* key) {
  const Json& value = field(json, key);
  if (!value.is_array()) throw Error(std::string("field '") + key + "' must be an array");
  return value;
}

Type read_type(const Json& json) {
  if (!json.is_string()) throw Error("type must be a string");
  return value_of(kTypes, json.get<std::string>(), "type");
}

Binding read_binding(const Json& json) {
  return {text(json, "name"), read_type(field(json, "type"))};
}

std::vector<Binding> read_bindings(const Json& json) {
  std::vector<Binding> out;
  for (const auto& item : json) out.push_back(read_binding(item));
  return out;
}

Operand read_operand(const Json& json) {
  if (!json.is_object() || json.size() != 1) throw Error("invalid operand " + json.dump());
  if (auto it = json.find("var"); it != json.end()) return Operand::variable(it->get<std::string>());
  if (auto it = json.find("i64"); it != json.end()) return Operand::integer(parse_i64(it->get<std::string>()));
  if (auto it = json.find("bool"); it != json.end()) return Operand::boolean(it->get<bool>());
  throw Error("invalid operand " + json.dump());
}

std::vector<Operand> read_operands(const Json& json) {
  std::vector<Operand> out;
  for (const auto& item : json) out.push_back(read_operand(item));
  return out;
}

Instr read_instr(const Json& json) {
  Instr instr;
  instr.op = value_of(kOps, text(json, "op"), "instruction");
  instr.results = read_bindings(list(json, "results"));
  if (instr.is_phi()) {
    for (const auto& input : list(json, "incoming")) {
      instr.incoming.push_back({text(input, "pred"), read_operand(field(input, "value"))});
    }
    return instr;
  }
  instr.args = read_operands(list(json, "args"));
  switch (instr.op) {
    case Op::Call:
      instr.callee = text(json, "callee");
      break;
    case Op::Run:
      instr.callee = text(json, "target");
      break;
    case Op::Runtime:
      instr.callee = text(json, "name");
      instr.attributes = field(json, "attributes");
      break;
    default:
      break;
  }
  return instr;
}

Terminator read_terminator(const Json& json) {
  Terminator term;
  term.op = value_of(kTermOps, text(json, "op"), "terminator");
  switch (term.op) {
    case TermOp::Jump:
      term.target = text(json, "target");
      break;
    case TermOp::Branch:
      term.args = read_operands(list(json, "args"));
      term.then_block = text(json, "then");
      term.else_block = text(json, "else");
      break;
    case TermOp::Return:
    case TermOp::Resume:
      term.args = read_operands(list(json, "args"));
      break;
    case TermOp::Tail:
      term.target = text(json, "target");
      term.args = read_operands(list(json, "args"));
      break;
    case TermOp::TailEntry:
      for (const auto& type : list(json, "signature")) term.signature.push_back(read_type(type));
      term.args = read_operands(list(json, "args"));
      break;
    case TermOp::Fail:
      term.error = text(json, "error");
      break;
  }
  return term;
}

Block read_block(const Json& json) {
  Block block;
  block.name = text(json, "name");
  for (const auto& instr : list(json, "instructions")) block.instrs.push_back(read_instr(instr));
  block.term = read_terminator(field(json, "terminator"));
  return block;
}

Callable read_callable(const Json& json, Form form) {
  Callable fn;
  const std::string kind = text(json, "kind");
  if (kind == "function") {
    fn.kind = Kind::Function;
  } else if (kind == "routine") {
    fn.kind = Kind::Routine;
  } else {
    throw Error("unknown callable kind '" + kind + "'");
  }
  fn.name = text(json, "name");
  fn.params = read_bindings(list(json, "params"));
  if (fn.kind == Kind::Function) fn.result = read_type(field(json, "result"));
  if (form == Form::Cfg) fn.locals = read_bindings(list(json, "locals"));
  fn.entry = text(json, "entry");
  for (const auto& block : list(json, "blocks")) fn.blocks.push_back(read_block(block));
  return fn;
}

Json write_type(Type type) { return std::string(to_string(type)); }

Json write_binding(const Binding& binding) {
  Json json = Json::object();
  json["name"] = binding.name;
  json["type"] = write_type(binding.type);
  return json;
}

Json write_bindings(const std::vector<Binding>& bindings) {
  Json json = Json::array();
  for (const auto& binding : bindings) json.push_back(write_binding(binding));
  return json;
}

Json write_operand(const Operand& operand) {
  Json json = Json::object();
  switch (operand.kind) {
    case Operand::Kind::Var:
      json["var"] = operand.name;
      break;
    case Operand::Kind::I64:
      json["i64"] = std::to_string(operand.i64);
      break;
    case Operand::Kind::Bool:
      json["bool"] = operand.b;
      break;
  }
  return json;
}

Json write_operands(const std::vector<Operand>& operands) {
  Json json = Json::array();
  for (const auto& operand : operands) json.push_back(write_operand(operand));
  return json;
}

Json write_instr(const Instr& instr) {
  Json json = Json::object();
  json["op"] = std::string(to_string(instr.op));
  json["results"] = write_bindings(instr.results);
  if (instr.is_phi()) {
    Json incoming = Json::array();
    for (const auto& input : instr.incoming) {
      Json item = Json::object();
      item["pred"] = input.pred;
      item["value"] = write_operand(input.value);
      incoming.push_back(std::move(item));
    }
    json["incoming"] = std::move(incoming);
    return json;
  }
  json["args"] = write_operands(instr.args);
  switch (instr.op) {
    case Op::Call:
      json["callee"] = instr.callee;
      break;
    case Op::Run:
      json["target"] = instr.callee;
      break;
    case Op::Runtime:
      json["name"] = instr.callee;
      json["attributes"] = instr.attributes;
      break;
    default:
      break;
  }
  return json;
}

Json write_terminator(const Terminator& term) {
  Json json = Json::object();
  json["op"] = std::string(to_string(term.op));
  switch (term.op) {
    case TermOp::Jump:
      json["target"] = term.target;
      break;
    case TermOp::Branch:
      json["args"] = write_operands(term.args);
      json["then"] = term.then_block;
      json["else"] = term.else_block;
      break;
    case TermOp::Return:
    case TermOp::Resume:
      json["args"] = write_operands(term.args);
      break;
    case TermOp::Tail:
      json["target"] = term.target;
      json["args"] = write_operands(term.args);
      break;
    case TermOp::TailEntry: {
      Json signature = Json::array();
      for (Type type : term.signature) signature.push_back(write_type(type));
      json["signature"] = std::move(signature);
      json["args"] = write_operands(term.args);
      break;
    }
    case TermOp::Fail:
      json["error"] = term.error;
      break;
  }
  return json;
}

Json write_block(const Block& block) {
  Json json = Json::object();
  json["name"] = block.name;
  Json instrs = Json::array();
  for (const auto& instr : block.instrs) instrs.push_back(write_instr(instr));
  json["instructions"] = std::move(instrs);
  json["terminator"] = write_terminator(block.term);
  return json;
}

}  // namespace

Operand Operand::variable(std::string name) {
  Operand operand;
  operand.kind = Kind::Var;
  operand.name = std::move(name);
  return operand;
}

Operand Operand::integer(std::int64_t value) {
  Operand operand;
  operand.kind = Kind::I64;
  operand.i64 = value;
  return operand;
}

Operand Operand::boolean(bool value) {
  Operand operand;
  operand.kind = Kind::Bool;
  operand.b = value;
  return operand;
}

bool operator==(const Operand& lhs, const Operand& rhs) {
  if (lhs.kind != rhs.kind) return false;
  switch (lhs.kind) {
    case Operand::Kind::Var:
      return lhs.name == rhs.name;
    case Operand::Kind::I64:
      return lhs.i64 == rhs.i64;
    case Operand::Kind::Bool:
      return lhs.b == rhs.b;
  }
  return false;
}

bool is_scalar(Op op) {
  switch (op) {
    case Op::Call:
    case Op::Run:
    case Op::Runtime:
    case Op::Phi:
      return false;
    default:
      return true;
  }
}

bool is_effectful(Op op) { return op == Op::Call || op == Op::Run || op == Op::Runtime; }

PhiInput* Instr::input_from(const std::string& pred) {
  for (auto& input : incoming) {
    if (input.pred == pred) return &input;
  }
  return nullptr;
}

const PhiInput* Instr::input_from(const std::string& pred) const {
  for (const auto& input : incoming) {
    if (input.pred == pred) return &input;
  }
  return nullptr;
}

Terminator Terminator::jump(std::string target) {
  Terminator term;
  term.op = TermOp::Jump;
  term.target = std::move(target);
  return term;
}

std::vector<std::string> Terminator::successors() const {
  switch (op) {
    case TermOp::Jump:
      return {target};
    case TermOp::Branch:
      return {then_block, else_block};
    default:
      return {};
  }
}

void Terminator::retarget(const std::string& from, const std::string& to) {
  if (op == TermOp::Jump && target == from) target = to;
  if (op == TermOp::Branch) {
    if (then_block == from) then_block = to;
    if (else_block == from) else_block = to;
  }
}

std::size_t Block::phi_count() const {
  std::size_t count = 0;
  while (count < instrs.size() && instrs[count].is_phi()) ++count;
  return count;
}

std::string_view to_string(Type type) { return name_of(kTypes, type); }
std::string_view to_string(Op op) { return name_of(kOps, op); }
std::string_view to_string(TermOp op) { return name_of(kTermOps, op); }
std::string_view to_string(Form form) { return name_of(kForms, form); }

std::int64_t parse_i64(std::string_view text) {
  std::int64_t value = 0;
  const char* end = text.data() + text.size();
  auto [ptr, ec] = std::from_chars(text.data(), end, value);
  if (text.empty() || ec != std::errc{} || ptr != end) {
    throw Error("invalid i64 literal '" + std::string(text) + "'");
  }
  return value;
}

Module read_module(const Json& json) {
  if (text(json, "format") != "stella-ir") throw Error("not a stella-ir module");
  Module module;
  module.version = text(json, "version");
  module.profile = text(json, "profile");
  module.form = value_of(kForms, text(json, "form"), "form");
  if (module.form == Form::Functional) throw Error("functional input is not supported");
  module.exports = list(json, "exports");
  module.layouts = list(json, "layouts");
  module.frames = list(json, "frames");
  for (const auto& callable : list(json, "callables")) {
    module.callables.push_back(read_callable(callable, module.form));
  }
  return module;
}

Json write_callable(const Callable& fn, Form form) {
  Json json = Json::object();
  json["kind"] = fn.kind == Kind::Function ? "function" : "routine";
  json["name"] = fn.name;
  json["params"] = write_bindings(fn.params);
  if (fn.kind == Kind::Function) json["result"] = write_type(fn.result.value_or(Type::I64));
  if (form == Form::Cfg) json["locals"] = write_bindings(fn.locals);
  json["entry"] = fn.entry;
  Json blocks = Json::array();
  for (const auto& block : fn.blocks) blocks.push_back(write_block(block));
  json["blocks"] = std::move(blocks);
  return json;
}

Json write_module(const Module& module) {
  Json json = Json::object();
  json["format"] = "stella-ir";
  json["version"] = module.version;
  json["profile"] = module.profile;
  json["form"] = std::string(to_string(module.form));
  json["exports"] = module.exports;
  json["layouts"] = module.layouts;
  json["frames"] = module.frames;
  Json callables = Json::array();
  for (const auto& fn : module.callables) callables.push_back(write_callable(fn, module.form));
  json["callables"] = std::move(callables);
  return json;
}

}  // namespace ir
