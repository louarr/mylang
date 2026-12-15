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
      << "  mylangc build <input.myl> -o <out.exe> [--emit-ir <out.ll>] [--gui] [--debug]\n"
      << "  mylangc ir <input.myl> [-o <out.ll>]\n"
      << "  mylangc run <input.myl> [-- args...]\n"
      << "  mylangc check <input.myl>\n"
      << "  mylangc lsp\n";
}

int main(int argc, char** argv) {
  try {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) {
      usage();
      return 1;
    }
    auto need_input = [&](size_t i) -> fs::path {
      if (i >= args.size()) {
        usage();
        throw std::runtime_error("missing input file");
      }
      return args[i];
    };

    if (args[0] == "lsp") {
      return run_lsp_server();
    }
    if (args[0] == "check") {
      if (args.size() != 2) {
        usage();
        return 1;
      }
      check_program(need_input(1));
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
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size())
          output = args[++i];
        else if (args[i] == "--emit-ir" && i + 1 < args.size()) {
          emit_ir = args[++i];
          have_emit = true;
        } else if (args[i] == "--gui") {
          gui_subsystem = true;
        } else if (args[i] == "--debug") {
          debug_trace = true;
        } else if (input.empty())
          input = args[i];
        else
          throw std::runtime_error("unexpected argument: " + args[i]);
      }
      if (input.empty() || output.empty()) {
        usage();
        return 1;
      }
      if (output.has_parent_path())
        fs::create_directories(output.parent_path());
      build_executable_from_file(input, output, have_emit ? &emit_ir : nullptr,
                                 gui_subsystem, debug_trace);
      std::cout << "wrote " << output.string() << "\n";
      return 0;
    }
    if (args[0] == "ir") {
      fs::path input;
      fs::path output;
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size())
          output = args[++i];
        else if (input.empty())
          input = args[i];
        else
          throw std::runtime_error("unexpected argument: " + args[i]);
      }
      if (input.empty()) {
        usage();
        return 1;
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
      if (args.size() < 2) {
        usage();
        return 1;
      }
      std::vector<std::string> prog_args;
      if (args.size() > 2) {
        size_t start = (args[2] == "--") ? 3 : 2;
        for (size_t i = start; i < args.size(); ++i) prog_args.push_back(args[i]);
      }
      return run_program_file(need_input(1), prog_args);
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