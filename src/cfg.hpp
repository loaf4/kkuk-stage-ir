#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "ir.hpp"

namespace cfg {

struct Graph {
  std::vector<std::string> names;
  std::unordered_map<std::string, int> index;
  std::vector<std::vector<int>> succ;
  std::vector<std::vector<int>> pred;
  int entry = 0;

  int size() const { return static_cast<int>(names.size()); }
  int id(const std::string& name) const;
};

Graph build(const ir::Callable& fn);

std::vector<int> postorder(const Graph& g);
std::vector<int> reverse_postorder(const Graph& g);
std::vector<bool> reachable(const Graph& g);

struct DomTree {
  std::vector<int> idom;
  std::vector<std::vector<int>> children;
  std::vector<int> order;
  std::vector<int> enter;
  std::vector<int> leave;

  bool reachable(int block) const { return enter[block] >= 0; }
  bool dominates(int a, int b) const;
};

DomTree dominators(const Graph& g);
std::vector<std::vector<int>> frontiers(const Graph& g, const DomTree& tree);

bool remove_unreachable(ir::Callable& fn);

}  // namespace cfg
