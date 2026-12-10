#include "driver.hpp"
#include "codegen.hpp"
#include "parser.hpp"
#include "types.hpp"
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

static std::string find_clang() {
  if (const char* env = std::getenv("MYLANG_CLANG")) return env;
#ifdef _WIN32
  const char* def = "C:\\Program Files\\LLVM\\bin\\clang.exe";
  if (fs::exists(def)) return def;
#endif
  return "clang";
}

#ifdef _WIN32
static int run_process(const std::string& exe, const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " \"" << a << "\"";
  std::string cmdline = cmd.str();

  STARTUPINFOA si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::vector<char> buf(cmdline.begin(), cmdline.end());
  buf.push_back('\0');
  if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr,
                      nullptr, &si, &pi)) {
    throw std::runtime_error("failed to launch " + exe);
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return static_cast<int>(code);
}
#else
static int run_process(const std::string& exe, const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " \"" << a << "\"";
  return std::system(cmd.str().c_str());
}
#endif

std::string compile_to_llir(const std::string& source) {
  Program prog = parse(source);
  TypedProgram typed = typecheck(prog);
  return emit_llir(typed);
}

void build_executable(const std::string& source, const fs::path& output,
                      const fs::path* emit_ir) {
  std::string llir = compile_to_llir(source);
  if (emit_ir) {
    std::ofstream out(*emit_ir);
    out << llir;
  }

  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  fs::path ll_path = tmp_dir / "out.ll";
  {
    std::ofstream out(ll_path);
    out << llir;
  }

  std::string clang = find_clang();
  int rc = run_process(
      clang, {ll_path.string(), "-O2", "-Wno-override-module", "-o",
              output.string()});
  if (rc != 0)
    throw std::runtime_error("clang failed while linking executable (exit " +
                             std::to_string(rc) + ")");
}

int run_program(const std::string& source) {
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
#ifdef _WIN32
  fs::path exe = tmp_dir / "run.exe";
#else
  fs::path exe = tmp_dir / "run";
#endif
  build_executable(source, exe, nullptr);
  return run_process(exe.string(), {});
}