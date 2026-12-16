#include "driver.hpp"
#include "diag.hpp"
#include "lsp.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static void usage() {
  std::cerr
      << "mylangc — mylang compiler (C++)\n"
      << "  mylangc build [<input.myl|project_dir>] [-o <out.exe>] [-I <dir>] [--emit-ir <out.ll>] [--gui] [--debug] [--dynamic-crt] [--size] [--toolchain auto|mingw|msvc] [--clang <path>] [-v|--verbose]\n"
      << "  mylangc ir [<input.myl|project_dir>] [-o <out.ll>] [-I <dir>]\n"
      << "  mylangc run [-I <dir>] [--toolchain auto|mingw|msvc] [--clang <path>] [-v|--verbose] [<input.myl|project_dir>] [-- args...]\n"
      << "  mylangc check [-I <dir>] [<input.myl|project_dir>]\n"
      << "  mylangc lsp [-I <dir>]\n"
      << "  (omit target or pass a project directory / mylang.toml to use a project manifest)\n";
}

static bool is_project_target(const fs::path& p) {
  if (p.empty()) return true;
  std::error_code ec;
  if (fs::is_directory(p, ec)) return true;
  if (p.filename() == "mylang.toml") return true;
  return false;
}

static ProjectManifest load_project_target(const fs::path& target) {
  fs::path start = target.empty() ? fs::current_path() : target;
  ProjectManifest m = find_and_load_manifest(start);
  if (!m.found) {
    if (target.empty())
      throw std::runtime_error("no input file given and no mylang.toml found");
    throw std::runtime_error("no mylang.toml found in: " + target.string());
  }
  return m;
}

static fs::path resolve_manifest_entry(const ProjectManifest& m) {
  if (!m.found)
    throw std::runtime_error("no input file given and no mylang.toml found");
  std::string ent = m.entry.empty() ? "src/main.myl" : m.entry;
  fs::path p(ent);
  if (p.is_relative()) p = m.root_dir / p;
  return p;
}

static fs::path resolve_manifest_output(const ProjectManifest& m) {
  if (!m.output.empty()) {
    fs::path p(m.output);
    return p.is_relative() ? (m.root_dir / p) : p;
  }
  std::string base = m.name.empty() ? "app" : m.name;
#ifdef _WIN32
  base += ".exe";
#endif
  return m.root_dir / "out" / base;
}

int main(int argc, char** argv) {
  try {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) {
      usage();
      return 1;
    }

    if (args[0] == "lsp") {
      for (size_t i = 1; i < args.size(); ++i) {
        if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size()) {
          add_lib_search_path(args[++i]);
        } else {
          throw std::runtime_error("unexpected argument: " + args[i]);
        }
      }
      return run_lsp_server();
    }
    if (args[0] == "check") {
      fs::path input;
      for (size_t i = 1; i < args.size(); ++i) {
        if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size()) {
          add_lib_search_path(args[++i]);
        } else if (input.empty()) {
          input = args[i];
        } else {
          throw std::runtime_error("unexpected argument: " + args[i]);
        }
      }
      if (is_project_target(input)) {
        input = resolve_manifest_entry(load_project_target(input));
      }
      check_program(input);
      std::cout << "ok\n";
      return 0;
    }
    if (args[0] == "build") {
      fs::path input;
      fs::path output;
      fs::path emit_ir;
      bool have_emit = false;
      bool gui_subsystem = false;
      bool debug_trace = false;
      bool dynamic_crt = false;
      bool optimize_size = false;
      bool verbose = false;
      std::string toolchain;
      std::string clang_override;
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size())
          output = args[++i];
        else if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size())
          add_lib_search_path(args[++i]);
        else if (args[i] == "--emit-ir" && i + 1 < args.size()) {
          emit_ir = args[++i];
          have_emit = true;
        } else if (args[i] == "--gui") {
          gui_subsystem = true;
        } else if (args[i] == "--debug") {
          debug_trace = true;
        } else if (args[i] == "--dynamic-crt") {
          dynamic_crt = true;
        } else if (args[i] == "--size" || args[i] == "-Oz") {
          optimize_size = true;
        } else if (args[i] == "-v" || args[i] == "--verbose") {
          verbose = true;
        } else if (args[i] == "--toolchain" && i + 1 < args.size()) {
          toolchain = args[++i];
        } else if (args[i] == "--clang" && i + 1 < args.size()) {
          clang_override = args[++i];
        } else if (input.empty())
          input = args[i];
        else
          throw std::runtime_error("unexpected argument: " + args[i]);
      }
      if (is_project_target(input)) {
        ProjectManifest m = load_project_target(input);
        input = resolve_manifest_entry(m);
        if (output.empty()) output = resolve_manifest_output(m);
        if (m.gui) gui_subsystem = true;
        if (m.debug) debug_trace = true;
        if (m.dynamic_crt) dynamic_crt = true;
        if (m.optimize_size) optimize_size = true;
        if (m.verbose) verbose = true;
        if (toolchain.empty() && !m.toolchain.empty()) toolchain = m.toolchain;
        if (clang_override.empty() && !m.clang.empty()) clang_override = m.clang;
      }
      if (input.empty() || output.empty()) {
        usage();
        return 1;
      }
      if (output.has_parent_path())
        fs::create_directories(output.parent_path());
      build_executable_from_file(input, output, have_emit ? &emit_ir : nullptr,
                                 gui_subsystem, debug_trace, dynamic_crt,
                                 optimize_size, verbose, toolchain,
                                 clang_override);
      std::cout << "wrote " << output.string() << "\n";
      return 0;
    }
    if (args[0] == "ir") {
      fs::path input;
      fs::path output;
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size())
          output = args[++i];
        else if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size())
          add_lib_search_path(args[++i]);
        else if (input.empty())
          input = args[i];
        else
          throw std::runtime_error("unexpected argument: " + args[i]);
      }
      if (is_project_target(input)) {
        input = resolve_manifest_entry(load_project_target(input));
      }
      auto ll = compile_to_llir_file(input);
      if (!output.empty()) {
        if (output.has_parent_path())
          fs::create_directories(output.parent_path());
        std::ofstream out(output);
        out << ll;
      } else {
        std::cout << ll;
      }
      return 0;
    }
    if (args[0] == "run") {
      fs::path input;
      std::vector<std::string> prog_args;
      bool verbose = false;
      std::string toolchain;
      std::string clang_override;
      size_t i = 1;
      for (; i < args.size(); ++i) {
        if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size()) {
          add_lib_search_path(args[++i]);
        } else if (args[i] == "-v" || args[i] == "--verbose") {
          verbose = true;
        } else if (args[i] == "--toolchain" && i + 1 < args.size()) {
          toolchain = args[++i];
        } else if (args[i] == "--clang" && i + 1 < args.size()) {
          clang_override = args[++i];
        } else if (args[i] == "--") {
          break;
        } else {
          input = args[i++];
          break;
        }
      }
      if (is_project_target(input)) {
        ProjectManifest m = load_project_target(input);
        input = resolve_manifest_entry(m);
        if (m.verbose) verbose = true;
        if (toolchain.empty() && !m.toolchain.empty()) toolchain = m.toolchain;
        if (clang_override.empty() && !m.clang.empty()) clang_override = m.clang;
      }
      if (i < args.size() && args[i] == "--") ++i;
      for (; i < args.size(); ++i) prog_args.push_back(args[i]);
      return run_program_file(input, prog_args, verbose, toolchain,
                              clang_override);
    }
    usage();
    return 1;
  } catch (const diag::Error& e) {
    std::cerr << e.what() << "\n";
    return 1;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}