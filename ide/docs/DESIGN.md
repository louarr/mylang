# Mylang IDE — Design & Architecture

## 1. Goals

Build a fast, native, self-hosted IDE for **mylang** written entirely in `mylang`:

- **Zero external editor DLLs** — powered by `lib.gui`'s retained-frame `CustomControl` + `lib.mylang_syntax`'s `GapBuffer`, `UndoStack`, `EditorTheme`, and `EditorConfig`.
- **Sub-millisecond editing & scrolling** even on 10,000+ line files.
- **First-class `mylangc` workflow** — one-keystroke `check`, `run`, and `build` with `file:line:col` diagnostic parsing and jump-to-line navigation.
- **Clean modular layout** matching the canonical `mylang` project structure (`src/`, `tests/`, `docs/`, `out/`, `README.md`).

## 2. Module Architecture

```text
ide/src/main.myl  (Win32 IDE Shell + Pure Mylang Editor Control)
   ├── ide/src/config.myl     ──► lib.toml, lib.fs, lib.mylang_syntax (EditorConfig / EditorTheme)
   ├── ide/src/workspace.myl  ──► lib.process, lib.path, lib.os (folder tree & file filters)
   └── ide/src/runner.myl     ──► lib.process, lib.path, lib.fs (mylangc check/build/run & diagnostics)
```

### Module Responsibilities

| Module | Responsibility |
| --- | --- |
| `src/main.myl` | Main Win32 `Window`, native menu bar (`File`, `Build`, `View`, `Font`, `Indent`, `Options`), flex toolbar, draggable `Splitter` (`TreeView` Project Explorer + Pure `mylang` `CustomControl` Editor + Output/Diagnostics log), keyboard shortcuts, and status bar. |
| `src/config.myl` | `IdeConfig` struct, `EditorConfig`/`EditorTheme` conversion, and TOML persistence (`ide/ide_settings.toml`). |
| `src/workspace.myl` | Recursive-ready directory enumeration (`FileEntry`), ignored build/VCS directory filtering, and editable file extension filtering. |
| `src/runner.myl` | Locates `mylangc`, invokes `check`/`build`/`run` with `no_window(true)`, captures combined stdout/stderr, and parses `file:line:col: message` diagnostics (including Windows drive-letter paths). |
| `tests/ide_core_test.myl` | Headless automated tests for `config`, `runner`, and `workspace`. |

## 3. UI Layout

```text
+-----------------------------------------------------------------------------+
| File   Build   View   Font   Indent   Options                               |
+-----------------------------------------------------------------------------+
| [Open Folder] [New] [Save] | [Check F7] [Run F5] [Build F6] | [Find...] [>] |
+--------------------+--------------------------------------------------------+
| Project Explorer   | Active File Path / Dirty Marker                        |
|  > src             |  1 │ # Pure mylang CustomControl Editor                |
|    main.myl        |  2 │ import lib.gui                                    |
|    config.myl      |  3 │ ...                                               |
|  > tests           |                                                   [||] |
|    ide_core_test   +--------------------------------------------------------+
|                    | Output / Diagnostics (mylangc check / run / build)     |
+--------------------+--------------------------------------------------------+
| main.myl | Dark Slate | Spaces:2 | 15pt | Ln 1, Col 1 | 120 us              |
+-----------------------------------------------------------------------------+
```

## 4. Roadmap

- **M1 (Completed — Core IDE Shell):** Modular project layout, pure `mylang` editor control with configurable themes/fonts/ligatures/indent/options, `TreeView` Project Explorer, `mylangc check`/`run`/`build`, diagnostic line jump, `Save / Don't Save / Cancel` prompt, and TOML settings persistence.
- **M2 (Completed — Multi-Tab Buffers):** Theme-matched custom-drawn tab bar (`ide/src/tabs.myl`) with per-tab `GapBuffer`, `UndoStack`, cursor/scroll/selection/breakpoint state, dirty (`*`) indicators, click/middle-click/`×`/`Ctrl+W` close, `+`/`Ctrl+N` new tab, `Ctrl+Tab`/`Ctrl+Shift+Tab` cycling, deduplicated file opening, and multi-tab `Save / Don't Save / Cancel` on exit.
- **M3 (Completed — 3-Zone Docking, Problems Panel & Symbol Outline):** Full-height Left/Right and center Bottom dockable zones with translucent guides, overlay drag-bar sash resizing, right-click move menu, live **Symbols** outline panel (`ide/src/symbols.myl`), and clickable **Problems** panel with cross-file diagnostic navigation and live tab error count.
- **M4 (Completed — Integrated Debugger):** Native `mylangc build --debug` instrumentation + `src/runtime/mylang_debug.c` stepping runtime wired to the IDE's breakpoint gutter, live `debug_line` highlight, **Debug** panel (Call Stack & Local Variables inspector), and `F9` / `F10` / `F11` / `Shift+F11` / `Shift+F5` stepping controls.
- **M5 (Completed — Project Templates & Formatting):** Built-in **"New Mylang Project"** modal wizard (`ide/src/templates.myl` with `Console App`, `GUI App (Win32)`, and `Library & Tests` templates) and pure-`mylang` automatic source formatter (`ide/src/formatter.myl`, `File -> Format Document (Ctrl+Shift+F)`, single-step Undo, and persisted `Options -> Format on Save`).
