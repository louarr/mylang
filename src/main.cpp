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
      << "  mylangc build [<input.myl>] [-o <out.exe>] [-I <dir>] [--emit-ir <out.ll>] [--gui] [--debug] [--dynamic-crt] [--size]\n"
      << "  mylangc ir [<input.myl>] [-o <out.ll>] [-I <dir>]\n"
      << "  mylangc run [-I <dir>] [<input.myl>] [-- args...]\n"
      << "  mylangc check [-I <dir>] [<input.myl>]\n"
      << "  mylangc lsp [-I <dir>]\n"
      << "  (omit <input.myl> to use mylang.toml in the current or parent directory)\n";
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
      if (input.empty()) {
        input = resolve_manifest_entry(find_and_load_manifest(fs::current_path()));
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
        } else if (input.empty())
          input = args[i];
        else
          throw std::runtime_error("unexpected argument: " + args[i]);
      }
      if (input.empty()) {
        ProjectManifest m = find_and_load_manifest(fs::current_path());
        input = resolve_manifest_entry(m);
        if (output.empty()) output = resolve_manifest_output(m);
        if (m.gui) gui_subsystem = true;
        if (m.debug) debug_trace = true;
        if (m.dynamic_crt) dynamic_crt = true;
        if (m.optimize_size) optimize_size = true;
      }
      if (input.empty() || output.empty()) {
        usage();
        return 1;
      }
      if (output.has_parent_path())
        fs::create_directories(output.parent_path());
      build_executable_from_file(input, output, have_emit ? &emit_ir : nullptr,
                                 gui_subsystem, debug_trace, dynamic_crt,
                                 optimize_size);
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
      if (input.empty()) {
        input = resolve_manifest_entry(find_and_load_manifest(fs::current_path()));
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
      size_t i = 1;
      for (; i < args.size(); ++i) {
        if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size()) {
          add_lib_search_path(args[++i]);
        } else if (args[i] == "--") {
          break;
        } else {
          input = args[i++];
          break;
        }
      }
      if (input.empty()) {
        input = resolve_manifest_entry(find_and_load_manifest(fs::current_path()));
      }
      if (i < args.size() && args[i] == "--") ++i;
      for (; i < args.size(); ++i) prog_args.push_back(args[i]);
      return run_program_file(input, prog_args);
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