#pragma once
#include <filesystem>
#include <string>

std::string compile_to_llir(const std::string& source);
void build_executable(const std::string& source,
                      const std::filesystem::path& output,
                      const std::filesystem::path* emit_ir = nullptr);
// Compile to a temp executable, run it, return the process exit code.
int run_program(const std::string& source);