#include "driver.hpp"
#include "diag.hpp"
#include "lsp.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static void usage() {
  std::cerr
      << "mylangc — mylang compiler (C++)\n"
      << "  mylangc init [<dir>] [--cli|--gui|--lib] [--name <name>] [--force]\n"
      << "  mylangc build [<input.myl|project_dir>] [-o <out.exe>] [-I <dir>] [--emit-ir <out.ll>] [--gui] [--debug] [--dynamic-crt] [--size] [--toolchain auto|mingw|msvc] [--clang <path>] [-v|--verbose]\n"
      << "  mylangc ir [<input.myl|project_dir>] [-o <out.ll>] [-I <dir>]\n"
      << "  mylangc run [-I <dir>] [--toolchain auto|mingw|msvc] [--clang <path>] [-v|--verbose] [<input.myl|project_dir>] [-- args...]\n"
      << "  mylangc test [<dir|file.myl>] [-I <dir>] [--filter <substr>] [--toolchain auto|mingw|msvc] [--clang <path>] [-v|--verbose]\n"
      << "  mylangc check [-I <dir>] [<input.myl|project_dir>]\n"
      << "  mylangc lsp [-I <dir>]\n"
      << "  (omit target or pass a project directory / mylang.toml to use a project manifest)\n";
}

static void write_scaffold_file(const fs::path& p, const std::string& content) {
  if (p.has_parent_path()) fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  if (!out) throw std::runtime_error("failed to write file: " + p.string());
  out << content;
}

static int run_init_command(const std::vector<std::string>& args) {
  fs::path dir = ".";
  bool have_dir = false;
  std::string kind = "cli";
  std::string name;
  bool force = false;

  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--cli") {
      kind = "cli";
    } else if (args[i] == "--gui") {
      kind = "gui";
    } else if (args[i] == "--lib") {
      kind = "lib";
    } else if (args[i] == "--force") {
      force = true;
    } else if (args[i] == "--name" && i + 1 < args.size()) {
      name = args[++i];
    } else if (!args[i].empty() && args[i][0] == '-') {
      throw std::runtime_error("unexpected argument: " + args[i]);
    } else if (!have_dir) {
      dir = args[i];
      have_dir = true;
    } else {
      throw std::runtime_error("unexpected argument: " + args[i]);
    }
  }

  fs::path abs_dir = fs::weakly_canonical(fs::absolute(dir));
  if (name.empty()) {
    name = abs_dir.filename().string();
    if (name.empty() || name == "." || name == "..") name = "my_app";
  }

  fs::path manifest_path = abs_dir / "mylang.toml";
  std::error_code ec;
  if (fs::exists(manifest_path, ec) && !force) {
    throw std::runtime_error("mylang.toml already exists in " +
                             abs_dir.string() + " (pass --force to overwrite)");
  }

  fs::create_directories(abs_dir);

#ifdef _WIN32
  const std::string exe_ext = ".exe";
#else
  const std::string exe_ext = "";
#endif

  std::vector<fs::path> created;
  auto emit = [&](const fs::path& rel, const std::string& content) {
    fs::path full = abs_dir / rel;
    write_scaffold_file(full, content);
    created.push_back(rel);
  };

  if (kind == "gui") {
    emit("mylang.toml",
         "[project]\n"
         "name = \"" + name + "\"\n"
         "version = \"0.1.0\"\n"
         "entry = \"src/main.myl\"\n\n"
         "[build]\n"
         "output = \"out/" + name + exe_ext + "\"\n"
         "gui = true\n"
         "dynamic_crt = true\n"
         "optimize_size = true\n");

    emit("src/main.myl",
         "# " + name + " — Native Win32 GUI Application\n"
         "import gui\n\n"
         "def main() -> int\n"
         "  let win = gui.window(title: \"" + name + "\", width: 420, height: 220, resizable: false)\n"
         "  win.set_padding(16, 10)\n"
         "  win.center()\n\n"
         "  let count = 0\n"
         "  let heading = win.label(\"Welcome to " + name + "\", width: 380, size: 13, bold: true)\n"
         "  let name_box = win.input(\"mylang\", placeholder: \"Enter your name...\", width: 380)\n"
         "  let status_lbl = win.label(\"Clicks: 0\", width: 380)\n\n"
         "  win.begin_row(8)\n"
         "  let btn_hi = win.button(\"Say Hello\", width: 120, height: 30)\n"
         "  let btn_inc = win.button(\"Increment\", width: 120, height: 30)\n"
         "  win.end_row()\n\n"
         "  win.on_click(btn_hi, fn()\n"
         "    let who = name_box.text()\n"
         "    if who.len() == 0\n"
         "      who = \"world\"\n"
         "    end\n"
         "    heading.set_text(f\"Hello, {who}!\")\n"
         "  end)\n\n"
         "  win.on_click(btn_inc, fn()\n"
         "    count += 1\n"
         "    status_lbl.set_text(f\"Clicks: {count}\")\n"
         "  end)\n\n"
         "  win.run()\n"
         "  win.free()\n"
         "  return 0\n"
         "end\n");

    emit("README.md",
         "# " + name + "\n\n"
         "A native Win32 GUI application written in **mylang**.\n\n"
         "## Commands\n\n"
         "```powershell\n"
         "mylangc check\n"
         "mylangc run\n"
         "mylangc build\n"
         "```\n");
  } else if (kind == "lib") {
    emit("mylang.toml",
         "[project]\n"
         "name = \"" + name + "\"\n"
         "version = \"0.1.0\"\n"
         "entry = \"tests/lib_test.myl\"\n\n"
         "[build]\n"
         "output = \"out/" + name + "_test" + exe_ext + "\"\n"
         "lib_paths = [\"src\"]\n");

    emit("src/lib.myl",
         "# " + name + " — Reusable Mylang Library\n\n"
         "def add(a: int, b: int) -> int\n"
         "  return a + b\n"
         "end\n\n"
         "def greet(target: str) -> str\n"
         "  return f\"Hello from " + name + ", {target}!\"\n"
         "end\n");

    emit("tests/lib_test.myl",
         "# Unit tests for " + name + "\n"
         "import test\n"
         "import \"../src/lib.myl\" as lib\n\n"
         "def main() -> int\n"
         "  let s = test.suite(\"" + name + "\")\n"
         "  s.it(\"adds two integers\", fn(t: test.T) -> void\n"
         "    t.eq_int(lib.add(2, 3), 5, \"2 + 3 == 5\")\n"
         "  end)\n"
         "  s.it(\"greets target\", fn(t: test.T) -> void\n"
         "    t.eq_str(lib.greet(\"world\"), \"Hello from " + name + ", world!\", \"greeting\")\n"
         "  end)\n"
         "  return s.finish()\n"
         "end\n");

    emit("README.md",
         "# " + name + "\n\n"
         "A reusable library written in **mylang**.\n\n"
         "## Commands\n\n"
         "```powershell\n"
         "mylangc test\n"
         "mylangc check\n"
         "```\n");
  } else {
    emit("mylang.toml",
         "[project]\n"
         "name = \"" + name + "\"\n"
         "version = \"0.1.0\"\n"
         "entry = \"src/main.myl\"\n\n"
         "[build]\n"
         "output = \"out/" + name + exe_ext + "\"\n"
         "dynamic_crt = true\n"
         "optimize_size = true\n");

    emit("src/main.myl",
         "# " + name + " — Mylang Console Application\n\n"
         "def greet(target: str) -> str\n"
         "  return f\"Hello from " + name + ", {target}!\"\n"
         "end\n\n"
         "def main() -> int\n"
         "  print(greet(\"mylang\"))\n"
         "  return 0\n"
         "end\n");

    emit("tests/main_test.myl",
         "# Unit tests for " + name + "\n"
         "import test\n"
         "import \"../src/main.myl\" as app\n\n"
         "def main() -> int\n"
         "  let s = test.suite(\"" + name + "\")\n"
         "  s.it(\"greets target\", fn(t: test.T) -> void\n"
         "    t.eq_str(app.greet(\"world\"), \"Hello from " + name + ", world!\", \"greeting\")\n"
         "  end)\n"
         "  return s.finish()\n"
         "end\n");

    emit("README.md",
         "# " + name + "\n\n"
         "A console application written in **mylang**.\n\n"
         "## Commands\n\n"
         "```powershell\n"
         "mylangc check\n"
         "mylangc run\n"
         "mylangc test\n"
         "mylangc build\n"
         "```\n");
  }

  std::cout << "initialized " << kind << " project '" << name << "' in "
            << abs_dir.string() << "\n";
  for (const auto& rel : created) {
    std::cout << "  created " << rel.generic_string() << "\n";
  }
  return 0;
}

static bool ends_with(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static int run_test_command(const std::vector<std::string>& args) {
  fs::path target;
  std::string filter;
  bool verbose = false;
  std::string toolchain;
  std::string clang_override;

  for (size_t i = 1; i < args.size(); ++i) {
    if ((args[i] == "-I" || args[i] == "--lib-path") && i + 1 < args.size()) {
      add_lib_search_path(args[++i]);
    } else if (args[i] == "--filter" && i + 1 < args.size()) {
      filter = args[++i];
    } else if (args[i] == "-v" || args[i] == "--verbose") {
      verbose = true;
    } else if (args[i] == "--toolchain" && i + 1 < args.size()) {
      toolchain = args[++i];
    } else if (args[i] == "--clang" && i + 1 < args.size()) {
      clang_override = args[++i];
    } else if (!args[i].empty() && args[i][0] == '-') {
      throw std::runtime_error("unexpected argument: " + args[i]);
    } else if (target.empty()) {
      target = args[i];
    } else {
      throw std::runtime_error("unexpected argument: " + args[i]);
    }
  }

  std::vector<fs::path> test_files;
  fs::path display_base = fs::current_path();
  std::error_code ec;

  if (!target.empty() && fs::is_regular_file(target, ec) &&
      target.filename() != "mylang.toml") {
    test_files.push_back(target);
  } else {
    fs::path start = target.empty() ? fs::current_path() : target;
    ProjectManifest m = find_and_load_manifest(start);
    fs::path search_root;
    if (m.found) {
      display_base = m.root_dir;
      if (m.verbose) verbose = true;
      if (toolchain.empty() && !m.toolchain.empty()) toolchain = m.toolchain;
      if (clang_override.empty() && !m.clang.empty()) clang_override = m.clang;
      fs::path tests_dir = m.root_dir / "tests";
      if (fs::is_directory(tests_dir, ec))
        search_root = tests_dir;
      else
        search_root = m.root_dir;
    } else {
      if (!fs::exists(start, ec)) {
        throw std::runtime_error("test path not found: " + start.string());
      }
      display_base = start;
      fs::path tests_dir = start / "tests";
      if (fs::is_directory(tests_dir, ec))
        search_root = tests_dir;
      else
        search_root = start;
    }

    if (fs::is_directory(search_root, ec)) {
      for (const auto& entry : fs::recursive_directory_iterator(search_root, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = entry.path().filename().string();
        if (!ends_with(fname, "_test.myl")) continue;
        if (!filter.empty() &&
            entry.path().generic_string().find(filter) == std::string::npos) {
          continue;
        }
        test_files.push_back(entry.path());
      }
    }
    std::sort(test_files.begin(), test_files.end());
  }

  if (test_files.empty()) {
    std::cerr << "no *_test.myl files found";
    if (!filter.empty()) std::cerr << " matching '" << filter << "'";
    std::cerr << "\n";
    return 1;
  }

  int passed = 0;
  std::vector<std::string> failed_names;

  for (const auto& tf : test_files) {
    std::error_code rec;
    fs::path rel = fs::relative(tf, display_base, rec);
    std::string label = (!rec && !rel.empty()) ? rel.generic_string() : tf.generic_string();
    std::cout << "=== " << label << " ===\n" << std::flush;
    int rc = 1;
    try {
      rc = run_program_file(tf, {}, verbose, toolchain, clang_override);
    } catch (const diag::Error& e) {
      std::cerr << e.what() << "\n";
      rc = 1;
    } catch (const std::exception& e) {
      std::cerr << "error: " << e.what() << "\n";
      rc = 1;
    }
    if (rc == 0) {
      ++passed;
    } else {
      failed_names.push_back(label);
    }
  }

  const int total = static_cast<int>(test_files.size());
  const int failed = static_cast<int>(failed_names.size());
  std::cout << "\ntest summary: " << passed << "/" << total << " passed";
  if (failed > 0) {
    std::cout << ", " << failed << " failed\n";
    for (const auto& fn : failed_names) {
      std::cout << "  FAIL: " << fn << "\n";
    }
    return 1;
  }
  std::cout << "\n";
  return 0;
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

    if (args[0] == "init") {
      return run_init_command(args);
    }
    if (args[0] == "test") {
      return run_test_command(args);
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
      ProjectManifest build_manifest;
      if (is_project_target(input)) {
        build_manifest = load_project_target(input);
        const ProjectManifest& m = build_manifest;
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
                                 clang_override,
                                 build_manifest.found ? build_manifest.name : "",
                                 build_manifest.found ? build_manifest.version : "");
      std::cout << "wrote " << output.string() << "\n";
      if (build_manifest.found && !build_manifest.assets.empty()) {
        fs::path out_dir = output.has_parent_path() ? output.parent_path() : fs::current_path();
        std::error_code ec;
        fs::path canon_out = fs::weakly_canonical(out_dir, ec);
        size_t copied_files = 0;
        for (const auto& rel_str : build_manifest.assets) {
          if (rel_str.empty()) continue;
          fs::path rel_p(rel_str);
          if (rel_p.is_absolute()) {
            throw std::runtime_error("manifest asset path must be relative: " + rel_str);
          }
          for (const auto& part : rel_p) {
            if (part == "..") {
              throw std::runtime_error("manifest asset path cannot escape project root: " + rel_str);
            }
          }
          fs::path src_p = build_manifest.root_dir / rel_p;
          if (!fs::exists(src_p, ec)) {
            throw std::runtime_error("manifest asset not found: " + src_p.string());
          }
          fs::path dst_p = out_dir / rel_p;
          fs::path canon_src = fs::weakly_canonical(src_p, ec);
          fs::path canon_dst = fs::weakly_canonical(dst_p, ec);
          if (canon_src == canon_dst || canon_src == canon_out) continue;
          if (fs::is_directory(src_p, ec)) {
            for (const auto& entry : fs::recursive_directory_iterator(src_p, ec)) {
              fs::path sub_rel = fs::relative(entry.path(), src_p, ec);
              fs::path sub_dst = dst_p / sub_rel;
              if (entry.is_directory(ec)) {
                fs::create_directories(sub_dst, ec);
              } else if (entry.is_regular_file(ec)) {
                fs::create_directories(sub_dst.parent_path(), ec);
                fs::copy_file(entry.path(), sub_dst, fs::copy_options::overwrite_existing);
                copied_files++;
              }
            }
          } else {
            if (dst_p.has_parent_path()) fs::create_directories(dst_p.parent_path(), ec);
            fs::copy_file(src_p, dst_p, fs::copy_options::overwrite_existing);
            copied_files++;
          }
        }
        if (copied_files > 0) {
          std::cout << "copied " << copied_files << " asset file(s) to " << out_dir.string() << "\n";
        }
      }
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