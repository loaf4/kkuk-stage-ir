#include "copies.hpp"

#include <unordered_map>

std::vector<Move> sequentialize(std::vector<Move> moves,
                                const std::function<std::string(ir::Type)>& fresh) {
  std::erase_if(moves, [](const Move& m) { return m.src.is_var() && m.src.name == m.dst; });
  const std::size_t n = moves.size();

  std::unordered_map<std::string, std::size_t> writer;
  std::unordered_map<std::string, int> readers;
  for (std::size_t i = 0; i < n; ++i) {
    if (!writer.emplace(moves[i].dst, i).second) throw ir::Error("parallel copy writes '" + moves[i].dst + "' twice");
    if (moves[i].src.is_var()) ++readers[moves[i].src.name];
  }

  std::vector<char> done(n, 0);
  std::vector<std::size_t> ready;
  for (std::size_t i = 0; i < n; ++i) {
    if (readers[moves[i].dst] == 0) ready.push_back(i);
  }

  std::vector<Move> out;
  std::size_t emitted = 0;
  auto emit = [&](std::size_t i) {
    done[i] = 1;
    ++emitted;
    out.push_back(moves[i]);
    if (!moves[i].src.is_var()) return;
    const std::string& source = moves[i].src.name;
    if (--readers[source] > 0) return;
    auto it = writer.find(source);
    if (it != writer.end() && !done[it->second]) ready.push_back(it->second);
  };

  while (emitted < n) {
    while (!ready.empty()) {
      const std::size_t i = ready.back();
      ready.pop_back();
      if (!done[i]) emit(i);
    }
    if (emitted == n) break;

    std::size_t blocked = 0;
    while (done[blocked]) ++blocked;
    const std::string saved = fresh(moves[blocked].type);
    out.push_back({saved, ir::Operand::variable(moves[blocked].dst), moves[blocked].type});
    for (std::size_t j = 0; j < n; ++j) {
      if (!done[j] && moves[j].src.is_var() && moves[j].src.name == moves[blocked].dst) {
        moves[j].src = ir::Operand::variable(saved);
        ++readers[saved];
      }
    }
    readers[moves[blocked].dst] = 0;
    ready.push_back(blocked);
  }
  return out;
}
