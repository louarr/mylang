#include "driver.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static void usage() {
  std::cerr
      << "mylangc — mylang compiler (C++)\n"
      << "  mylangc build <input.myl> -o <out.exe> [--emit-ir <out.ll>]\n"
      << "  mylangc ir <input.myl> [-o <out.ll>]\n"
      << "  mylangc run <input.myl>\n";
}

static std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open " + p.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

int main(int argc, char** argv) {
  try {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) {
      usage();
      return 1;
    }
    if (args[0] == "build") {
      fs::path input;
      fs::path output;
      fs::path emit_ir;
      bool have_emit = false;
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size())
          output = args[++i];
        else if (args[i] == "--emit-ir" && i + 1 < args.size()) {
          emit_ir = args[++i];
          have_emit = true;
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
      auto src = read_file(input);
      build_executable(src, output, have_emit ? &emit_ir : nullptr);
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
      auto ll = compile_to_llir(read_file(input));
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
      if (args.size() != 2) {
        usage();
        return 1;
      }
      return run_program(read_file(args[1]));
    }
    usage();
    return 1;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}