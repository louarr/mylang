#pragma once
#include <string>

// Syntax-check LLVM IR with the host clang driver (`clang -x ir -c`).
void verify_llir_or_throw(const std::string& ir);