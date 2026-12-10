#pragma once
#include "ast.hpp"

// Monomorphizes all generic structs, enums, functions, and methods in `program`
// into concrete AST definitions before typechecking and LLVM codegen.
void monomorphize(Program& program);
