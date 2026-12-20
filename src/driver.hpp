#pragma once
#include "ast.hpp"
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct LoadedImportInfo {
  std::map<std::string, std::string> mod_aliases;  // local_alias -> canonical_mod
  std::map<std::string, std::pair<std::string, std::string>> selective;  // local_name -> {target_mod, target_sym}
  std::map<std::string, std::map<std::string, std::pair<std::string, std::string>>>
      mod_member_rewrites;
};

struct ProjectManifest {
  bool found = false;
  std::filesystem::path manifest_path;
  std::filesystem::path root_dir;
  std::string name;
  std::string version;
  std::string entry;
  std::string output;
  bool gui = false;
  bool debug = false;
  bool dynamic_crt = false;
  bool optimize_size = false;
  bool verbose = false;
  std::string toolchain;
  std::string clang;
  std::vector<std::string> lib_paths;
  std::vector<std::string> assets;
};

ProjectManifest find_and_load_manifest(const std::filesystem::path& start_path);

Program load_program(const std::filesystem::path& entry,
                     LoadedImportInfo* out_imports = nullptr);
std::string compile_program(Program& program, bool debug_trace = false);
void check_program(const std::filesystem::path& entry);
void check_program_lsp(const std::filesystem::path& entry);
void set_source_overlay(const std::filesystem::path& path, const std::string& text);
void clear_source_overlay(const std::filesystem::path& path);
void clear_all_source_overlays();
void add_lib_search_path(const std::filesystem::path& dir);
void clear_lib_search_paths();

void build_executable_from_file(const std::filesystem::path& entry,
                                const std::filesystem::path& output,
                                const std::filesystem::path* emit_ir = nullptr,
                                bool gui_subsystem = false,
                                bool debug_trace = false,
                                bool dynamic_crt = false,
                                bool optimize_size = false,
                                bool verbose = false,
                                const std::string& toolchain = "",
                                const std::string& clang_override = "",
                                const std::string& app_name = "",
                                const std::string& app_version = "");
int run_program_file(const std::filesystem::path& entry,
                     const std::vector<std::string>& prog_args = {},
                     bool verbose = false,
                     const std::string& toolchain = "",
                     const std::string& clang_override = "");
std::string compile_to_llir_file(const std::filesystem::path& entry);