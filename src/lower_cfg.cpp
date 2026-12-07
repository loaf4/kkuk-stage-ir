#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "cfg.hpp"
#include "copies.hpp"
#include "names.hpp"
#include "passes.hpp"

namespace passes {
namespace {

void split_critical_edges(ir::Callable& fn, NameGen& names) {
  const cfg::Graph g = cfg::build(fn);
  std::vector<ir::Block> added;
  for (int b = 0; b < g.size(); ++b) {
    if (fn.blocks[b].phi_count() == 0) continue;
    for (int p : g.pred[b]) {
      if (g.succ[p].size() < 2) continue;
      const std::string from = fn.blocks[p].name;
      const std::string to = fn.blocks[b].name;
      const std::string middle = names.fresh(from + "_" + to);
      fn.blocks[p].term.retarget(to, middle);
      for (std::size_t i = 0; i < fn.blocks[b].phi_count(); ++i) {
        if (ir::PhiInput* input = fn.blocks[b].instrs[i].input_from(from)) input->pred = middle;
      }
      added.push_back({middle, {}, ir::Terminator::jump(to)});
    }
  }
  for (auto& block : added) fn.blocks.push_back(std::move(block));
}

}  // namespace

void lower_cfg(ir::Callable& fn) {
  cfg::remove_unreachable(fn);
  NameGen blocks = block_names(fn);
  NameGen values = value_names(fn);
  split_critical_edges(fn, blocks);

  const cfg::Graph g = cfg::build(fn);
  auto temp = [&](ir::Type) { return values.fresh("tmp"); };
  for (int b = 0; b < g.size(); ++b) {
    const std::size_t phis = fn.blocks[b].phi_count();
    if (phis == 0) continue;
    for (int p : g.pred[b]) {
      const std::string& pred = fn.blocks[p].name;
      std::vector<Move> moves;
      for (std::size_t i = 0; i < phis; ++i) {
        const ir::Instr& phi = fn.blocks[b].instrs[i];
        const ir::PhiInput* input = phi.input_from(pred);
        if (!input) {
          throw ir::Error("phi '" + phi.results[0].name + "' has no input from '" + pred + "'");
        }
        moves.push_back({phi.results[0].name, input->value, phi.results[0].type});
      }
      for (auto& move : sequentialize(std::move(moves), temp)) {
        ir::Instr copy;
        copy.op = ir::Op::Copy;
        copy.args = {std::move(move.src)};
        copy.results = {{std::move(move.dst), move.type}};
        fn.blocks[p].instrs.push_back(std::move(copy));
      }
    }
  }

  for (auto& block : fn.blocks) {
    std::erase_if(block.instrs, [](const ir::Instr& instr) { return instr.is_phi(); });
  }

  std::unordered_set<std::string> declared;
  for (const auto& param : fn.params) declared.insert(param.name);
  fn.locals.clear();
  for (const auto& block : fn.blocks) {
    for (const auto& instr : block.instrs) {
      for (const auto& result : instr.results) {
        if (declared.insert(result.name).second) fn.locals.push_back(result);
      }
    }
  }
}

}  // namespace passes
