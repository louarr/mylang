# AGENTS.md — Mylang Repository Guide

## Build & Test
- Quick check: `pwsh -File tools/dev.ps1 doctor`
- Build compiler (`build-cpp/mylangc.exe`): `pwsh -File tools/dev.ps1 build` (pass `-Clean` for a clean rebuild)
- Run CTest suite: `pwsh -File tools/dev.ps1 test` (supports `-Filter <regex>`, `-All` for `mail_client --headless-check`)
- Check unregistered golden tests: `pwsh -File tools/dev.ps1 check-golden`
- Portable presets live in `CMakePresets.json`; machine-specific overrides (e.g. Scoop `w64devkit` sysroot) belong in gitignored `CMakeUserPresets.json`.

## Toolchain & Runtime Cache
- `mylangc` auto-discovers `clang` via `MYLANG_CLANG`, `PATH`, and standard Windows LLVM/MinGW paths (`C:\Program Files\LLVM`, `C:\bin\llvm-mingw`, `C:\llvm-mingw`, MSYS2).
- `mylang_rt.c` and `mylang_debug.c` compile once into `%TEMP%\mylangc\rt_cache` with cross-process `.lock` coordination; disable with `MYLANG_NO_RT_CACHE=1` or clear via `tools/dev.ps1 clear-cache`.

## Mylang Coding & Safety Conventions
- Use bare stdlib imports (`import str`, `import mail`, `import gui`, etc.), never `import lib.xxx`.
- Arrays `[T]` are passed by value (header copy); functions that `push` must return the updated array.
- Never call `.free()` on `[u8]` returned by `bytes_from_ptr` (e.g., `fs.try_read_u8`); use `defer` at function scope, not inside loops or short-lived `match` arms.
- In f-strings `{...}`, avoid nested escaped quotes (`\"`)—bind a local `let` variable first.
- Keep C runtime files warning-free under GCC/Clang (`-Wall -Wextra`) and MSVC (`/W3`), with POSIX `#else` stubs for Win32-specific modules.

## Documentation Sync
- Keep `docs/LANGUAGE.md`, `docs/STDLIB.md`, `docs/help/stdlib.html`, and `README.md` in sync with any language, compiler, or stdlib change.
