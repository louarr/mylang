#include "driver.hpp"
#include "codegen.hpp"
#include "diag.hpp"
#include "llvm_verify.hpp"
#include "monomorph.hpp"
#include "parser.hpp"
#include "types.hpp"
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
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

static std::string read_file(const fs::path& p) {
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

static std::string find_clang() {
  if (const char* env = std::getenv("MYLANG_CLANG")) return env;
#ifdef _WIN32
  const char* def = "C:\\Program Files\\LLVM\\bin\\clang.exe";
  if (fs::exists(def)) return def;
#endif
  return "clang";
}

#ifdef _WIN32
static bool clang_is_mingw_target(const std::string& clang_exe) {
  std::string cmd = "\"" + clang_exe + "\" -dumpmachine";
  FILE* fp = _popen(cmd.c_str(), "r");
  if (!fp) return false;
  char buf[256];
  std::string out;
  while (std::fgets(buf, sizeof(buf), fp)) out += buf;
  _pclose(fp);
  return out.find("mingw") != std::string::npos ||
         out.find("windows-gnu") != std::string::npos;
}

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
static int run_process(const std::string& exe,
                       const std::vector<std::string>& args) {
  std::ostringstream cmd;
  cmd << "\"" << exe << "\"";
  for (const auto& a : args) cmd << " \"" << a << "\"";
  return std::system(cmd.str().c_str());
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

static fs::path resolve_import(const fs::path& base_dir,
                               const ImportDecl& imp) {
  std::string rel =
      imp.path_literal ? imp.spec : spec_to_path(imp.spec);
  fs::path p(rel);
  if (p.extension() != ".myl") p = fs::path(rel + ".myl");
  if (p.is_relative()) p = base_dir / p;
  p = fs::weakly_canonical(p);
  if (fs::exists(p)) return p;

  if (!imp.path_literal) {
    std::string sub;
    if (imp.spec.rfind("lib.", 0) == 0)
      sub = spec_to_path(imp.spec.substr(4));
    else if (imp.spec.rfind("std.", 0) == 0)
      sub = spec_to_path(imp.spec.substr(4));
    if (!sub.empty()) {
      fs::path sub_p(sub);
      if (sub_p.extension() != ".myl") sub_p = fs::path(sub + ".myl");
      std::vector<fs::path> roots;
      if (const char* env_lib = std::getenv("MYLANG_LIB_DIR");
          env_lib && env_lib[0])
        roots.emplace_back(env_lib);
      if (MYLANG_LIB_DIR[0] != '\0') roots.emplace_back(MYLANG_LIB_DIR);
      fs::path exe_d = executable_dir();
      if (!exe_d.empty()) {
        roots.push_back(exe_d / "lib");
        roots.push_back(exe_d.parent_path() / "lib");
      }
      for (const auto& root : roots) {
        fs::path cand = fs::weakly_canonical(root / sub_p);
        if (fs::exists(cand)) return cand;
      }
    }
  }
  diag::fail(0, 0, "import not found: " + p.string());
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

static void process_imports(const Program& local, const fs::path& base,
                            Program& out, std::set<fs::path>& visiting,
                            std::set<fs::path>& loaded);

static void load_qualified_module(const fs::path& file, const std::string& spec,
                                  Program& out, std::set<fs::path>& visiting,
                                  std::set<fs::path>& loaded) {
  fs::path canon = fs::weakly_canonical(file);
  if (visiting.count(canon))
    diag::fail(0, 0, "import cycle involving " + canon.string());
  if (loaded.count(canon)) return;
  visiting.insert(canon);

  Program local = parse_file(canon);
  process_imports(local, canon.parent_path(), out, visiting, loaded);
  visiting.erase(canon);
  loaded.insert(canon);
  const std::string mod = module_name_from_spec(spec);
  append_program(out, std::move(local), canon, mod);
}

static void load_flat(const fs::path& file, Program& out,
                      std::set<fs::path>& visiting,
                      std::set<fs::path>& loaded) {
  fs::path canon = fs::weakly_canonical(file);
  if (visiting.count(canon))
    diag::fail(0, 0, "import cycle involving " + canon.string());
  if (loaded.count(canon)) return;
  visiting.insert(canon);

  Program local = parse_file(canon);
  process_imports(local, canon.parent_path(), out, visiting, loaded);
  visiting.erase(canon);
  loaded.insert(canon);
  append_program(out, std::move(local), canon);
}

static void process_imports(const Program& local, const fs::path& base,
                            Program& out, std::set<fs::path>& visiting,
                            std::set<fs::path>& loaded) {
  for (const auto& imp : local.imports) {
    fs::path child = resolve_import(base, imp);
    if (imp.mode == ImportMode::Qualified)
      load_qualified_module(child, imp.spec, out, visiting, loaded);
    else
      load_flat(child, out, visiting, loaded);
  }
}

static void load_entry(const fs::path& file, Program& out,
                       std::set<fs::path>& visiting,
                       std::set<fs::path>& loaded) {
  load_flat(file, out, visiting, loaded);
}

Program load_program(const fs::path& entry) {
  Program out;
  std::set<fs::path> visiting;
  std::set<fs::path> loaded;
  load_entry(entry, out, visiting, loaded);
  return out;
}

std::string compile_program(Program& program) {
  monomorphize(program);
  TypedProgram typed = typecheck(program);
  std::string ir = emit_llir(typed);
  verify_llir_or_throw(ir);
  return ir;
}

void check_program(const fs::path& entry) {
  Program p = load_program(entry);
  monomorphize(p);
  (void)typecheck(p);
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

#ifdef _WIN32
static bool program_uses_gui(const Program& p) {
  for (const auto& fn : p.funcs) {
    if (fn.abi_name.rfind("mylang_gui_", 0) == 0) return true;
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

// Emit a standard 32-bit Win32 .res file containing RT_MANIFEST (type 24,
// id 1) so link.exe / lld-link embed the manifest directly without needing
// external mt.exe or rc.exe on PATH.
static void write_manifest_res_file(const fs::path& path, const char* xml) {
  const uint32_t data_size = static_cast<uint32_t>(std::strlen(xml));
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
  // 32-byte RT_MANIFEST (24), CREATEPROCESS_MANIFEST_RESOURCE_ID (1) header.
  write_u32_le(out, data_size); // DataSize
  write_u32_le(out, 32);        // HeaderSize
  write_u16_le(out, 0xFFFF);    // Type ordinal prefix
  write_u16_le(out, 24);        // RT_MANIFEST
  write_u16_le(out, 0xFFFF);    // Name ordinal prefix
  write_u16_le(out, 1);         // CREATEPROCESS_MANIFEST_RESOURCE_ID
  write_u32_le(out, 0);         // DataVersion
  write_u16_le(out, 0x0030);    // MemoryFlags (MOVEABLE | PURE)
  write_u16_le(out, 0x0409);    // LanguageId (en-US)
  write_u32_le(out, 0);         // Version
  write_u32_le(out, 0);         // Characteristics
  out.write(xml, data_size);
  const uint32_t pad = (4 - (data_size % 4)) % 4;
  for (uint32_t i = 0; i < pad; ++i) out.put('\0');
}
#endif

void build_executable_from_file(const fs::path& entry, const fs::path& output,
                                const fs::path* emit_ir, bool gui_subsystem) {
  Program program = load_program(entry);
#ifdef _WIN32
  const bool uses_gui = program_uses_gui(program);
#endif
  std::string llir = compile_program(program);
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

  std::string clang = find_clang();
  std::vector<std::string> link_args = {ll_path.string(), "-O2",
                                        "-Wno-override-module"};
  for (const auto& lib : dedupe_links(program.links)) link_args.push_back(lib);
  for (const auto& arg : extra_link_args()) link_args.push_back(arg);
  link_args.push_back(runtime_c_file().string());
#ifdef _WIN32
  const bool is_mingw = clang_is_mingw_target(clang);
  if (!is_mingw) {
    link_args.push_back("-llegacy_stdio_definitions");
  }
  link_args.push_back("-lws2_32");
  link_args.push_back("-luser32");
  link_args.push_back("-lgdi32");
  link_args.push_back("-lcomctl32");
  link_args.push_back("-lcomdlg32");
  link_args.push_back("-lshell32");
  fs::path manifest_res_path;
  if (uses_gui) {
    manifest_res_path = tmp_dir / (unique_temp_stem("manifest") + ".res");
    write_manifest_res_file(manifest_res_path, kWin32CommonControlsManifest);
    link_args.push_back(manifest_res_path.string());
    if (!is_mingw) link_args.push_back("-Wl,/MANIFEST:NO");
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
  link_args.push_back("-ldl");
  link_args.push_back("-lm");
  link_args.push_back("-lpthread");
#endif
  link_args.push_back("-o");
  link_args.push_back(output.string());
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

int run_program_file(const fs::path& entry) {
  fs::path tmp_dir = fs::temp_directory_path() / "mylangc";
  fs::create_directories(tmp_dir);
  std::string stem = unique_temp_stem("run");
#ifdef _WIN32
  fs::path exe = tmp_dir / (stem + ".exe");
#else
  fs::path exe = tmp_dir / stem;
#endif
  build_executable_from_file(entry, exe, nullptr);
  int rc = run_process(exe.string(), {});
  std::error_code ec;
  fs::remove(exe, ec);
  return rc;
}