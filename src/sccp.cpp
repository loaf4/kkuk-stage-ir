#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "arith.hpp"
#include "cfg.hpp"
#include "passes.hpp"
#include "rewrite.hpp"

namespace passes {
namespace {

struct Value {
  enum class Kind { Bottom, Const, Top };

  Kind kind = Kind::Bottom;
  ir::Operand constant;

  static Value top() { return {Kind::Top, {}}; }
  static Value of(const ir::Operand& c) { return {Kind::Const, c}; }

  bool operator==(const Value& other) const {
    return kind == other.kind && (kind != Kind::Const || constant == other.constant);
  }
};

Value join(const Value& a, const Value& b) {
  if (a.kind == Value::Kind::Bottom) return b;
  if (b.kind == Value::Kind::Bottom) return a;
  if (a.kind == Value::Kind::Top || b.kind == Value::Kind::Top) return Value::top();
  return a.constant == b.constant ? a : Value::top();
}

class Propagator {
 public:
  explicit Propagator(ir::Callable& fn)
      : fn_(fn), graph_(cfg::build(fn)), executable_block_(fn.blocks.size(), 0) {
    for (const auto& param : fn.params) define(param.name, Value::top());
    for (const auto& block : fn.blocks) {
      for (const auto& instr : block.instrs) {
        for (const auto& result : instr.results) define(result.name, Value{});
      }
    }
    uses_.resize(values_.size());
    for (int b = 0; b < graph_.size(); ++b) {
      const auto& block = fn.blocks[b];
      for (int i = 0; i < static_cast<int>(block.instrs.size()); ++i) {
        ir::visit_operands(block.instrs[i], [&](const ir::Operand& operand) {
          if (operand.is_var()) uses_[id(operand.name)].push_back({b, i});
        });
      }
      for (const auto& arg : block.term.args) {
        if (arg.is_var()) uses_[id(arg.name)].push_back({b, -1});
      }
    }
  }

  void solve() {
    edge_work_.emplace_back(-1, graph_.entry);
    while (!edge_work_.empty() || !value_work_.empty()) {
      if (!edge_work_.empty()) {
        const auto [from, to] = edge_work_.back();
        edge_work_.pop_back();
        if (!executable_edges_.insert(key(from, to)).second) continue;
        const bool first = !executable_block_[to];
        executable_block_[to] = 1;
        const auto& instrs = fn_.blocks[to].instrs;
        for (int i = 0; i < static_cast<int>(instrs.size()); ++i) {
          if (first || instrs[i].is_phi()) visit(to, i);
        }
        if (first) visit_exit(to);
      } else {
        const int v = value_work_.back();
        value_work_.pop_back();
        for (const auto& use : uses_[v]) {
          if (!executable_block_[use.block]) continue;
          if (use.instr < 0) {
            visit_exit(use.block);
          } else {
            visit(use.block, use.instr);
          }
        }
      }
    }
  }

  void rewrite() {
    auto substitute = [&](ir::Operand& operand) {
      if (!operand.is_var()) return;
      const Value& value = values_[id(operand.name)];
      if (value.kind == Value::Kind::Const) operand = value.constant;
    };

    std::vector<ir::Block> blocks;
    for (int b = 0; b < graph_.size(); ++b) {
      if (!executable_block_[b]) continue;
      ir::Block& block = fn_.blocks[b];
      std::vector<ir::Instr> kept;
      for (auto& instr : block.instrs) {
        const bool pure = instr.is_phi() || ir::is_scalar(instr.op);
        if (pure && values_[id(instr.results.at(0).name)].kind == Value::Kind::Const) continue;
        ir::visit_operands(instr, substitute);
        kept.push_back(std::move(instr));
      }
      block.instrs = std::move(kept);
      for (auto& arg : block.term.args) substitute(arg);
      ir::Terminator& term = block.term;
      if (term.op == ir::TermOp::Branch && term.args.at(0).kind == ir::Operand::Kind::Bool) {
        std::string target = term.args[0].b ? term.then_block : term.else_block;
        term = ir::Terminator::jump(std::move(target));
      }
      blocks.push_back(std::move(block));
    }
    fn_.blocks = std::move(blocks);

    const cfg::Graph g = cfg::build(fn_);
    for (int b = 0; b < g.size(); ++b) {
      std::unordered_set<std::string> preds;
      for (int p : g.pred[b]) preds.insert(g.names[p]);
      for (auto& instr : fn_.blocks[b].instrs) {
        if (!instr.is_phi()) continue;
        std::erase_if(instr.incoming, [&](const ir::PhiInput& input) { return !preds.contains(input.pred); });
      }
    }
    remove_trivial_phis(fn_);
  }

 private:
  struct Use {
    int block;
    int instr;
  };

  static std::uint64_t key(int from, int to) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(from + 1)) << 32) |
           static_cast<std::uint32_t>(to);
  }

  void define(const std::string& name, Value value) {
    if (!ids_.emplace(name, static_cast<int>(values_.size())).second) {
      throw ir::Error("value '" + name + "' is defined twice");
    }
    values_.push_back(std::move(value));
  }

  int id(const std::string& name) const {
    auto it = ids_.find(name);
    if (it == ids_.end()) throw ir::Error("undefined value '" + name + "'");
    return it->second;
  }

  Value eval(const ir::Operand& operand) const {
    return operand.is_var() ? values_[id(operand.name)] : Value::of(operand);
  }

  bool executable(int from, int to) const { return executable_edges_.contains(key(from, to)); }

  void propose(int from, int to) {
    if (!executable(from, to)) edge_work_.emplace_back(from, to);
  }

  void raise(const std::string& name, const Value& value) {
    const int v = id(name);
    Value joined = join(values_[v], value);
    if (joined == values_[v]) return;
    values_[v] = std::move(joined);
    value_work_.push_back(v);
  }

  void visit(int b, int i) {
    const ir::Instr& instr = fn_.blocks[b].instrs[i];
    if (instr.is_phi()) {
      Value merged;
      for (const auto& input : instr.incoming) {
        if (executable(graph_.id(input.pred), b)) merged = join(merged, eval(input.value));
      }
      raise(instr.results[0].name, merged);
      return;
    }
    if (ir::is_effectful(instr.op)) {
      for (const auto& result : instr.results) raise(result.name, Value::top());
      return;
    }
    if (instr.op == ir::Op::Copy) {
      raise(instr.results[0].name, eval(instr.args[0]));
      return;
    }
    std::vector<ir::Operand> constants;
    bool top = false;
    bool bottom = false;
    for (const auto& arg : instr.args) {
      const Value value = eval(arg);
      if (value.kind == Value::Kind::Top) {
        top = true;
      } else if (value.kind == Value::Kind::Bottom) {
        bottom = true;
      } else {
        constants.push_back(value.constant);
      }
    }
    if (top) {
      raise(instr.results[0].name, Value::top());
    } else if (!bottom) {
      const auto folded = arith::fold(instr.op, constants);
      raise(instr.results[0].name, folded ? Value::of(*folded) : Value::top());
    }
  }

  void visit_exit(int b) {
    const ir::Terminator& term = fn_.blocks[b].term;
    if (term.op == ir::TermOp::Jump) {
      propose(b, graph_.id(term.target));
    } else if (term.op == ir::TermOp::Branch) {
      const Value condition = eval(term.args.at(0));
      const bool constant = condition.kind == Value::Kind::Const &&
                            condition.constant.kind == ir::Operand::Kind::Bool;
      if (condition.kind == Value::Kind::Top || (!constant && condition.kind == Value::Kind::Const)) {
        propose(b, graph_.id(term.then_block));
        propose(b, graph_.id(term.else_block));
      } else if (constant) {
        propose(b, graph_.id(condition.constant.b ? term.then_block : term.else_block));
      }
    }
  }

  ir::Callable& fn_;
  cfg::Graph graph_;
  std::unordered_map<std::string, int> ids_;
  std::vector<Value> values_;
  std::vector<std::vector<Use>> uses_;
  std::vector<char> executable_block_;
  std::unordered_set<std::uint64_t> executable_edges_;
  std::vector<std::pair<int, int>> edge_work_;
  std::vector<int> value_work_;
};

}  // namespace

void sccp(ir::Callable& fn) {
  Propagator propagator(fn);
  propagator.solve();
  propagator.rewrite();
}

}  // namespace passes
