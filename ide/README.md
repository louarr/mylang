# Mylang IDE

A native Win32 IDE for **mylang**, written in pure `mylang` using `lib.gui` and the retained-frame `CustomControl` syntax-highlighting editor (`lib.mylang_syntax`).

## Project layout

Follows the standard `mylang` project layout:

```text
ide/
├── README.md                  # Build, run, and test instructions
├── docs/
│   └── DESIGN.md              # Architecture, module boundaries, and milestone roadmap
├── src/
│   ├── main.myl               # IDE shell: menus, toolbar, project tree, pure-mylang editor, output panel
│   ├── config.myl             # Persistent TOML settings (ide_settings.toml via lib.toml)
│   ├── workspace.myl          # Folder scanner and file/directory filters
│   └── runner.myl             # mylangc check / build / run integration + file:line:col diagnostic parser
├── tests/
│   └── ide_core_test.myl      # Unit tests for config, diagnostic parser, and workspace helpers
└── out/                       # Compiled executable output (created on build)
```

## Build & Run

From the repository root (`mylang/`):

```powershell
# Build GUI executable
./build-cpp/mylangc.exe build --gui ide/src/main.myl -o ide/out/mylang_ide.exe

# Launch IDE
./ide/out/mylang_ide.exe

# Run unit tests
./build-cpp/mylangc.exe run ide/tests/ide_core_test.myl
```

## Key Features

- **Pure `mylang` Code Editor:** Gap-buffer text store (`O(1)` edits), incremental syntax highlighting, undo/redo (`Ctrl+Z`/`Ctrl+Y`), multi-line `Tab`/`Shift+Tab`, automatic `end`/`else`/`elif` de-indentation, hard/soft tabs with configurable tab width (`2`/`4`/`8`), bracket matching, find (`Ctrl+F`/`F3`), live dark scrollbar, and breakpoint/debug gutter.
- **Project Explorer:** Native `TreeView` folder browser with resizable splitter and automatic `Save / Don't Save / Cancel` protection when switching files or closing.
- **Compiler Integration:** Run `mylangc check` (`F7`), `mylangc run` (`F5`), and `mylangc build` (`F6`) directly from the IDE, with live output and automatic jump-to-first-diagnostic highlighting in the editor.
- **Persistent Settings:** Themes (`Dark Slate`, `Light`, `Monokai`), fonts (`Consolas`, `Cascadia Mono`, `Courier New`, size, bold), indentation, and display toggles are saved to `ide/ide_settings.toml`.

See [`docs/DESIGN.md`](docs/DESIGN.md) for the full architecture and roadmap.
