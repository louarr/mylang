# Project Manifest (`mylang.toml`)

`mylang.toml` defines project metadata, entry point, output binary, build flags, and extra module search paths for both the `mylangc` CLI and the Mylang IDE.

## Discovery

Both `mylangc` and the Mylang IDE search upward from the starting directory (the current working directory for CLI commands, or the active file's directory in the IDE) up to **16 parent directories** until a `mylang.toml` file is found.

Relative paths in `mylang.toml` (`entry`, `output`, and `lib_paths`) are resolved relative to the directory containing `mylang.toml`.

## Schema & Keys

Keys may appear at the top level or under `[project]` and `[build]` sections. Other `[sections]` are ignored. Comments begin with `#`.

```toml
[project]
name = "my_app"
version = "0.1.0"
entry = "src/main.myl"

[build]
output = "out/my_app.exe"
gui = false
debug = false
dynamic_crt = true
optimize_size = true        # alias: size = true
toolchain = "auto"          # "auto" | "mingw" | "msvc"
clang = ""                  # optional explicit path to clang executable
verbose = false             # print chosen clang, target, runtime cache, and link cmd
lib_paths = ["vendor", "../shared/lib"]
```

### Reference

| Key | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `name` | `str` | `"app"` (CLI) / folder name (IDE) | Project name. Used as the default executable stem (`out/<name>.exe` on Windows, `out/<name>` on Unix) when `output` is omitted. |
| `version` | `str` | `"0.1.0"` | Project version string. |
| `entry` | `str` | `"src/main.myl"` | Main `.myl` source file to compile, run, or check. |
| `output` | `str` | `out/<name>.exe` | Output executable path for `mylangc build`. |
| `gui` | `bool` | `false` | Build as a Windows GUI subsystem app without a console window (same as `--gui`). |
| `debug` | `bool` | `false` | Emit debug trace support (same as `--debug`). |
| `dynamic_crt` | `bool` | `false` | Link MSVC builds with Hybrid CRT (dynamic Windows UCRT + static `libvcruntime`) for smaller binaries without needing `VCRUNTIME140.dll` (same as `--dynamic-crt`; CLI). |
| `optimize_size` | `bool` | `false` | Optimize for smallest binary size (`-Oz`, same as `--size`; alias: `size`; CLI). |
| `toolchain` | `str` | `"auto"` | Select Windows Clang toolchain: `"auto"` (use `MYLANG_CLANG` or default), `"mingw"` (prefer `llvm-mingw` / MinGW clang), or `"msvc"` (prefer LLVM-MSVC clang). Same as `--toolchain`. |
| `clang` | `str` | `""` | Explicit path to the `clang` executable (overrides `MYLANG_CLANG` and toolchain auto-discovery; same as `--clang`). |
| `verbose` | `bool` | `false` | Print resolved `clang` path, target triple, runtime cache status, and link command to stderr (same as `-v` / `--verbose` or `MYLANG_VERBOSE=1`). |
| `lib_paths` | `[str]` | `[]` | Additional directories searched for `import` statements. Supports single-line and multi-line `[ ... ]` string arrays. |

## Examples

### Console Application

```toml
[project]
name = "hello_cli"
version = "0.1.0"
entry = "src/main.myl"

[build]
output = "out/hello_cli.exe"
dynamic_crt = true
```

### Small Native Windows GUI App

```toml
[project]
name = "notepad"
version = "0.1.0"
entry = "src/main.myl"

[build]
output = "out/notepad.exe"
gui = true
dynamic_crt = true
optimize_size = true
```

### Library with Local Dependencies

```toml
[project]
name = "my_lib"
version = "0.1.0"
entry = "tests/lib_test.myl"

[build]
output = "out/my_lib_test.exe"
lib_paths = [
  "src",
  "../common/lib",
]
```

## CLI Usage

Omit the target (when inside the project directory) or pass a **project directory** (or `mylang.toml` path directly) from anywhere:

```powershell
# Scaffold a new project
mylangc init my_app              # CLI app (default: --cli)
mylangc init my_gui --gui        # Native Win32 GUI app
mylangc init my_lib --lib        # Library + lib/test suite

# Inside the project directory
mylangc build              # builds entry -> output with manifest flags
mylangc run                # builds and runs entry
mylangc run -- --help      # passes arguments after -- to the program
mylangc test               # discovers and runs tests/*_test.myl
mylangc test --filter lib  # runs matching *_test.myl files
mylangc check              # type-checks entry
mylangc ir -o out/app.ll   # emits LLVM IR for entry

# From outside the project directory
mylangc build path/to/my_app
mylangc run path/to/my_app -- --help
mylangc test path/to/my_app
mylangc check path/to/my_app
mylangc ir path/to/my_app -o out/app.ll
mylangc build path/to/my_app/mylang.toml
```

### Overrides & Module Search Order

- Passing `-o <path>`, `--toolchain <auto|mingw|msvc>`, or `--clang <path>` overrides the corresponding field from `mylang.toml`.
- Boolean flags passed on the CLI (`--gui`, `--debug`, `--dynamic-crt`, `--size`, `-v`/`--verbose`) combine with manifest flags (if either is `true`, the flag is enabled).
- Module imports are resolved in this order:
  1. CLI `-I` / `--lib-path` directories
  2. `lib_paths` from `mylang.toml`
  3. `MYLANG_PATH` and `MYLANG_LIB_DIR` environment variables
  4. The compiler's bundled `lib/` directory

## Mylang IDE Integration

- **Build Menu & Command Palette**: `Build: Run Project (mylang.toml)` and `Build: Build Project (mylang.toml)` automatically locate and build the nearest manifest.
- **Project Templates**: Creating a new Console, GUI, or Library project in the IDE automatically generates a matching `mylang.toml`.
