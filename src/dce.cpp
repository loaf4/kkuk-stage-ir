#include <string>
#include <unordered_map>
#include <vector>

#include "passes.hpp"

namespace passes {
namespace {

bool is_root(const ir::Instr& instr) {
  if (ir::is_effectful(instr.op)) return true;
  if (instr.op == ir::Op::Div || instr.op == ir::Op::Rem) {
    const ir::Operand& divisor = instr.args.at(1);
    return !(divisor.kind == ir::Operand::Kind::I64 && divisor.i64 != 0);
  }
  return false;
}

}  // namespace

void dce(ir::Callable& fn) {
  struct Site {
    std::size_t block;
    std::size_t instr;
  };

  std::unordered_map<std::string, Site> defs;
  std::vector<std::vector<char>> live(fn.blocks.size());
  for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
    const auto& instrs = fn.blocks[b].instrs;
    live[b].assign(instrs.size(), 0);
    for (std::size_t i = 0; i < instrs.size(); ++i) {
      for (const auto& result : instrs[i].results) defs.emplace(result.name, Site{b, i});
    }
  }

  std::vector<Site> work;
  auto mark = [&](Site site) {
    if (live[site.block][site.instr]) return;
    live[site.block][site.instr] = 1;
    work.push_back(site);
  };
  auto need = [&](const ir::Operand& operand) {
    if (!operand.is_var()) return;
    auto it = defs.find(operand.name);
    if (it != defs.end()) mark(it->second);
  };

  for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
    const auto& block = fn.blocks[b];
    for (std::size_t i = 0; i < block.instrs.size(); ++i) {
      if (is_root(block.instrs[i])) mark({b, i});
    }
    for (const auto& arg : block.term.args) need(arg);
  }

  while (!work.empty()) {
    const Site site = work.back();
    work.pop_back();
    ir::visit_operands(fn.blocks[site.block].instrs[site.instr], need);
  }

  for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
    auto& instrs = fn.blocks[b].instrs;
    std::vector<ir::Instr> kept;
    kept.reserve(instrs.size());
    for (std::size_t i = 0; i < instrs.size(); ++i) {
      if (live[b][i]) kept.push_back(std::move(instrs[i]));
    }
    instrs = std::move(kept);
  }
}

}  // namespace passes
