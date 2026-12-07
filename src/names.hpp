#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>

#include "ir.hpp"

class NameGen {
 public:
  void reserve(const std::string& name) { used_.insert(name); }
  bool taken(const std::string& name) const { return used_.contains(name); }
  std::string fresh(const std::string& base);

 private:
  std::unordered_set<std::string> used_;
  std::unordered_map<std::string, unsigned> next_;
};

NameGen value_names(const ir::Callable& fn);
NameGen block_names(const ir::Callable& fn);
