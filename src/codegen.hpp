#pragma once
#include "types.hpp"
#include <string>

std::string emit_llir(const TypedProgram& typed, bool debug_trace = false);