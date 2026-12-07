#include "cfg.hpp"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace cfg {

int Graph::id(const std::string& name) const {
  auto it = index.find(name);
  if (it == index.end()) throw ir::Error("unknown block '" + name + "'");
  return it->second;
}

Graph build(const ir::Callable& fn) {
  Graph g;
  const int n = static_cast<int>(fn.blocks.size());
  g.names.reserve(n);
  g.succ.assign(n, {});
  g.pred.assign(n, {});
  for (int b = 0; b < n; ++b) {
    const auto& name = fn.blocks[b].name;
    if (!g.index.emplace(name, b).second) throw ir::Error("duplicate block '" + name + "'");
    g.names.push_back(name);
  }
  for (int b = 0; b < n; ++b) {
    for (const auto& target : fn.blocks[b].term.successors()) {
      const int s = g.id(target);
      g.succ[b].push_back(s);
      g.pred[s].push_back(b);
    }
  }
  g.entry = g.id(fn.entry);
  return g;
}

std::vector<int> postorder(const Graph& g) {
  std::vector<int> order;
  std::vector<char> seen(g.size(), 0);
  std::vector<std::pair<int, std::size_t>> stack{{g.entry, 0}};
  seen[g.entry] = 1;
  while (!stack.empty()) {
    const int b = stack.back().first;
    std::size_t& next = stack.back().second;
    if (next < g.succ[b].size()) {
      const int s = g.succ[b][next++];
      if (!seen[s]) {
        seen[s] = 1;
        stack.emplace_back(s, 0);
      }
    } else {
      order.push_back(b);
      stack.pop_back();
    }
  }
  return order;
}

std::vector<int> reverse_postorder(const Graph& g) {
  std::vector<int> order = postorder(g);
  std::reverse(order.begin(), order.end());
  return order;
}

std::vector<bool> reachable(const Graph& g) {
  std::vector<bool> out(g.size(), false);
  for (int b : postorder(g)) out[b] = true;
  return out;
}

bool DomTree::dominates(int a, int b) const {
  if (!reachable(a) || !reachable(b)) return false;
  return enter[a] <= enter[b] && leave[b] <= leave[a];
}

DomTree dominators(const Graph& g) {
  const int n = g.size();
  DomTree tree;
  tree.order = reverse_postorder(g);
  std::vector<int> rank(n, -1);
  for (int i = 0; i < static_cast<int>(tree.order.size()); ++i) rank[tree.order[i]] = i;

  std::vector<int> idom(n, -1);
  idom[g.entry] = g.entry;
  auto intersect = [&](int a, int b) {
    while (a != b) {
      while (rank[a] > rank[b]) a = idom[a];
      while (rank[b] > rank[a]) b = idom[b];
    }
    return a;
  };
  for (bool changed = true; changed;) {
    changed = false;
    for (int b : tree.order) {
      if (b == g.entry) continue;
      int candidate = -1;
      for (int p : g.pred[b]) {
        if (idom[p] == -1) continue;
        candidate = candidate == -1 ? p : intersect(p, candidate);
      }
      if (candidate != idom[b]) {
        idom[b] = candidate;
        changed = true;
      }
    }
  }
  idom[g.entry] = -1;

  tree.idom = idom;
  tree.children.assign(n, {});
  for (int b : tree.order) {
    if (idom[b] >= 0) tree.children[idom[b]].push_back(b);
  }

  tree.enter.assign(n, -1);
  tree.leave.assign(n, -1);
  int clock = 0;
  std::vector<std::pair<int, std::size_t>> stack{{g.entry, 0}};
  tree.enter[g.entry] = clock++;
  while (!stack.empty()) {
    const int b = stack.back().first;
    std::size_t& next = stack.back().second;
    if (next < tree.children[b].size()) {
      const int c = tree.children[b][next++];
      tree.enter[c] = clock++;
      stack.emplace_back(c, 0);
    } else {
      tree.leave[b] = clock++;
      stack.pop_back();
    }
  }
  return tree;
}

std::vector<std::vector<int>> frontiers(const Graph& g, const DomTree& tree) {
  std::vector<std::vector<int>> df(g.size());
  for (int b : tree.order) {
    std::vector<int> preds;
    for (int p : g.pred[b]) {
      if (tree.reachable(p)) preds.push_back(p);
    }
    if (preds.size() < 2) continue;
    for (int p : preds) {
      for (int runner = p; runner != tree.idom[b]; runner = tree.idom[runner]) {
        if (df[runner].empty() || df[runner].back() != b) df[runner].push_back(b);
      }
    }
  }
  return df;
}

bool remove_unreachable(ir::Callable& fn) {
  const Graph g = build(fn);
  const std::vector<bool> live = reachable(g);
  if (std::all_of(live.begin(), live.end(), [](bool x) { return x; })) return false;

  std::unordered_set<std::string> kept;
  std::vector<ir::Block> blocks;
  for (int b = 0; b < g.size(); ++b) {
    if (!live[b]) continue;
    kept.insert(fn.blocks[b].name);
    blocks.push_back(std::move(fn.blocks[b]));
  }
  for (auto& block : blocks) {
    for (auto& instr : block.instrs) {
      if (!instr.is_phi()) continue;
      std::erase_if(instr.incoming, [&](const ir::PhiInput& input) { return !kept.contains(input.pred); });
    }
  }
  fn.blocks = std::move(blocks);
  return true;
}

}  // namespace cfg
