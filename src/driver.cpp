#include "driver.hpp"
#include "codegen.hpp"
#include "diag.hpp"
#include "llvm_verify.hpp"
#include "monomorph.hpp"
#include "parser.hpp"
#include "types.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#ifndef MYLANG_RT_C
#define MYLANG_RT_C ""
#endif

#ifndef MYLANG_LIB_DIR
#define MYLANG_LIB_DIR ""
#endif

static fs::path runtime_c_file() {
  fs::path p(MYLANG_RT_C);
  if (!p.empty() && fs::exists(p)) return fs::weakly_canonical(p);
  diag::fail(0, 0, "mylang runtime source not found; rebuild mylangc with CMake");
}

static std::unordered_map<std::string, std::string> g_source_overlays;
static std::vector<fs::path> g_extra_lib_paths;
static std::vector<fs::path> g_manifest_lib_paths;

static std::string trim_ascii(const std::string& s) {
  size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

static std::string strip_toml_comment(const std::string& line) {
  bool in_str = false;
  bool esc = false;
  for (size_t i = 0; i < line.size(); ++i) {
    char c = line[i];
    if (in_str) {
      if (esc) {
        esc = false;
      } else if (c == '\\') {
        esc = true;
      } else if (c == '"') {
        in_str = false;
      }
    } else {
      if (c == '"') {
        in_str = true;
      } else if (c == '#') {
        return line.substr(0, i);
      }
    }
  }
  return line;
}

static std::string unquote_toml_str(const std::string& raw) {
  std::string s = trim_ascii(raw);
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
    std::string out;
    for (size_t i = 1; i + 1 < s.size(); ++i) {
      if (s[i] == '\\' && i + 2 < s.size()) {
        char nx = s[++i];
        if (nx == 'n') out.push_back('\n');
        else if (nx == 'r') out.push_back('\r');
        else if (nx == 't') out.push_back('\t');
        else out.push_back(nx);
      } else {
        out.push_back(s[i]);
      }
    }
    return out;
  }
  if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

static std::vector<std::string> parse_toml_str_array(const std::string& raw) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < raw.size()) {
    while (i < raw.size() && raw[i] != '"' && raw[i] != '\'') ++i;
    if (i >= raw.size()) break;
    char q = raw[i++];
    std::string item;
    while (i < raw.size()) {
      char c = raw[i++];
      if (q == '"' && c == '\\' && i < raw.size()) {
        item.push_back(raw[i++]);
      } else if (c == q) {
        break;
      } else {
        item.push_back(c);
      }
    }
    if (!item.empty()) out.push_back(std::move(item));
  }
  return out;
}

ProjectManifest find_and_load_manifest(const fs::path& start_path) {
  ProjectManifest m;
  std::error_code ec;
  fs::path dir = start_path.empty() ? fs::current_path(ec) : start_path;
  if (!dir.empty() && !fs::is_directory(dir, ec)) {
    dir = dir.parent_path();
  }
  if (dir.empty()) return m;
  dir = fs::weakly_canonical(dir, ec);

  fs::path found_file;
  for (int depth = 0; depth < 16 && !dir.empty(); ++depth) {
    fs::path cand = dir / "mylang.toml";
    if (fs::exists(cand, ec) && !fs::is_directory(cand, ec)) {
      found_file = cand;
      break;
    }
    fs::path parent = dir.parent_path();
    if (parent.empty() || parent == dir) break;
    dir = parent;
  }
  if (found_file.empty()) return m;

  std::ifstream in(found_file, std::ios::binary);
  if (!in) return m;

  m.found = true;
  m.manifest_path = found_file;
  m.root_dir = found_file.parent_path();

  std::string section;
  std::string line;
  std::string pending_key;
  std::string pending_val;
  auto apply_kv = [&](const std::string& key, const std::string& val) {
    if (!section.empty() && section != "project" && section != "build") return;
    if (key == "name") m.name = unquote_toml_str(val);
    else if (key == "version") m.version = unquote_toml_str(val);
    else if (key == "entry") m.entry = unquote_toml_str(val);
    else if (key == "output") m.output = unquote_toml_str(val);
    else if (key == "gui") m.gui = (trim_ascii(val) == "true");
    else if (key == "debug") m.debug = (trim_ascii(val) == "true");
    else if (key == "dynamic_crt") m.dynamic_crt = (trim_ascii(val) == "true");
    else if (key == "optimize_size" || key == "size") m.optimize_size = (trim_ascii(val) == "true");
    else if (key == "verbose") m.verbose = (trim_ascii(val) == "true");
    else if (key == "toolchain") m.toolchain = unquote_toml_str(val);
    else if (key == "clang") m.clang = unquote_toml_str(val);
    else if (key == "lib_paths") m.lib_paths = parse_toml_str_array(val);
    else if (key == "assets") m.assets = parse_toml_str_array(val);
  };

  while (std::getline(in, line)) {
    std::string clean = trim_ascii(strip_toml_comment(line));
    if (clean.empty()) continue;
    if (!pending_key.empty()) {
      pending_val += " " + clean;
      if (clean.find(']') != std::string::npos) {
        apply_kv(pending_key, pending_val);
        pending_key.clear();
        pending_val.clear();
      }
      continue;
    }
    if (clean.front() == '[' && clean.back() == ']') {
      section = trim_ascii(clean.substr(1, clean.size() - 2));
      continue;
    }
    auto eq = clean.find('=');
    if (eq == std::string::npos) continue;
    std::string key = trim_ascii(clean.substr(0, eq));
    std::string val = trim_ascii(clean.substr(eq + 1));
    if (!val.empty() && val.front() == '[' && val.find(']') == std::string::npos) {
      pending_key = key;
      pending_val = val;
      continue;
    }
    apply_kv(key, val);
  }
  return m;
}

void add_lib_search_path(const fs::path& dir) {
  if (!dir.empty()) g_extra_lib_paths.push_back(dir);
}

void clear_lib_search_paths() {
  g_extra_lib_paths.clear();
}

static void append_env_paths(std::vector<fs::path>& roots, const char* var_name) {
  const char* val = std::getenv(var_name);
  if (!val || !val[0]) return;
#ifdef _WIN32
  const char sep = ';';
#else
  const char sep = ':';
#endif
  std::string s(val);
  size_t start = 0;
  while (start <= s.size()) {
    size_t pos = s.find(sep, start);
    std::string part =
        (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
    if (!part.empty()) roots.emplace_back(part);
    if (pos == std::string::npos) break;
    start = pos + 1;
  }
}

static fs::path executable_dir();

static std::vector<fs::path> collect_lib_roots() {
  std::vector<fs::path> roots;
  for (const auto& p : g_extra_lib_paths) roots.push_back(p);
  for (const auto& p : g_manifest_lib_paths) roots.push_back(p);
  append_env_paths(roots, "MYLANG_PATH");
  append_env_paths(roots, "MYLANG_LIB_DIR");
  if (MYLANG_LIB_DIR[0] != '\0') roots.emplace_back(MYLANG_LIB_DIR);
  fs::path exe_d = executable_dir();
  if (!exe_d.empty()) {
    roots.push_back(exe_d / "lib");
    roots.push_back(exe_d.parent_path() / "lib");
  }
  return roots;
}

static std::string overlay_key(const fs::path& p) {
  std::error_code ec;
  fs::path canon = fs::weakly_canonical(p, ec);
  std::string s = (ec ? p : canon).lexically_normal().string();
#ifdef _WIN32
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
#endif
  return s;
}

static bool has_source_overlay(const fs::path& p) {
  return g_source_overlays.find(overlay_key(p)) != g_source_overlays.end();
}

void set_source_overlay(const fs::path& path, const std::string& text) {
  g_source_overlays[overlay_key(path)] = text;
}

void clear_source_overlay(const fs::path& path) {
  g_source_overlays.erase(overlay_key(path));
}

void clear_all_source_overlays() {
  g_source_overlays.clear();
}

static std::string read_file(const fs::path& p) {
  auto it = g_source_overlays.find(overlay_key(p));
  if (it != g_source_overlays.end()) return it->second;
  std::ifstream in(p, std::ios::binary);
  if (!in) diag::fail(0, 0, "cannot open " + p.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

static std::string spec_to_path(const std::string& spec) {
  std::string s = spec;
  for (char& c : s) {
    if (c == '.') c = '/';
  }
  return s;
}

static std::string module_name_from_spec(const std::string& spec) {
  auto pos = spec.rfind('.');
  if (pos == std::string::npos) return spec;
  return spec.substr(pos + 1);
}

static bool env_flag_enabled(const char* name) {
  const char* v = std::getenv(name);
  if (!v || !*v) return false;
  std::string s = trim_ascii(v);
  return !s.empty() && s != "0" && s != "false" && s != "FALSE";
}

static std::string clang_target_triple(const std::string& clang_exe) {
#ifdef _WIN32
  std::string cmd = "\"" + clang_exe + "\" -dumpmachine 2>NUL";
  FILE* fp = _popen(cmd.c_str(), "r");
#else
  std::string cmd = "'" + clang_exe + "' -dumpmachine 2>/dev/null";
  FILE* fp = popen(cmd.c_str(), "r");
#endif
  if (!fp) return "";
  char buf[256];
  std::string out;
  while (std::fgets(buf, sizeof(buf), fp)) out += buf;
#ifdef _WIN32
  _pclose(fp);
#else
  pclose(fp);
#endif
  return trim_ascii(out);
}

static bool is_mingw_triple(const std::string& triple) {
  return triple.find("mingw") != std::string::npos ||
         triple.find("windows-gnu") != std::string::npos;
}

static std::string resolve_clang(const std::string& toolchain,
                                 const std::string& clang_override,
                                 std::string& out_triple,
                                 bool& out_is_mingw) {
  std::string tc = trim_ascii(toolchain);
  for (char& c : tc) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (tc.empty()) tc = "auto";
  if (tc != "auto" && tc != "mingw" && tc != "msvc") {
    diag::fail(0, 0, "unknown toolchain '" + toolchain +
                         "' (expected auto, mingw, or msvc)");
  }

  auto try_candidate = [&](const std::string& cand, std::string& triple,
                           bool& mingw) -> bool {
    if (cand.empty()) return false;
    if (cand != "clang" && cand != "clang.exe") {
      std::error_code ec;
      if (!fs::exists(fs::path(cand), ec)) return false;
    }
    triple = clang_target_triple(cand);
    if (triple.empty()) return false;
    mingw = is_mingw_triple(triple);
    return true;
  };

  if (!clang_override.empty()) {
    std::string triple = clang_target_triple(clang_override);
    bool mingw = is_mingw_triple(triple);
    if (tc == "mingw" && !mingw) {
      diag::fail(0, 0, "--clang '" + clang_override + "' targets '" + triple +
                           "', not mingw");
    }
    if (tc == "msvc" && mingw) {
      diag::fail(0, 0, "--clang '" + clang_override + "' targets '" + triple +
                           "', not msvc");
    }
    out_triple = triple;
    out_is_mingw = mingw;
    return clang_override;
  }

  auto non_empty_env = [](const char* name) -> std::string {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string(v) : std::string();
  };

  if (tc == "auto") {
    std::string chosen;
    std::string env_c = non_empty_env("MYLANG_CLANG");
    if (!env_c.empty()) {
      chosen = env_c;
      out_triple = clang_target_triple(chosen);
      out_is_mingw = is_mingw_triple(out_triple);
      return chosen;
    }
#ifdef _WIN32
    std::vector<std::string> auto_cands = {
        "C:\\Program Files\\LLVM\\bin\\clang.exe",
        "clang",
        "C:\\bin\\llvm-mingw\\bin\\clang.exe",
        "C:\\llvm-mingw\\bin\\clang.exe",
    };
    if (auto home = non_empty_env("USERPROFILE"); !home.empty()) {
      auto_cands.push_back(
          (fs::path(home) / "bin" / "llvm-mingw" / "bin" / "clang.exe")
              .string());
    }
    auto_cands.push_back("C:\\msys64\\ucrt64\\bin\\clang.exe");
    auto_cands.push_back("C:\\msys64\\mingw64\\bin\\clang.exe");
    for (const auto& c : auto_cands) {
      std::string triple;
      bool mingw = false;
      if (try_candidate(c, triple, mingw)) {
        out_triple = triple;
        out_is_mingw = mingw;
        return c;
      }
    }
    chosen = "clang";
#else
    chosen = "clang";
#endif
    out_triple = clang_target_triple(chosen);
    out_is_mingw = is_mingw_triple(out_triple);
    return chosen;
  }

  std::vector<std::string> candidates;
  if (tc == "msvc") {
    if (auto v = non_empty_env("MYLANG_CLANG_MSVC"); !v.empty())
      candidates.push_back(v);
#ifdef _WIN32
    candidates.push_back("C:\\Program Files\\LLVM\\bin\\clang.exe");
#endif
    if (auto v = non_empty_env("MYLANG_CLANG"); !v.empty())
      candidates.push_back(v);
    candidates.push_back("clang");

    for (const auto& c : candidates) {
      std::string triple;
      bool mingw = false;
      if (try_candidate(c, triple, mingw) && !mingw) {
        out_triple = triple;
        out_is_mingw = false;
        return c;
      }
    }
    diag::fail(0, 0,
               "requested toolchain 'msvc', but no MSVC-targeting clang was "
               "found (pass --clang <path> or set MYLANG_CLANG_MSVC)");
  }

  // tc == "mingw"
  if (auto v = non_empty_env("MYLANG_CLANG_MINGW"); !v.empty())
    candidates.push_back(v);
  if (auto v = non_empty_env("MYLANG_CLANG"); !v.empty())
    candidates.push_back(v);
#ifdef _WIN32
  candidates.push_back("C:\\bin\\llvm-mingw\\bin\\clang.exe");
  if (auto home = non_empty_env("USERPROFILE"); !home.empty()) {
    candidates.push_back((fs::path(home) / "bin" / "llvm-mingw" / "bin" / "clang.exe").string());
  }
  candidates.push_back("C:\\llvm-mingw\\bin\\clang.exe");
  candidates.push_back("C:\\msys64\\ucrt64\\bin\\clang.exe");
  candidates.push_back("C:\\msys64\\mingw64\\bin\\clang.exe");
#endif
  candidates.push_back("clang");

  for (const auto& c : candidates) {
    std::string triple;
    bool mingw = false;
    if (try_candidate(c, triple, mingw) && mingw) {
      out_triple = triple;
      out_is_mingw = true;
      return c;
    }
  }
  diag::fail(0, 0,
             "requested toolchain 'mingw', but no MinGW-targeting clang was "
             "found (pass --clang <path> or set MYLANG_CLANG / MYLANG_CLANG_MINGW)");
}

#ifdef _WIN32

static std::string quote_win_arg(const std::string& a) {
  if (a.empty()) return "\"\"";
  bool need = false;
  for (char c : a) {
    if (c == ' ' || c == '\t' || c == '"') {
      need = true;
      break;
    }
  }
  if (!need) return a;
  std::string out = "\"";
  size_t bs = 0;
  for (char c : a) {
    if (c == '\\') {
      bs++;
    } else if (c == '"') {
      out.append(bs * 2 + 1, '\\');
      out.push_back('"');
      bs = 0;
    } else {
      out.append(bs, '\\');
      bs = 0;
      out.push_back(c);
    }
  }
  out.append(bs * 2, '\\');
  out.push_back('"');
  return out;
}

static int run_process(const std::string& exe,
                       const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " " << quote_win_arg(a);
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
static std::string quote_sh_arg(const std::string& a) {
  std::string out = "'";
  for (char c : a) {
    if (c == '\'')
      out += "'\\''";
    else
      out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

static int run_process(const std::string& exe,
                       const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << quote_sh_arg(exe);
  for (const auto& a : args) cmd << " " << quote_sh_arg(a);
  int st = std::system(cmd.str().c_str());
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  return st == 0 ? 0 : 1;
}
#endif

static fs::path executable_dir() {
#ifdef _WIN32
  char buf[4096];
  DWORD n = GetModuleFileNameA(nullptr, buf, sizeof(buf));
  if (n > 0 && n < sizeof(buf)) return fs::path(buf).parent_path();
#else
  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec && !self.empty()) return self.parent_path();
#endif
  return {};
}

static bool is_existing_source_file(const fs::path& p) {
  if (has_source_overlay(p)) return true;
  std::error_code ec;
  return fs::exists(p, ec) && !fs::is_directory(p, ec);
}

static bool try_resolve_module_at(const fs::path& base, const fs::path& rel,
                                  fs::path& out) {
  fs::path base_target = rel.is_relative() ? (base / rel) : rel;
  // 1. Direct file: <target> (adding .myl if missing)
  fs::path file_cand = base_target;
  if (file_cand.extension() != ".myl")
    file_cand = fs::path(file_cand.string() + ".myl");
  file_cand = fs::weakly_canonical(file_cand);
  if (is_existing_source_file(file_cand)) {
    out = std::move(file_cand);
    return true;
  }
  // 2. Folder as module: <target>/mod.myl (when rel did not explicitly end in .myl)
  if (rel.extension() != ".myl") {
    fs::path mod_cand = fs::weakly_canonical(base_target / "mod.myl");
    if (is_existing_source_file(mod_cand)) {
      out = std::move(mod_cand);
      return true;
    }
  }
  return false;
}

static fs::path resolve_import(const fs::path& base_dir,
                               const ImportDecl& imp) {
  std::string rel =
      imp.path_literal ? imp.spec : spec_to_path(imp.spec);
  fs::path found;
  if (try_resolve_module_at(base_dir, fs::path(rel), found)) return found;

  if (!imp.path_literal) {
    std::vector<fs::path> rel_candidates;
    if (imp.spec.rfind("lib.", 0) == 0 || imp.spec.rfind("std.", 0) == 0) {
      std::string sub = spec_to_path(imp.spec.substr(4));
      if (!sub.empty()) rel_candidates.emplace_back(sub);
    }
    rel_candidates.emplace_back(spec_to_path(imp.spec));

    auto roots = collect_lib_roots();
    for (const auto& root : roots) {
      for (const auto& sub_p : rel_candidates) {
        if (try_resolve_module_at(root, sub_p, found)) return found;
      }
    }
  }
  fs::path p(rel);
  if (p.extension() != ".myl") p = fs::path(rel + ".myl");
  if (p.is_relative()) p = base_dir / p;
  diag::fail(0, 0, "import not found: " + fs::weakly_canonical(p).string());
}

static void append_program(Program& dst, Program src, const fs::path& from,
                           const std::string& prefix = "") {
  for (auto& lib : src.links) dst.links.push_back(lib);
  for (auto& s : src.structs) {
    StructDef copy = std::move(s);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) copy.name = prefix + "." + copy.name;
    for (auto& existing : dst.structs) {
      if (existing.name == copy.name)
        diag::fail(0, 0, "duplicate struct '" + copy.name + "' from " +
                             from.string());
    }
    dst.structs.push_back(std::move(copy));
  }
  for (auto& e : src.enums) {
    EnumDef copy = std::move(e);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) copy.name = prefix + "." + copy.name;
    for (auto& existing : dst.enums) {
      if (existing.name == copy.name)
        diag::fail(0, 0, "duplicate enum '" + copy.name + "' from " +
                             from.string());
    }
    dst.enums.push_back(std::move(copy));
  }
  for (auto& id : src.interfaces) {
    InterfaceDef copy = std::move(id);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) copy.name = prefix + "." + copy.name;
    for (auto& existing : dst.interfaces) {
      if (existing.name == copy.name)
        diag::fail(0, 0, "duplicate interface '" + copy.name + "' from " +
                             from.string());
    }
    dst.interfaces.push_back(std::move(copy));
  }
  for (auto& ic : src.impl_checks) {
    ImplCheck copy = std::move(ic);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) copy.target_type = prefix + "." + copy.target_type;
    dst.impl_checks.push_back(std::move(copy));
  }
  for (auto& c : src.consts) {
    ConstDef copy = std::move(c);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) copy.name = prefix + "." + copy.name;
    for (auto& existing : dst.consts) {
      if (existing.name == copy.name)
        diag::fail(0, 0, "duplicate const '" + copy.name + "' from " +
                             from.string());
    }
    dst.consts.push_back(std::move(copy));
  }
  for (auto& f : src.funcs) {
    FunctionDef copy = std::move(f);
    if (copy.source_file.empty()) copy.source_file = from.string();
    if (!prefix.empty()) {
      if (copy.is_extern && !copy.is_dyn && copy.abi_name.empty())
        copy.abi_name = copy.name;
      copy.name = prefix + "." + copy.name;
      if (!copy.recv_type.empty())
        copy.recv_type = prefix + "." + copy.recv_type;
    }
    for (auto& existing : dst.funcs) {
      if (existing.name == copy.name)
        diag::fail(0, 0, "duplicate function '" + copy.name + "' from " +
                             from.string());
    }
    dst.funcs.push_back(std::move(copy));
  }
}

static Program parse_file(const fs::path& canon) {
  auto text = read_file(canon);
  diag::set_source(canon, text);
  return parse(text);
}

struct ImportLoaderState {
  fs::path entry_canon;
  LoadedImportInfo entry_imports;
  std::set<fs::path> visiting;
  std::map<fs::path, std::string> loaded_mod;  // canon -> canonical prefix ("" if flat)
  std::map<fs::path, std::set<std::string>> module_exports;
  std::map<fs::path, std::set<std::string>> module_privates;
  std::map<fs::path, std::map<std::string, std::pair<std::string, std::string>>>
      module_reexports;  // canon -> { exported_name -> { target_mod, target_sym } }
};

struct ImportRewriter {
  const std::map<std::string, std::string>& mod_aliases;
  const std::map<std::string, std::pair<std::string, std::string>>& selective;
  const std::map<std::string,
                 std::map<std::string, std::pair<std::string, std::string>>>&
      mod_member_rewrites;
  const std::map<std::string, std::set<std::string>>& mod_privates;

  std::string rewrite_type_name(const std::string& name, int line = 0) const {
    auto dot = name.find('.');
    if (dot != std::string::npos) {
      std::string head = name.substr(0, dot);
      std::string tail = name.substr(dot + 1);
      auto pit = mod_privates.find(head);
      if (pit != mod_privates.end() && pit->second.count(tail)) {
        diag::fail(line, 0, "cannot access private symbol '" + tail +
                                "' of module '" + head + "'");
      }
      auto mit = mod_member_rewrites.find(head);
      if (mit != mod_member_rewrites.end()) {
        auto sit = mit->second.find(tail);
        if (sit != mit->second.end()) {
          if (sit->second.first.empty()) return sit->second.second;
          return sit->second.first + "." + sit->second.second;
        }
      }
      auto it = mod_aliases.find(head);
      if (it != mod_aliases.end()) return it->second + name.substr(dot);
      return name;
    }
    auto sit = selective.find(name);
    if (sit != selective.end()) {
      if (sit->second.first.empty()) return sit->second.second;
      return sit->second.first + "." + sit->second.second;
    }
    return name;
  }

  void rewrite_type_ann(TypeAnn* t, int line = 0) const {
    if (!t) return;
    if (!t->name.empty()) t->name = rewrite_type_name(t->name, line);
    for (auto& a : t->type_args) rewrite_type_ann(a.get(), line);
    rewrite_type_ann(t->elem.get(), line);
    rewrite_type_ann(t->key.get(), line);
    rewrite_type_ann(t->val.get(), line);
    for (auto& p : t->fn_params) rewrite_type_ann(p.get(), line);
    rewrite_type_ann(t->fn_ret.get(), line);
  }

  void rewrite_expr(ExprPtr& ep, const std::set<std::string>& shadowed) const {
    if (!ep) return;
    Expr* e = ep.get();
    if (auto* nm = dynamic_cast<Name*>(e)) {
      if (!shadowed.count(nm->id)) {
        auto sit = selective.find(nm->id);
        if (sit != selective.end()) {
          if (sit->second.first.empty()) {
            nm->id = sit->second.second;
          } else {
            auto fg = std::make_unique<FieldGet>();
            fg->line = nm->line;
            auto base = std::make_unique<Name>();
            base->line = nm->line;
            base->id = sit->second.first;
            fg->base = std::move(base);
            fg->field = sit->second.second;
            ep = std::move(fg);
          }
        }
      }
      return;
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      if (auto* bnm = dynamic_cast<Name*>(fg->base.get())) {
        if (!shadowed.count(bnm->id)) {
          auto pit = mod_privates.find(bnm->id);
          if (pit != mod_privates.end() && pit->second.count(fg->field)) {
            diag::fail(fg->line, 0, "cannot access private symbol '" +
                                        fg->field + "' of module '" + bnm->id +
                                        "'");
          }
          auto mit = mod_member_rewrites.find(bnm->id);
          if (mit != mod_member_rewrites.end()) {
            auto sit = mit->second.find(fg->field);
            if (sit != mit->second.end()) {
              if (sit->second.first.empty()) {
                auto nm = std::make_unique<Name>();
                nm->line = fg->line;
                nm->id = sit->second.second;
                ep = std::move(nm);
              } else {
                bnm->id = sit->second.first;
                fg->field = sit->second.second;
              }
              return;
            }
          }
          auto ait = mod_aliases.find(bnm->id);
          if (ait != mod_aliases.end()) {
            bnm->id = ait->second;
            return;
          }
        }
      }
      rewrite_expr(fg->base, shadowed);
      return;
    }
    if (auto* u = dynamic_cast<UnaryOp*>(e)) {
      rewrite_expr(u->operand, shadowed);
    } else if (auto* b = dynamic_cast<BinOp*>(e)) {
      rewrite_expr(b->left, shadowed);
      rewrite_expr(b->right, shadowed);
    } else if (auto* c = dynamic_cast<Call*>(e)) {
      rewrite_expr(c->func, shadowed);
      for (auto& a : c->args) rewrite_expr(a, shadowed);
    } else if (auto* ix = dynamic_cast<Index*>(e)) {
      rewrite_expr(ix->base, shadowed);
      rewrite_expr(ix->index, shadowed);
    } else if (auto* sl = dynamic_cast<Slice*>(e)) {
      rewrite_expr(sl->base, shadowed);
      rewrite_expr(sl->start, shadowed);
      rewrite_expr(sl->end_excl, shadowed);
    } else if (auto* tr = dynamic_cast<TryExpr*>(e)) {
      rewrite_expr(tr->operand, shadowed);
    } else if (auto* gi = dynamic_cast<GenericInst*>(e)) {
      rewrite_expr(gi->base, shadowed);
      for (auto& ta : gi->type_args) rewrite_type_ann(ta.get());
    } else if (auto* al = dynamic_cast<ArrayLit*>(e)) {
      for (auto& el : al->elems) rewrite_expr(el, shadowed);
    } else if (auto* dl = dynamic_cast<DictLit*>(e)) {
      for (auto& kv : dl->entries) {
        rewrite_expr(kv.first, shadowed);
        rewrite_expr(kv.second, shadowed);
      }
    } else if (auto* rng = dynamic_cast<Range*>(e)) {
      rewrite_expr(rng->start, shadowed);
      rewrite_expr(rng->end_excl, shadowed);
    } else if (auto* lam = dynamic_cast<Lambda*>(e)) {
      std::set<std::string> inner = shadowed;
      for (auto& p : lam->params) {
        rewrite_type_ann(p.ann.get());
        rewrite_expr(p.default_val, inner);
        inner.insert(p.name);
      }
      rewrite_type_ann(lam->ret_ann.get());
      rewrite_block(lam->body, inner);
    }
  }

  void rewrite_block(std::vector<StmtPtr>& stmts,
                     std::set<std::string> shadowed) const {
    for (auto& sp : stmts) {
      if (!sp) continue;
      Stmt* s = sp.get();
      if (auto* es = dynamic_cast<ExprStmt*>(s)) {
        rewrite_expr(es->expr, shadowed);
      } else if (auto* l = dynamic_cast<Let*>(s)) {
        rewrite_type_ann(l->ann.get());
        rewrite_expr(l->value, shadowed);
        shadowed.insert(l->name);
      } else if (auto* a = dynamic_cast<Assign*>(s)) {
        rewrite_expr(a->value, shadowed);
      } else if (auto* ia = dynamic_cast<IndexAssign*>(s)) {
        rewrite_expr(ia->base, shadowed);
        rewrite_expr(ia->index, shadowed);
        rewrite_expr(ia->value, shadowed);
      } else if (auto* fa = dynamic_cast<FieldAssign*>(s)) {
        rewrite_expr(fa->base, shadowed);
        rewrite_expr(fa->value, shadowed);
      } else if (auto* aa = dynamic_cast<AugAssign*>(s)) {
        rewrite_expr(aa->value, shadowed);
      } else if (auto* r = dynamic_cast<Return*>(s)) {
        rewrite_expr(r->value, shadowed);
      } else if (auto* d = dynamic_cast<Defer*>(s)) {
        std::vector<StmtPtr> one;
        one.push_back(std::move(d->stmt));
        rewrite_block(one, shadowed);
        d->stmt = std::move(one[0]);
      } else if (auto* iff = dynamic_cast<If*>(s)) {
        rewrite_expr(iff->cond, shadowed);
        rewrite_block(iff->then_body, shadowed);
        for (auto& ef : iff->elifs) {
          rewrite_expr(ef.first, shadowed);
          rewrite_block(ef.second, shadowed);
        }
        rewrite_block(iff->else_body, shadowed);
      } else if (auto* w = dynamic_cast<While*>(s)) {
        rewrite_expr(w->cond, shadowed);
        rewrite_block(w->body, shadowed);
      } else if (auto* f = dynamic_cast<For*>(s)) {
        rewrite_expr(f->iterable, shadowed);
        auto inner = shadowed;
        inner.insert(f->var);
        rewrite_block(f->body, inner);
      } else if (auto* m = dynamic_cast<Match*>(s)) {
        rewrite_expr(m->scrutinee, shadowed);
        for (auto& arm : m->arms) {
          if (arm.pat.kind == PatternKind::Variant) {
            arm.pat.enum_name = rewrite_type_name(arm.pat.enum_name);
            for (auto& ta : arm.pat.enum_type_args) rewrite_type_ann(ta.get());
          }
          auto inner = shadowed;
          for (const auto& b : arm.pat.bindings) inner.insert(b);
          rewrite_block(arm.body, inner);
        }
      }
    }
  }

  void rewrite_program(Program& p) const {
    if (mod_aliases.empty() && selective.empty() && mod_member_rewrites.empty() &&
        mod_privates.empty())
      return;
    std::set<std::string> empty_shadow;
    for (auto& s : p.structs) {
      for (auto& bs : s.type_bounds)
        for (auto& b : bs) b = rewrite_type_name(b, s.line);
      for (auto& f : s.fields) {
        rewrite_type_ann(f.ann.get(), f.line > 0 ? f.line : s.line);
        rewrite_expr(f.default_val, empty_shadow);
      }
    }
    for (auto& e : p.enums) {
      for (auto& bs : e.type_bounds)
        for (auto& b : bs) b = rewrite_type_name(b, e.line);
      for (auto& v : e.variants) {
        for (auto& ft : v.fields) rewrite_type_ann(ft.get(), e.line);
      }
    }
    for (auto& id : p.interfaces) {
      for (auto& ms : id.methods) {
        for (auto& pr : ms.params) rewrite_type_ann(pr.ann.get(), ms.line);
        rewrite_type_ann(ms.ret_ann.get(), ms.line);
      }
    }
    for (auto& ic : p.impl_checks) {
      ic.iface_name = rewrite_type_name(ic.iface_name, ic.line);
      ic.target_type = rewrite_type_name(ic.target_type, ic.line);
    }
    for (auto& c : p.consts) {
      rewrite_type_ann(c.ann.get(), c.line);
      rewrite_expr(c.value, empty_shadow);
    }
    for (auto& fn : p.funcs) {
      for (auto& bs : fn.type_bounds)
        for (auto& b : bs) b = rewrite_type_name(b, fn.line);
      if (!fn.recv_type.empty()) fn.recv_type = rewrite_type_name(fn.recv_type, fn.line);
      std::set<std::string> shadowed;
      for (auto& pr : fn.params) {
        rewrite_type_ann(pr.ann.get(), fn.line);
        rewrite_expr(pr.default_val, shadowed);
        shadowed.insert(pr.name);
      }
      rewrite_type_ann(fn.ret_ann.get(), fn.line);
      rewrite_block(fn.body, shadowed);
    }
  }
};

static std::set<std::string> collect_exports(const Program& p) {
  std::set<std::string> ex;
  for (const auto& s : p.structs) if (!s.is_private) ex.insert(s.name);
  for (const auto& e : p.enums) if (!e.is_private) ex.insert(e.name);
  for (const auto& id : p.interfaces) if (!id.is_private) ex.insert(id.name);
  for (const auto& c : p.consts) if (!c.is_private) ex.insert(c.name);
  for (const auto& f : p.funcs) {
    if (f.recv_type.empty() && !f.is_private) ex.insert(f.name);
  }
  return ex;
}

static std::set<std::string> collect_privates(const Program& p) {
  std::set<std::string> priv;
  for (const auto& s : p.structs) if (s.is_private) priv.insert(s.name);
  for (const auto& e : p.enums) if (e.is_private) priv.insert(e.name);
  for (const auto& id : p.interfaces) if (id.is_private) priv.insert(id.name);
  for (const auto& c : p.consts) if (c.is_private) priv.insert(c.name);
  for (const auto& f : p.funcs) {
    if (f.recv_type.empty() && f.is_private) priv.insert(f.name);
  }
  return priv;
}

static void process_imports(Program& local, const fs::path& cur_canon,
                            const fs::path& base, Program& flat_target,
                            Program& out, ImportLoaderState& st);

static std::string module_name_from_path_literal(const fs::path& canon) {
  if (canon.filename() == "mod.myl" && canon.has_parent_path()) {
    std::string dir_name = canon.parent_path().filename().string();
    if (!dir_name.empty()) return dir_name;
  }
  return canon.stem().string();
}

static std::string load_qualified_module(const fs::path& file,
                                         const std::string& spec,
                                         bool path_literal, Program& out,
                                         ImportLoaderState& st) {
  fs::path canon = fs::weakly_canonical(file);
  if (st.visiting.count(canon))
    diag::fail(0, 0, "import cycle involving " + canon.string());
  auto lit = st.loaded_mod.find(canon);
  if (lit != st.loaded_mod.end()) return lit->second;
  st.visiting.insert(canon);

  Program local = parse_file(canon);
  process_imports(local, canon, canon.parent_path(), local, out, st);
  auto exports = collect_exports(local);
  auto reit = st.module_reexports.find(canon);
  if (reit != st.module_reexports.end()) {
    for (const auto& kv : reit->second) exports.insert(kv.first);
  }
  st.module_exports[canon] = std::move(exports);
  st.module_privates[canon] = collect_privates(local);
  st.visiting.erase(canon);
  const std::string mod = path_literal ? module_name_from_path_literal(canon)
                                       : module_name_from_spec(spec);
  st.loaded_mod[canon] = mod;
  append_program(out, std::move(local), canon, mod);
  return mod;
}

static void load_flat(const fs::path& file, Program& flat_target, Program& out,
                      ImportLoaderState& st) {
  fs::path canon = fs::weakly_canonical(file);
  if (st.visiting.count(canon))
    diag::fail(0, 0, "import cycle involving " + canon.string());
  if (st.loaded_mod.count(canon)) return;
  st.visiting.insert(canon);

  Program local = parse_file(canon);
  st.module_exports[canon] = collect_exports(local);
  process_imports(local, canon, canon.parent_path(), flat_target, out, st);
  st.visiting.erase(canon);
  st.loaded_mod[canon] = "";
  append_program(flat_target, std::move(local), canon);
}

static std::pair<std::string, std::string> resolve_exported_target(
    const fs::path& canon, const std::string& mod, const std::string& sym,
    const ImportLoaderState& st) {
  auto reit = st.module_reexports.find(canon);
  if (reit != st.module_reexports.end()) {
    auto sit = reit->second.find(sym);
    if (sit != reit->second.end()) return sit->second;
  }
  return {mod, sym};
}

static void process_imports(Program& local, const fs::path& cur_canon,
                            const fs::path& base, Program& flat_target,
                            Program& out, ImportLoaderState& st) {
  std::map<std::string, std::string> mod_aliases;
  std::map<std::string, std::string> entry_mod_map;
  std::map<std::string, std::pair<std::string, std::string>> selective;
  std::map<std::string,
           std::map<std::string, std::pair<std::string, std::string>>>
      mod_member_rewrites;
  std::map<std::string, std::set<std::string>> mod_privates;
  for (const auto& imp : local.imports) {
    fs::path child = resolve_import(base, imp);
    fs::path canon = fs::weakly_canonical(child);
    if (imp.mode == ImportMode::Qualified ||
        (imp.mode == ImportMode::Flat && imp.is_pub)) {
      std::string mod =
          load_qualified_module(child, imp.spec, imp.path_literal, out, st);
      std::string local_mod = imp.alias.empty() ? mod : imp.alias;
      entry_mod_map[local_mod] = mod;
      if (!imp.alias.empty() && imp.alias != mod) {
        mod_aliases[imp.alias] = mod;
      }
      auto pit = st.module_privates.find(canon);
      if (pit != st.module_privates.end() && !pit->second.empty()) {
        mod_privates[local_mod] = pit->second;
      }
      auto reit = st.module_reexports.find(canon);
      if (reit != st.module_reexports.end() && !reit->second.empty()) {
        for (const auto& kv : reit->second) {
          mod_member_rewrites[local_mod][kv.first] = kv.second;
        }
      }
      if (imp.is_pub) {
        const auto& ex = st.module_exports[canon];
        for (const auto& sym : ex) {
          auto target = resolve_exported_target(canon, mod, sym, st);
          st.module_reexports[cur_canon][sym] = target;
          selective[sym] = target;
        }
      }
    } else if (imp.mode == ImportMode::Selective) {
      std::string mod =
          load_qualified_module(child, imp.spec, imp.path_literal, out, st);
      const auto& ex = st.module_exports[canon];
      const auto& priv = st.module_privates[canon];
      for (const auto& item : imp.selective) {
        if (!ex.count(item.orig)) {
          diag::switch_source(cur_canon);
          if (priv.count(item.orig)) {
            diag::fail(0, 0, "symbol '" + item.orig + "' in module '" +
                                 imp.spec + "' is private");
          }
          diag::fail(0, 0, "module '" + imp.spec + "' has no symbol '" +
                               item.orig + "'");
        }
        std::string local_name = item.alias.empty() ? item.orig : item.alias;
        auto target = resolve_exported_target(canon, mod, item.orig, st);
        selective[local_name] = target;
        if (imp.is_pub) {
          st.module_reexports[cur_canon][local_name] = target;
        }
      }
    } else {
      load_flat(child, flat_target, out, st);
    }
  }
  if (cur_canon == st.entry_canon) {
    st.entry_imports.mod_aliases = entry_mod_map;
    st.entry_imports.selective = selective;
    st.entry_imports.mod_member_rewrites = mod_member_rewrites;
  }
  diag::switch_source(cur_canon);
  ImportRewriter rw{mod_aliases, selective, mod_member_rewrites, mod_privates};
  rw.rewrite_program(local);
}

static void load_entry(const fs::path& file, Program& out,
                       ImportLoaderState& st) {
  load_flat(file, out, out, st);
}

Program load_program(const fs::path& entry, LoadedImportInfo* out_imports) {
  std::vector<fs::path> prev_manifest_paths = g_manifest_lib_paths;
  struct ManifestGuard {
    std::vector<fs::path>& prev;
    ~ManifestGuard() { g_manifest_lib_paths = std::move(prev); }
  } guard{prev_manifest_paths};

  g_manifest_lib_paths.clear();
  ProjectManifest pm = find_and_load_manifest(entry);
  if (pm.found) {
    for (const auto& lp : pm.lib_paths) {
      fs::path p(lp);
      if (p.is_relative()) p = pm.root_dir / p;
      g_manifest_lib_paths.push_back(fs::weakly_canonical(p));
    }
  }

  Program out;
  ImportLoaderState st;
  st.entry_canon = fs::weakly_canonical(entry);
  load_entry(entry, out, st);
  if (out_imports) *out_imports = std::move(st.entry_imports);
  return out;
}

std::string compile_program(Program& program, bool debug_trace) {
  monomorphize(program);
  TypedProgram typed = typecheck(program);
  std::string ir = emit_llir(typed, debug_trace);
  verify_llir_or_throw(ir);
  return ir;
}

void check_program(const fs::path& entry) {
  Program p = load_program(entry);
  monomorphize(p);
  (void)typecheck(p);
}

void check_program_lsp(const fs::path& entry) {
  Program p = load_program(entry);
  monomorphize(p);
  (void)typecheck(p, false);
}

std::string compile_to_llir_file(const fs::path& entry) {
  Program p = load_program(entry);
  return compile_program(p);
}

static std::vector<std::string> extra_link_args() {
  std::vector<std::string> out;
  if (const char* env = std::getenv("MYLANG_LDFLAGS")) {
    std::string s(env);
    std::string cur;
    bool in_quote = false;
    for (size_t i = 0; i < s.size(); ++i) {
      char c = s[i];
      if (c == '"') {
        in_quote = !in_quote;
        continue;
      }
      if (!in_quote && (c == ' ' || c == '\t')) {
        if (!cur.empty()) {
          out.push_back(cur);
          cur.clear();
        }
        continue;
      }
      cur.push_back(c);
    }
    if (!cur.empty()) out.push_back(cur);
  }
  return out;
}

static std::vector<std::string> dedupe_links(const std::vector<std::string>& libs) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const auto& lib : libs) {
    if (seen.insert(lib).second) out.push_back(lib);
  }
  return out;
}

static std::string unique_temp_stem(const char* kind) {
  static std::atomic<unsigned long long> counter{0};
  unsigned long long seq = counter.fetch_add(1, std::memory_order_relaxed);
#ifdef _WIN32
  unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
#else
  unsigned long pid = static_cast<unsigned long>(getpid());
#endif
  return std::string("mylang_") + kind + "_" + std::to_string(pid) + "_" +
         std::to_string(seq);
}

static uint64_t fnv1a_update(uint64_t h, const void* data, size_t len) {
  const auto* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint64_t>(p[i]);
    h *= 1099511628211ULL;
  }
  return h;
}

static uint64_t fnv1a_str(uint64_t h, const std::string& s) {
  h = fnv1a_update(h, s.data(), s.size());
  unsigned char sep = 0xFF;
  return fnv1a_update(h, &sep, 1);
}

static std::string runtime_cache_key(const fs::path& rt_file,
                                     const std::string& clang,
                                     const std::string& clang_triple,
                                     const std::string& opt_flag,
                                     bool is_mingw, bool dynamic_crt) {
  uint64_t h = 14695981039346656037ULL;
  h = fnv1a_str(h, "v2");
  h = fnv1a_str(h, rt_file.string());
  h = fnv1a_str(h, clang);
  h = fnv1a_str(h, clang_triple);
  h = fnv1a_str(h, opt_flag);
  h = fnv1a_str(h, is_mingw ? "mingw" : "native");
  h = fnv1a_str(h, dynamic_crt ? "hybrid_crt" : "static_crt");

  std::error_code ec;
  fs::path clang_p(clang);
  if (fs::exists(clang_p, ec) && fs::is_regular_file(clang_p, ec)) {
    uint64_t csz = static_cast<uint64_t>(fs::file_size(clang_p, ec));
    auto cmt = fs::last_write_time(clang_p, ec).time_since_epoch().count();
    h = fnv1a_update(h, &csz, sizeof(csz));
    h = fnv1a_update(h, &cmt, sizeof(cmt));
  }

  struct FileStamp {
    std::string rel;
    uint64_t size;
    int64_t mtime;
  };
  std::vector<FileStamp> stamps;
  fs::path rt_dir = rt_file.parent_path();
  for (auto it = fs::recursive_directory_iterator(
           rt_dir, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    std::error_code fec;
    if (!it->is_regular_file(fec) || fec) continue;
    fs::path rel = fs::relative(it->path(), rt_dir, fec);
    uint64_t sz = static_cast<uint64_t>(it->file_size(fec));
    int64_t mt = static_cast<int64_t>(
        it->last_write_time(fec).time_since_epoch().count());
    stamps.push_back({rel.generic_string(), sz, mt});
  }
  std::sort(stamps.begin(), stamps.end(),
            [](const FileStamp& a, const FileStamp& b) {
              return a.rel < b.rel;
            });
  for (const auto& st : stamps) {
    h = fnv1a_str(h, st.rel);
    h = fnv1a_update(h, &st.size, sizeof(st.size));
    h = fnv1a_update(h, &st.mtime, sizeof(st.mtime));
  }

  static const char* kHex = "0123456789abcdef";
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i) {
    out[static_cast<size_t>(i)] = kHex[h & 0xF];
    h >>= 4;
  }
  return out;
}

static bool try_create_lock_file(const fs::path& lock_path) {
#ifdef _WIN32
  HANDLE h = CreateFileA(lock_path.string().c_str(), GENERIC_WRITE, 0, nullptr,
                         CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  CloseHandle(h);
  return true;
#else
  int fd = ::open(lock_path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0644);
  if (fd < 0) return false;
  ::close(fd);
  return true;
#endif
}

static void sleep_ms_short(int ms) {
#ifdef _WIN32
  Sleep(static_cast<DWORD>(ms));
#else
  usleep(static_cast<useconds_t>(ms) * 1000);
#endif
}

static fs::path ensure_cached_runtime_object(const fs::path& tmp_dir,
                                             const fs::path& rt_file,
                                             const std::string& clang,
                                             const std::string& clang_triple,
                                             const std::string& opt_flag,
                                             bool is_mingw, bool dynamic_crt,
                                             bool verbose) {
  fs::path cache_dir = tmp_dir / "rt_cache";
  std::error_code ec;
  fs::create_directories(cache_dir, ec);
#ifdef _WIN32
  const char* obj_ext = is_mingw ? ".o" : ".obj";
#else
  const char* obj_ext = ".o";
#endif
  std::string key = runtime_cache_key(rt_file, clang, clang_triple, opt_flag,
                                      is_mingw, dynamic_crt);
  fs::path cached_obj =
      cache_dir / (rt_file.stem().string() + "_" + key + obj_ext);
  auto obj_ready = [&]() -> bool {
    std::error_code rec;
    return fs::exists(cached_obj, rec) && !rec &&
           fs::file_size(cached_obj, rec) > 0 && !rec;
  };
  if (obj_ready()) {
    if (verbose) {
      std::cerr << "[mylangc] runtime: cached " << cached_obj.string() << "\n";
    }
    return cached_obj;
  }

  fs::path lock_path = cached_obj.string() + ".lock";
  bool owns_lock = try_create_lock_file(lock_path);
  if (!owns_lock) {
    // Wait for peer process compiling the same runtime object (prevents -j N stampede).
    for (int wait_i = 0; wait_i < 1500; ++wait_i) {
      sleep_ms_short(40);
      if (obj_ready()) {
        if (verbose) {
          std::cerr << "[mylangc] runtime: waited & cached "
                    << cached_obj.string() << "\n";
        }
        return cached_obj;
      }
      if (!fs::exists(lock_path, ec)) {
        owns_lock = try_create_lock_file(lock_path);
        if (owns_lock) break;
      }
    }
    if (!owns_lock && obj_ready()) return cached_obj;
  }

  struct LockGuard {
    fs::path p;
    bool active;
    ~LockGuard() {
      if (active) {
        std::error_code rec;
        fs::remove(p, rec);
      }
    }
  } lock_guard{lock_path, owns_lock};

  if (obj_ready()) return cached_obj;

  if (verbose) {
    std::cerr << "[mylangc] runtime: compiling " << rt_file.string() << " -> "
              << cached_obj.string() << "\n";
  }

  fs::path tmp_obj = cache_dir / (unique_temp_stem("rt") + obj_ext);
  std::vector<std::string> compile_args = {opt_flag, "-ffunction-sections",
                                           "-fdata-sections"};
  (void)dynamic_crt;
  compile_args.push_back("-c");
  compile_args.push_back(rt_file.string());
  compile_args.push_back("-o");
  compile_args.push_back(tmp_obj.string());
  int rc = run_process(clang, compile_args);
  if (rc != 0) {
    fs::remove(tmp_obj, ec);
    diag::fail(0, 0, "clang failed while compiling runtime (exit " +
                         std::to_string(rc) + ")");
  }
  fs::rename(tmp_obj, cached_obj, ec);
  if (ec) {
    if (obj_ready()) {
      fs::remove(tmp_obj, ec);
      return cached_obj;
    }
    return tmp_obj;
  }
  return cached_obj;
}

#ifdef _WIN32
static bool program_uses_gui(const Program& p) {
  for (const auto& fn : p.funcs) {
    if (fn.abi_name.rfind("mylang_gui_", 0) == 0 ||
        fn.abi_name.rfind("mylang_wv_", 0) == 0)
      return true;
  }
  return false;
}

static const char* kWin32CommonControlsManifest =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
    "  <dependency>\n"
    "    <dependentAssembly>\n"
    "      <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\"\n"
    "                        version=\"6.0.0.0\" processorArchitecture=\"*\"\n"
    "                        publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\n"
    "    </dependentAssembly>\n"
    "  </dependency>\n"
    "  <application xmlns=\"urn:schemas-microsoft-com:asm.v3\">\n"
    "    <windowsSettings>\n"
    "      <dpiAware xmlns=\"http://schemas.microsoft.com/SMI/2005/WindowsSettings\">true/pm</dpiAware>\n"
    "      <dpiAwareness xmlns=\"http://schemas.microsoft.com/SMI/2016/WindowsSettings\">PerMonitorV2</dpiAwareness>\n"
    "    </windowsSettings>\n"
    "  </application>\n"
    "</assembly>\n";
static void write_u16_le(std::ostream& out, uint16_t v) {
  char b[2] = {static_cast<char>(v & 0xFF),
               static_cast<char>((v >> 8) & 0xFF)};
  out.write(b, 2);
}

static void write_u32_le(std::ostream& out, uint32_t v) {
  char b[4] = {static_cast<char>(v & 0xFF),
               static_cast<char>((v >> 8) & 0xFF),
               static_cast<char>((v >> 16) & 0xFF),
               static_cast<char>((v >> 24) & 0xFF)};
  out.write(b, 4);
}

static void push_u16_le(std::vector<uint8_t>& buf, uint16_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFF));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

static void push_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFF));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

static void pad4(std::vector<uint8_t>& buf) {
  while (buf.size() % 4 != 0) buf.push_back(0);
}

static void push_utf16z(std::vector<uint8_t>& buf, const std::string& s) {
  for (unsigned char c : s) push_u16_le(buf, static_cast<uint16_t>(c));
  push_u16_le(buf, 0);
}

static std::vector<uint8_t> build_ver_string_node(const std::string& key,
                                                  const std::string& val) {
  std::vector<uint8_t> out;
  push_u16_le(out, 0);                                   // wLength (patched)
  push_u16_le(out, static_cast<uint16_t>(val.size() + 1)); // wValueLength (in WCHARs)
  push_u16_le(out, 1);                                   // wType = 1 (text)
  push_utf16z(out, key);
  pad4(out);
  push_utf16z(out, val);
  uint16_t len = static_cast<uint16_t>(out.size());
  out[0] = static_cast<uint8_t>(len & 0xFF);
  out[1] = static_cast<uint8_t>((len >> 8) & 0xFF);
  return out;
}

static std::vector<uint8_t> build_ver_block(
    const std::string& key, uint16_t wType,
    const std::vector<uint8_t>& value,
    const std::vector<std::vector<uint8_t>>& children) {
  std::vector<uint8_t> out;
  push_u16_le(out, 0); // wLength (patched)
  push_u16_le(out, static_cast<uint16_t>(value.size()));
  push_u16_le(out, wType);
  push_utf16z(out, key);
  pad4(out);
  out.insert(out.end(), value.begin(), value.end());
  for (const auto& ch : children) {
    pad4(out);
    out.insert(out.end(), ch.begin(), ch.end());
  }
  uint16_t len = static_cast<uint16_t>(out.size());
  out[0] = static_cast<uint8_t>(len & 0xFF);
  out[1] = static_cast<uint8_t>((len >> 8) & 0xFF);
  return out;
}

static void parse_semver4(const std::string& ver, uint16_t out[4]) {
  out[0] = out[1] = out[2] = out[3] = 0;
  size_t pos = 0;
  for (int part = 0; part < 4 && pos < ver.size(); ++part) {
    uint32_t acc = 0;
    bool any = false;
    while (pos < ver.size() && std::isdigit(static_cast<unsigned char>(ver[pos]))) {
      acc = acc * 10 + static_cast<uint32_t>(ver[pos] - '0');
      any = true;
      ++pos;
    }
    if (any) out[part] = static_cast<uint16_t>(acc > 65535 ? 65535 : acc);
    if (pos < ver.size() && ver[pos] == '.') ++pos;
    else break;
  }
}

static std::vector<uint8_t> build_version_info_blob(const std::string& app_name,
                                                    const std::string& app_ver,
                                                    const std::string& orig_filename) {
  uint16_t v[4];
  parse_semver4(app_ver, v);
  std::string file_ver_str = std::to_string(v[0]) + "." + std::to_string(v[1]) +
                             "." + std::to_string(v[2]) + "." + std::to_string(v[3]);
  std::string name = app_name.empty() ? orig_filename : app_name;

  // VS_FIXEDFILEINFO (52 bytes)
  std::vector<uint8_t> ffi;
  push_u32_le(ffi, 0xFEEF04BDu); // dwSignature
  push_u32_le(ffi, 0x00010000u); // dwStrucVersion
  push_u32_le(ffi, (static_cast<uint32_t>(v[0]) << 16) | v[1]); // dwFileVersionMS
  push_u32_le(ffi, (static_cast<uint32_t>(v[2]) << 16) | v[3]); // dwFileVersionLS
  push_u32_le(ffi, (static_cast<uint32_t>(v[0]) << 16) | v[1]); // dwProductVersionMS
  push_u32_le(ffi, (static_cast<uint32_t>(v[2]) << 16) | v[3]); // dwProductVersionLS
  push_u32_le(ffi, 0x0000003Fu); // dwFileFlagsMask
  push_u32_le(ffi, 0x00000000u); // dwFileFlags
  push_u32_le(ffi, 0x00040004u); // dwFileOS (VOS_NT_WINDOWS32)
  push_u32_le(ffi, 0x00000001u); // dwFileType (VFT_APP)
  push_u32_le(ffi, 0x00000000u); // dwFileSubtype
  push_u32_le(ffi, 0x00000000u); // dwFileDateMS
  push_u32_le(ffi, 0x00000000u); // dwFileDateLS

  std::vector<std::vector<uint8_t>> strings;
  strings.push_back(build_ver_string_node("FileDescription", name));
  strings.push_back(build_ver_string_node("FileVersion", file_ver_str));
  strings.push_back(build_ver_string_node("InternalName", name));
  strings.push_back(build_ver_string_node("OriginalFilename", orig_filename));
  strings.push_back(build_ver_string_node("ProductName", name));
  strings.push_back(build_ver_string_node("ProductVersion", app_ver));

  auto str_table = build_ver_block("040904b0", 1, {}, strings);
  auto sfi = build_ver_block("StringFileInfo", 1, {}, {str_table});

  std::vector<uint8_t> trans_val;
  push_u16_le(trans_val, 0x0409); // en-US
  push_u16_le(trans_val, 0x04B0); // UTF-16LE
  auto trans = build_ver_block("Translation", 0, trans_val, {});
  auto vfi = build_ver_block("VarFileInfo", 1, {}, {trans});

  return build_ver_block("VS_VERSION_INFO", 0, ffi, {sfi, vfi});
}

static void write_res_entry(std::ostream& out, uint16_t type_id,
                            uint16_t name_id, const void* data,
                            uint32_t data_size) {
  write_u32_le(out, data_size); // DataSize
  write_u32_le(out, 32);        // HeaderSize
  write_u16_le(out, 0xFFFF);    // Type ordinal prefix
  write_u16_le(out, type_id);   // Resource type
  write_u16_le(out, 0xFFFF);    // Name ordinal prefix
  write_u16_le(out, name_id);   // Resource ID
  write_u32_le(out, 0);         // DataVersion
  write_u16_le(out, 0x0030);    // MemoryFlags (MOVEABLE | PURE)
  write_u16_le(out, 0x0409);    // LanguageId (en-US)
  write_u32_le(out, 0);         // Version
  write_u32_le(out, 0);         // Characteristics
  out.write(static_cast<const char*>(data), data_size);
  const uint32_t pad = (4 - (data_size % 4)) % 4;
  for (uint32_t i = 0; i < pad; ++i) out.put('\0');
}

// Emit a standard 32-bit Win32 .res file containing optional RT_MANIFEST (24/1)
// and optional RT_VERSION (16/1) directly without needing rc.exe/mt.exe.
static void write_win32_res_file(const fs::path& path, const char* manifest_xml,
                                 const std::string& app_name,
                                 const std::string& app_version,
                                 const std::string& orig_filename) {
  std::ofstream out(path, std::ios::binary);
  // 32-byte null header required at the start of every 32-bit .res file.
  write_u32_le(out, 0);        // DataSize
  write_u32_le(out, 32);       // HeaderSize
  write_u16_le(out, 0xFFFF);   // Type ordinal prefix
  write_u16_le(out, 0);        // Type = 0
  write_u16_le(out, 0xFFFF);   // Name ordinal prefix
  write_u16_le(out, 0);        // Name = 0
  write_u32_le(out, 0);        // DataVersion
  write_u16_le(out, 0);        // MemoryFlags
  write_u16_le(out, 0);        // LanguageId
  write_u32_le(out, 0);        // Version
  write_u32_le(out, 0);        // Characteristics
  if (manifest_xml && *manifest_xml) {
    write_res_entry(out, 24, 1, manifest_xml,
                    static_cast<uint32_t>(std::strlen(manifest_xml)));
  }
  if (!app_version.empty()) {
    auto vblob = build_version_info_blob(app_name, app_version, orig_filename);
    write_res_entry(out, 16, 1, vblob.data(),
                    static_cast<uint32_t>(vblob.size()));
  }
}
#endif

void build_executable_from_file(const fs::path& entry, const fs::path& output,
                                const fs::path* emit_ir, bool gui_subsystem,
                                bool debug_trace, bool dynamic_crt,
                                bool optimize_size, bool verbose,
                                const std::string& toolchain,
                                const std::string& clang_override,
                                const std::string& app_name,
                                const std::string& app_version) {
  if (env_flag_enabled("MYLANG_VERBOSE")) verbose = true;
  Program program = load_program(entry);
#ifdef _WIN32
  const bool uses_gui = program_uses_gui(program);
#endif
  std::string llir = compile_program(program, debug_trace);
  if (emit_ir) {
    std::ofstream out(*emit_ir);
    out << llir;
  }

  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  fs::path ll_path = tmp_dir / (unique_temp_stem("ir") + ".ll");
  {
    std::ofstream out(ll_path);
    out << llir;
  }

  std::string clang_triple;
  bool is_mingw = false;
  std::string clang =
      resolve_clang(toolchain, clang_override, clang_triple, is_mingw);
#ifndef _WIN32
  is_mingw = false;
#endif
  const std::string opt_flag =
      debug_trace ? "-O0" : (optimize_size ? "-Oz" : "-O2");
  if (verbose) {
#ifdef _WIN32
    const char* mode = is_mingw ? "mingw" : "msvc";
#else
    const char* mode = "posix";
#endif
    std::cerr << "[mylangc] clang: " << clang << " (target: "
              << (clang_triple.empty() ? "unknown" : clang_triple)
              << ", toolchain: " << mode << ", opt: " << opt_flag << ")\n";
  }
  std::vector<std::string> link_args = {ll_path.string(),
                                        opt_flag,
                                        "-Wno-override-module",
                                        "-ffunction-sections",
                                        "-fdata-sections"};
  for (const auto& lib : dedupe_links(program.links)) link_args.push_back(lib);
  for (const auto& arg : extra_link_args()) link_args.push_back(arg);
  fs::path rt_file = runtime_c_file();
  const bool use_rt_cache = (std::getenv("MYLANG_NO_RT_CACHE") == nullptr);
  if (use_rt_cache) {
    fs::path rt_obj = ensure_cached_runtime_object(
        tmp_dir, rt_file, clang, clang_triple, opt_flag, is_mingw, dynamic_crt,
        verbose);
    link_args.push_back(rt_obj.string());
  } else {
    link_args.push_back(rt_file.string());
  }
  if (debug_trace) {
    fs::path dbg_file = rt_file.parent_path() / "mylang_debug.c";
    if (!fs::exists(dbg_file)) {
      diag::fail(0, 0, "mylang debug runtime not found: " + dbg_file.string());
    }
    if (use_rt_cache) {
      fs::path dbg_obj = ensure_cached_runtime_object(
          tmp_dir, dbg_file, clang, clang_triple, opt_flag, is_mingw,
          dynamic_crt, verbose);
      link_args.push_back(dbg_obj.string());
    } else {
      link_args.push_back(dbg_file.string());
    }
  }
#ifdef _WIN32
  if (is_mingw) {
    link_args.push_back("-Wl,--gc-sections");
    if (!debug_trace) link_args.push_back("-Wl,-s");
  } else {
    if (dynamic_crt) {
      // Hybrid CRT: dynamic Windows UCRT (built into Win10/11) + static
      // libcmt/libvcruntime so binaries stay small without needing VCRUNTIME140.dll.
      link_args.push_back("-Wl,/NODEFAULTLIB:libucrt");
      link_args.push_back("-lucrt");
    }
    link_args.push_back("-Wl,/OPT:REF");
    if (!debug_trace) link_args.push_back("-Wl,/OPT:ICF");
    link_args.push_back("-llegacy_stdio_definitions");
  }
  link_args.push_back("-lws2_32");
  link_args.push_back("-luser32");
  link_args.push_back("-lgdi32");
  link_args.push_back("-lcomctl32");
  link_args.push_back("-lcomdlg32");
  link_args.push_back("-lshell32");
  fs::path manifest_res_path;
  if (uses_gui || !app_version.empty()) {
    manifest_res_path = tmp_dir / (unique_temp_stem("winres") + ".res");
    write_win32_res_file(manifest_res_path,
                         uses_gui ? kWin32CommonControlsManifest : nullptr,
                         app_name, app_version, output.filename().string());
    link_args.push_back(manifest_res_path.string());
    if (uses_gui && !is_mingw) link_args.push_back("-Wl,/MANIFEST:NO");
  }
  if (gui_subsystem) {
    if (is_mingw) {
      link_args.push_back("-mwindows");
    } else {
      link_args.push_back("-Wl,/SUBSYSTEM:WINDOWS");
      link_args.push_back("-Wl,/ENTRY:mainCRTStartup");
    }
  }
#else
  (void)gui_subsystem;
  (void)app_name;
  (void)app_version;
#ifdef __APPLE__
  link_args.push_back("-Wl,-dead_strip");
#else
  link_args.push_back("-Wl,--gc-sections");
  if (!debug_trace) link_args.push_back("-Wl,-s");
#endif
  link_args.push_back("-ldl");
  link_args.push_back("-lm");
  link_args.push_back("-lpthread");
#endif
  link_args.push_back("-o");
  link_args.push_back(output.string());
  if (verbose) {
    std::cerr << "[mylangc] link: \"" << clang << "\"";
    for (const auto& a : link_args) std::cerr << " " << a;
    std::cerr << "\n";
  }
  int rc = run_process(clang, link_args);
  std::error_code ec;
  fs::remove(ll_path, ec);
#ifdef _WIN32
  if (!manifest_res_path.empty()) fs::remove(manifest_res_path, ec);
#endif
  if (rc != 0)
    diag::fail(0, 0, "clang failed while linking executable (exit " +
                         std::to_string(rc) + ")");
}

int run_program_file(const fs::path& entry,
                     const std::vector<std::string>& prog_args,
                     bool verbose, const std::string& toolchain,
                     const std::string& clang_override) {
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  std::string stem = unique_temp_stem("run");
#ifdef _WIN32
  fs::path exe = tmp_dir / (stem + ".exe");
#else
  fs::path exe = tmp_dir / stem;
#endif
  build_executable_from_file(entry, exe, nullptr, false, false, false, false,
                             verbose, toolchain, clang_override);
  int rc = run_process(exe.string(), prog_args);
  std::error_code ec;
  fs::remove(exe, ec);
  return rc;
}