#pragma once
#include "ast.hpp"
#include <filesystem>
#include <string>
#include <vector>

Program load_program(const std::filesystem::path& entry);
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
                                bool debug_trace = false);
int run_program_file(const std::filesystem::path& entry,
                     const std::vector<std::string>& prog_args = {});
std::string compile_to_llir_file(const std::filesystem::path& entry);