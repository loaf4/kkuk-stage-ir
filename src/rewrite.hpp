#pragma once

#include <string>
#include <unordered_map>
#include <utility>

#include "ir.hpp"

class Replacements {
 public:
  void set(const std::string& name, ir::Operand value) { map_[name] = std::move(value); }
  bool empty() const { return map_.empty(); }
  ir::Operand resolve(ir::Operand operand) const;
  void apply(ir::Callable& fn) const;

 private:
  std::unordered_map<std::string, ir::Operand> map_;
};

bool remove_trivial_phis(ir::Callable& fn);
