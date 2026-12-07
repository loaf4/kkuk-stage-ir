#include "names.hpp"

std::string NameGen::fresh(const std::string& base) {
  if (used_.insert(base).second) return base;
  unsigned& next = next_[base];
  for (;;) {
    std::string candidate = base + "_" + std::to_string(++next);
    if (used_.insert(candidate).second) return candidate;
  }
}

NameGen value_names(const ir::Callable& fn) {
  NameGen names;
  for (const auto& param : fn.params) names.reserve(param.name);
  for (const auto& local : fn.locals) names.reserve(local.name);
  for (const auto& block : fn.blocks) {
    for (const auto& instr : block.instrs) {
      for (const auto& result : instr.results) names.reserve(result.name);
    }
  }
  return names;
}

NameGen block_names(const ir::Callable& fn) {
  NameGen names;
  for (const auto& block : fn.blocks) names.reserve(block.name);
  return names;
}
