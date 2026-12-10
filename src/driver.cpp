#include "driver.hpp"
#include "codegen.hpp"
#include "parser.hpp"
#include "types.hpp"
#include <cstdlib>
#include <fstream>
#include <set>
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

static std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open " + p.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

static std::string find_clang() {
  if (const char* env = std::getenv("MYLANG_CLANG")) return env;
#ifdef _WIN32
  const char* def = "C:\\Program Files\\LLVM\\bin\\clang.exe";
  if (fs::exists(def)) return def;
#endif
  return "clang";
}

#ifdef _WIN32
static int run_process(const std::string& exe,
                       const std::vector<std::string>& args) {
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
static int run_process(const std::string& exe,
                       const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " \"" << a << "\"";
  return std::system(cmd.str().c_str());
}
#endif

static fs::path resolve_import(const fs::path& base_dir,
                               const std::string& spec) {
  fs::path p(spec);
  if (p.extension() != ".myl") p = fs::path(spec + ".myl");
  if (p.is_relative()) p = base_dir / p;
  p = fs::weakly_canonical(p);
  if (!fs::exists(p))
    throw std::runtime_error("import not found: " + p.string());
  return p;
}

static void append_program(Program& dst, Program src, const fs::path& from) {
  for (auto& s : src.structs) {
    for (auto& existing : dst.structs) {
      if (existing.name == s.name)
        throw std::runtime_error("duplicate struct '" + s.name +
                                 "' while loading " + from.string());
    }
    dst.structs.push_back(std::move(s));
  }
  for (auto& f : src.funcs) {
    for (auto& existing : dst.funcs) {
      if (existing.name == f.name)
        throw std::runtime_error("duplicate function '" + f.name +
                                 "' while loading " + from.string());
    }
    dst.funcs.push_back(std::move(f));
  }
}

static void load_recursive(const fs::path& file, Program& out,
                         std::set<fs::path>& visited) {
  fs::path canon = fs::weakly_canonical(file);
  if (visited.count(canon))
    throw std::runtime_error("import cycle involving " + canon.string());
  visited.insert(canon);

  Program local = parse(read_file(canon));
  fs::path base = canon.parent_path();

  for (const auto& imp : local.imports) {
    fs::path child = resolve_import(base, imp);
    load_recursive(child, out, visited);
  }

  append_program(out, std::move(local), canon);
}

Program load_program(const fs::path& entry) {
  Program out;
  std::set<fs::path> visited;
  load_recursive(entry, out, visited);
  return out;
}

std::string compile_program(Program& program) {
  TypedProgram typed = typecheck(program);
  return emit_llir(typed);
}

void check_program(const fs::path& entry) {
  Program p = load_program(entry);
  (void)typecheck(p);
}

std::string compile_to_llir_file(const fs::path& entry) {
  Program p = load_program(entry);
  return compile_program(p);
}

void build_executable_from_file(const fs::path& entry, const fs::path& output,
                                const fs::path* emit_ir) {
  std::string llir = compile_to_llir_file(entry);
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

int run_program_file(const fs::path& entry) {
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
#ifdef _WIN32
  fs::path exe = tmp_dir / "run.exe";
#else
  fs::path exe = tmp_dir / "run";
#endif
  build_executable_from_file(entry, exe, nullptr);
  return run_process(exe.string(), {});
}