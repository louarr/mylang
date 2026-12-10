#include "llvm_verify.hpp"
#include "diag.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

std::string find_clang() {
  if (const char* env = std::getenv("MYLANG_CLANG")) return env;
#ifdef _WIN32
  const char* def = "C:\\Program Files\\LLVM\\bin\\clang.exe";
  if (fs::exists(def)) return def;
#endif
  return "clang";
}

#ifdef _WIN32
int run_process(const std::string& exe, const std::vector<std::string>& args) {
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
    diag::fail(0, 0, "failed to launch " + exe);
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return static_cast<int>(code);
}
#else
int run_process(const std::string& exe, const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " \"" << a << "\"";
  return std::system(cmd.str().c_str());
}
#endif

}  // namespace

void verify_llir_or_throw(const std::string& ir) {
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  fs::path ll_path = tmp_dir / "verify.ll";
  fs::path obj_path = tmp_dir / "verify.o";
  {
    std::ofstream out(ll_path);
    out << ir;
  }

  std::string clang = find_clang();
  int rc = run_process(
      clang, {"-x", "ir", "-c", "-Wno-override-module", "-o", obj_path.string(),
              ll_path.string()});
  std::error_code ec;
  fs::remove(obj_path, ec);
  if (rc != 0)
    diag::fail(0, 0,
               "LLVM IR verification failed (clang exit " + std::to_string(rc) +
                   ")");
}