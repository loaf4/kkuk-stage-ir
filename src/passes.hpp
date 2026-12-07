#pragma once

#include "ir.hpp"

namespace passes {

void build_ssa(ir::Callable& fn);
void sccp(ir::Callable& fn);
void dce(ir::Callable& fn);
void cse(ir::Callable& fn);
void lower_cfg(ir::Callable& fn);

}  // namespace passes
