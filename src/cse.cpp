#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cfg.hpp"
#include "passes.hpp"
#include "rewrite.hpp"

namespace passes {
namespace {

bool commutative(ir::Op op) {
  switch (op) {
    case ir::Op::Add:
    case ir::Op::Mul:
    case ir::Op::Eq:
    case ir::Op::Ne:
    case ir::Op::And:
    case ir::Op::Or:
    case ir::Op::Xor:
      return true;
    default:
      return false;
  }
}

bool numbered(ir::Op op) { return ir::is_scalar(op) && op != ir::Op::Copy; }

std::string number(const ir::Operand& operand) {
  switch (operand.kind) {
    case ir::Operand::Kind::Var:
      return "%" + operand.name;
    case ir::Operand::Kind::I64:
      return std::to_string(operand.i64);
    case ir::Operand::Kind::Bool:
      return operand.b ? "true" : "false";
  }
  return {};
}

std::string key_of(const ir::Instr& instr) {
  std::vector<std::string> parts;
  for (const auto& arg : instr.args) parts.push_back(number(arg));
  if (commutative(instr.op) && parts.size() == 2 && parts[1] < parts[0]) std::swap(parts[0], parts[1]);
  std::string key(ir::to_string(instr.op));
  key += ':';
  key += ir::to_string(instr.results.at(0).type);
  for (const auto& part : parts) {
    key += ' ';
    key += part;
  }
  return key;
}

}  // namespace

void cse(ir::Callable& fn) {
  const cfg::Graph g = cfg::build(fn);
  const cfg::DomTree dom = cfg::dominators(g);
  Replacements replacements;
  std::unordered_map<std::string, std::string> available;

  auto enter = [&](int b) {
    std::vector<std::string> added;
    ir::Block& block = fn.blocks[b];
    std::vector<ir::Instr> kept;
    kept.reserve(block.instrs.size());
    for (auto& instr : block.instrs) {
      ir::visit_operands(instr, [&](ir::Operand& operand) { operand = replacements.resolve(operand); });
      if (instr.op == ir::Op::Copy) {
        replacements.set(instr.results.at(0).name, instr.args.at(0));
        continue;
      }
      if (numbered(instr.op)) {
        std::string key = key_of(instr);
        auto [it, inserted] = available.emplace(key, instr.results.at(0).name);
        if (!inserted) {
          replacements.set(instr.results[0].name, ir::Operand::variable(it->second));
          continue;
        }
        added.push_back(std::move(key));
      }
      kept.push_back(std::move(instr));
    }
    block.instrs = std::move(kept);
    for (auto& arg : block.term.args) arg = replacements.resolve(arg);
    return added;
  };

  struct Frame {
    int block;
    std::size_t next;
    std::vector<std::string> added;
  };
  std::vector<Frame> frames;
  frames.push_back({g.entry, 0, enter(g.entry)});
  while (!frames.empty()) {
    Frame& top = frames.back();
    const auto& kids = dom.children[top.block];
    if (top.next < kids.size()) {
      const int child = kids[top.next++];
      std::vector<std::string> added = enter(child);
      frames.push_back({child, 0, std::move(added)});
    } else {
      for (const auto& key : top.added) available.erase(key);
      frames.pop_back();
    }
  }

  replacements.apply(fn);
}

}  // namespace passes
