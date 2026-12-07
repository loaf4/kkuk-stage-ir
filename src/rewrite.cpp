#include "rewrite.hpp"

#include <optional>
#include <unordered_set>

ir::Operand Replacements::resolve(ir::Operand operand) const {
  while (operand.is_var()) {
    auto it = map_.find(operand.name);
    if (it == map_.end()) break;
    operand = it->second;
  }
  return operand;
}

void Replacements::apply(ir::Callable& fn) const {
  if (map_.empty()) return;
  for (auto& block : fn.blocks) {
    ir::visit_operands(block, [&](ir::Operand& operand) { operand = resolve(operand); });
  }
}

bool remove_trivial_phis(ir::Callable& fn) {
  Replacements replacements;
  std::unordered_set<std::string> removed;
  for (bool changed = true; changed;) {
    changed = false;
    for (const auto& block : fn.blocks) {
      for (std::size_t i = 0; i < block.phi_count(); ++i) {
        const ir::Instr& phi = block.instrs[i];
        const std::string& self = phi.results[0].name;
        if (removed.contains(self)) continue;
        std::optional<ir::Operand> unique;
        bool trivial = true;
        for (const auto& input : phi.incoming) {
          const ir::Operand value = replacements.resolve(input.value);
          if (value.is_var() && value.name == self) continue;
          if (!unique) {
            unique = value;
          } else if (!(*unique == value)) {
            trivial = false;
            break;
          }
        }
        if (trivial && unique) {
          replacements.set(self, *unique);
          removed.insert(self);
          changed = true;
        }
      }
    }
  }
  if (removed.empty()) return false;
  for (auto& block : fn.blocks) {
    std::erase_if(block.instrs, [&](const ir::Instr& instr) {
      return instr.is_phi() && removed.contains(instr.results[0].name);
    });
  }
  replacements.apply(fn);
  return true;
}
