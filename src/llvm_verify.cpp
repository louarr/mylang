#include "llvm_verify.hpp"
#include "diag.hpp"
#include <atomic>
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
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

std::string find_clang() {
  if (const char* env = std::getenv("MYLANG_CLANG")) {
    if (*env) return env;
  }
#ifdef _WIN32
  std::error_code ec;
  const char* cands[] = {
      "C:\\Program Files\\LLVM\\bin\\clang.exe",
      "C:\\bin\\llvm-mingw\\bin\\clang.exe",
      "C:\\llvm-mingw\\bin\\clang.exe",
      "C:\\msys64\\ucrt64\\bin\\clang.exe",
      "C:\\msys64\\mingw64\\bin\\clang.exe",
  };
  for (const char* p : cands) {
    if (fs::exists(p, ec) && !ec) return p;
  }
  if (const char* home = std::getenv("USERPROFILE")) {
    if (*home) {
      fs::path p = fs::path(home) / "bin" / "llvm-mingw" / "bin" / "clang.exe";
      if (fs::exists(p, ec) && !ec) return p.string();
    }
  }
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
  static std::atomic<unsigned long long> counter{0};
  unsigned long long seq = counter.fetch_add(1, std::memory_order_relaxed);
#ifdef _WIN32
  unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
#else
  unsigned long pid = static_cast<unsigned long>(getpid());
#endif
  std::string stem =
      "verify_" + std::to_string(pid) + "_" + std::to_string(seq);
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  fs::path ll_path = tmp_dir / (stem + ".ll");
  fs::path obj_path = tmp_dir / (stem + ".o");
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
  fs::remove(ll_path, ec);
  if (rc != 0)
    diag::fail(0, 0,
               "LLVM IR verification failed (clang exit " + std::to_string(rc) +
                   ")");
}