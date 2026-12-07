#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bitset.hpp"
#include "cfg.hpp"
#include "names.hpp"
#include "passes.hpp"

namespace passes {
namespace {

struct Variables {
  std::vector<ir::Binding> list;
  std::unordered_map<std::string, int> ids;

  int size() const { return static_cast<int>(list.size()); }

  int of(const std::string& name) const {
    auto it = ids.find(name);
    if (it == ids.end()) throw ir::Error("undeclared variable '" + name + "'");
    return it->second;
  }

  void add(const ir::Binding& binding) {
    if (!ids.emplace(binding.name, size()).second) {
      throw ir::Error("variable '" + binding.name + "' is declared twice");
    }
    list.push_back(binding);
  }
};

Variables collect_variables(const ir::Callable& fn) {
  Variables vars;
  for (const auto& param : fn.params) vars.add(param);
  for (const auto& local : fn.locals) vars.add(local);
  return vars;
}

std::vector<Bitset> live_in(const ir::Callable& fn, const cfg::Graph& g, const Variables& vars) {
  const int n = g.size();
  const auto width = static_cast<std::size_t>(vars.size());
  std::vector<Bitset> use(n, Bitset(width));
  std::vector<Bitset> def(n, Bitset(width));
  std::vector<Bitset> in(n, Bitset(width));

  for (int b = 0; b < n; ++b) {
    auto read = [&](const ir::Operand& operand) {
      if (!operand.is_var()) return;
      const int v = vars.of(operand.name);
      if (!def[b].test(v)) use[b].set(v);
    };
    for (const auto& instr : fn.blocks[b].instrs) {
      for (const auto& arg : instr.args) read(arg);
      for (const auto& result : instr.results) def[b].set(vars.of(result.name));
    }
    for (const auto& arg : fn.blocks[b].term.args) read(arg);
  }

  const std::vector<int> order = cfg::postorder(g);
  for (bool changed = true; changed;) {
    changed = false;
    for (int b : order) {
      Bitset next(width);
      for (int s : g.succ[b]) next |= in[s];
      next.subtract(def[b]);
      next |= use[b];
      if (!(next == in[b])) {
        in[b] = std::move(next);
        changed = true;
      }
    }
  }
  return in;
}

}  // namespace

void build_ssa(ir::Callable& fn) {
  for (const auto& block : fn.blocks) {
    if (block.phi_count() > 0) throw ir::Error("phi in CFG input, block '" + block.name + "'");
  }
  cfg::remove_unreachable(fn);

  const cfg::Graph g = cfg::build(fn);
  const cfg::DomTree dom = cfg::dominators(g);
  const auto df = cfg::frontiers(g, dom);
  const Variables vars = collect_variables(fn);
  const int n = g.size();
  const int nv = vars.size();

  std::vector<std::vector<int>> def_blocks(nv);
  for (const auto& param : fn.params) def_blocks[vars.of(param.name)].push_back(g.entry);
  for (int b = 0; b < n; ++b) {
    for (const auto& instr : fn.blocks[b].instrs) {
      for (const auto& result : instr.results) {
        auto& blocks = def_blocks[vars.of(result.name)];
        if (blocks.empty() || blocks.back() != b) blocks.push_back(b);
      }
    }
  }

  const std::vector<Bitset> live = live_in(fn, g, vars);
  std::vector<std::vector<int>> phi_vars(n);
  std::vector<int> placed(n, -1);
  std::vector<int> queued(n, -1);
  for (int v = 0; v < nv; ++v) {
    std::vector<int> work = def_blocks[v];
    for (int b : work) queued[b] = v;
    while (!work.empty()) {
      const int x = work.back();
      work.pop_back();
      for (int y : df[x]) {
        if (placed[y] == v) continue;
        placed[y] = v;
        if (live[y].test(v)) phi_vars[y].push_back(v);
        if (queued[y] != v) {
          queued[y] = v;
          work.push_back(y);
        }
      }
    }
  }

  for (int b = 0; b < n; ++b) {
    if (phi_vars[b].empty()) continue;
    std::vector<ir::Instr> instrs;
    for (int v : phi_vars[b]) {
      ir::Instr phi;
      phi.op = ir::Op::Phi;
      phi.results = {vars.list[v]};
      instrs.push_back(std::move(phi));
    }
    for (auto& instr : fn.blocks[b].instrs) instrs.push_back(std::move(instr));
    fn.blocks[b].instrs = std::move(instrs);
  }

  NameGen names = value_names(fn);
  std::unordered_set<std::string> assigned;
  std::vector<std::vector<std::string>> stacks(nv);

  auto define = [&](int v) {
    const std::string& base = vars.list[v].name;
    std::string name = assigned.insert(base).second ? base : names.fresh(base);
    assigned.insert(name);
    stacks[v].push_back(name);
    return name;
  };
  auto current = [&](int v) -> const std::string& {
    if (stacks[v].empty()) {
      throw ir::Error("variable '" + vars.list[v].name + "' may be read before assignment");
    }
    return stacks[v].back();
  };
  auto rename_use = [&](ir::Operand& operand) {
    if (operand.is_var()) operand.name = current(vars.of(operand.name));
  };

  for (const auto& param : fn.params) {
    assigned.insert(param.name);
    stacks[vars.of(param.name)].push_back(param.name);
  }

  auto enter = [&](int b) {
    std::vector<int> pushed;
    ir::Block& block = fn.blocks[b];
    const std::size_t phis = phi_vars[b].size();
    for (std::size_t k = 0; k < phis; ++k) {
      const int v = phi_vars[b][k];
      block.instrs[k].results[0].name = define(v);
      pushed.push_back(v);
    }
    for (std::size_t i = phis; i < block.instrs.size(); ++i) {
      ir::Instr& instr = block.instrs[i];
      for (auto& arg : instr.args) rename_use(arg);
      for (auto& result : instr.results) {
        const int v = vars.of(result.name);
        result.name = define(v);
        pushed.push_back(v);
      }
    }
    for (auto& arg : block.term.args) rename_use(arg);
    for (int s : g.succ[b]) {
      for (std::size_t k = 0; k < phi_vars[s].size(); ++k) {
        fn.blocks[s].instrs[k].incoming.push_back(
            {block.name, ir::Operand::variable(current(phi_vars[s][k]))});
      }
    }
    return pushed;
  };

  struct Frame {
    int block;
    std::size_t next;
    std::vector<int> pushed;
  };
  std::vector<Frame> frames;
  frames.push_back({g.entry, 0, enter(g.entry)});
  while (!frames.empty()) {
    Frame& top = frames.back();
    const auto& kids = dom.children[top.block];
    if (top.next < kids.size()) {
      const int child = kids[top.next++];
      std::vector<int> pushed = enter(child);
      frames.push_back({child, 0, std::move(pushed)});
    } else {
      for (int v : top.pushed) stacks[v].pop_back();
      frames.pop_back();
    }
  }

  fn.locals.clear();
}

}  // namespace passes
