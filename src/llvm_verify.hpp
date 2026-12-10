#pragma once
#include <string>

// Parse and verify LLVM IR; throws on invalid IR (uses LLVM C API when linked).
void verify_llir_or_throw(const std::string& ir);