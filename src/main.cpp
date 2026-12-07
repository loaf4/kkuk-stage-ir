#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

#include "ir.hpp"
#include "passes.hpp"

namespace {

constexpr int kMaxRounds = 4;

void expect_form(const ir::Module& module, ir::Form form, std::string_view mode) {
  if (module.form == form) return;
  throw ir::Error(std::string(mode) + " expects " + std::string(ir::to_string(form)) + " input, got " +
                  std::string(ir::to_string(module.form)));
}

template <class Pass>
void each(ir::Module& module, Pass pass) {
  for (auto& fn : module.callables) pass(fn);
}

void optimise(ir::Callable& fn) {
  for (int round = 0; round < kMaxRounds; ++round) {
    const std::string before = ir::write_callable(fn, ir::Form::Ssa).dump();
    passes::sccp(fn);
    passes::cse(fn);
    passes::dce(fn);
    if (ir::write_callable(fn, ir::Form::Ssa).dump() == before) break;
  }
}

void run(std::string_view mode, ir::Module& module) {
  if (mode == "ssa") {
    expect_form(module, ir::Form::Cfg, mode);
    each(module, passes::build_ssa);
    module.form = ir::Form::Ssa;
  } else if (mode == "sccp") {
    expect_form(module, ir::Form::Ssa, mode);
    each(module, passes::sccp);
  } else if (mode == "dce") {
    expect_form(module, ir::Form::Ssa, mode);
    each(module, passes::dce);
  } else if (mode == "cse") {
    expect_form(module, ir::Form::Ssa, mode);
    each(module, passes::cse);
  } else if (mode == "lower-cfg") {
    expect_form(module, ir::Form::Ssa, mode);
    each(module, passes::lower_cfg);
    module.form = ir::Form::Cfg;
  } else if (mode == "pipeline-cfg") {
    expect_form(module, ir::Form::Cfg, mode);
    each(module, [](ir::Callable& fn) {
      passes::build_ssa(fn);
      optimise(fn);
      passes::lower_cfg(fn);
    });
  } else if (mode == "lower-functional" || mode == "pipeline-functional") {
    throw ir::Error(std::string(mode) + " is not implemented: this optimiser lowers to CFG");
  } else {
    throw ir::Error("unknown mode '" + std::string(mode) + "'");
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: stage2 MODE < input.json > output.json\n"
                 "modes: ssa sccp dce cse lower-cfg pipeline-cfg\n";
    return 2;
  }
  std::ios::sync_with_stdio(false);
  try {
    const std::string input{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
    ir::Module module = ir::read_module(ir::Json::parse(input));
    run(argv[1], module);
    std::cout << ir::write_module(module).dump() << '\n';
  } catch (const std::exception& error) {
    std::cerr << "stage2: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
