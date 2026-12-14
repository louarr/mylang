# Help Viewer Guide

`examples/help_viewer.myl` is a native Win32 documentation browser built on `lib.gui`'s HTML Lite (`HtmlView`) control and `lib.args`. It supports single help files, multi-topic documentation folders, in-page and cross-topic search, navigation history, custom CSS, dark mode, and command-line launch parameters.

## Quick Start

Run directly with default built-in docs:

```powershell
mylangc run examples/help_viewer.myl
```

Build a standalone executable to pass command-line parameters:

```powershell
mylangc build --gui examples/help_viewer.myl -o build-cpp/help_viewer.exe
./build-cpp/help_viewer.exe docs/HELP_VIEWER.md
./build-cpp/help_viewer.exe --dir docs --topic help_viewer --search "anchor" --zoom 115 --dark
```

When launched with no file or folder arguments, the viewer opens its built-in 5-topic guide (`welcome`, `cli`, `navigation`, `search`, `html_lite`).

## Supported Document Formats

The viewer recognizes HTML (`.html`, `.htm`), Markdown (`.md`), plain text (`.txt`), and zipped help archives (`.zip`, `.mhelp`) — all case-insensitive.

### Zipped Help Archives (`.zip`, `.mhelp`)

Package a single help file or an entire multi-topic folder (with or without `help.index`) into a `.zip` or `.mhelp` archive and open it directly via CLI, **Open...**, or drag-and-drop:

```powershell
Compress-Archive -Path docs/help/* -DestinationPath docs/mylang_help.zip -Force
./build-cpp/help_viewer.exe docs/mylang_help.zip
./build-cpp/help_viewer.exe docs/mylang_help.zip --topic gui --anchor canvas --search "alpha"
```

- Both flat archives (`help.index` at root) and folder-wrapped archives (`help/help.index`) are detected automatically.
- Relative topic links (`topic:cli#commands` or `cli.html#commands`) resolve seamlessly inside the archive.

### HTML (`.html`, `.htm`)

HTML is the native and richest format, rendered directly by `HtmlView` (HTML Lite). Full documents or lightweight HTML fragments both work—`<html>` and `<body>` wrappers are optional.

- **Document Title:** Include `<title>Page Title</title>` to set the title shown in the viewer header and window title (otherwise the filename is used).
- **Section Anchors:** Add `id="..."` to headings or block elements (for example, `<h2 id="install">Installation</h2>`) so `#install` links and `--anchor install` scroll directly to that section.
- **Supported Elements:** Headings (`<h1>`–`<h3>`), paragraphs (`<p>`), inline formatting (`<b>`, `<i>`, `<code>`), preformatted blocks (`<pre>`), ordered and unordered lists (`<ul>`, `<ol>`, `<li>`), `<blockquote>`, `<hr>`, callout boxes (`<div class="callout">...</div>`), and tables (`<table>`, `<tr>`, `<th>`, `<td>` including `colspan` and `rowspan`).
- **Styling:** Supports `<style>` blocks, inline `style="..."` attributes, `border-radius`, `line-height`, and persistent external stylesheets loaded with `--css`.
- **Images:** Local images (`<img src="...">`) are resolved relative to the active file's directory (`base_dir`) and rendered via GDI+.

Example HTML help topic:

```html
<title>Getting Started</title>
<h1>Getting Started</h1>
<div class="callout">
  <b>Tip:</b> Jump to <a href="#install">Installation</a> or open the
  <a href="reference.html#api">API Reference</a>.
</div>
<h2 id="install">Installation</h2>
<pre>mylangc build --gui examples/help_viewer.myl -o help_viewer.exe</pre>
<p>See also <a href="topic:cli#options">CLI Options</a>.</p>
```

### Markdown (`.md`)

Markdown files are converted to HTML automatically on load by the viewer's built-in `markdown_to_html` converter:

- **Headings:** `#`, `##`, and `###` become `<h1>`, `<h2>`, and `<h3>` with auto-generated lowercase hyphenated `id` anchors (for example, `## Quick Start` becomes `id="quick-start"`, reachable via `#quick-start` or `--anchor quick-start`).
- **Code Blocks:** Fenced code blocks delimited by triple backticks (` ``` `) render as `<pre>` blocks with HTML escaping.
- **Inline Formatting:** Backtick spans render as `<code>` and `**bold**` renders as `<b>`.
- **Lists & Dividers:** Lines starting with `- ` or `* ` form `<ul>`/`<li>` lists, and `---` renders as `<hr>`.

### Plain Text (`.txt`)

Plain text files are HTML-escaped and displayed inside a `<pre>` block with the filename as the heading and title.

## Links and Cross-References

Clicking links (`<a href="...">`) inside any HTML topic supports three target forms:

- **In-Page Anchor (`#section-id`):** Scrolls immediately to the element with `id="section-id"` in the current document.
- **Relative File Link (`guide.html`, `guide.md`, `guide.html#section-id`):** Resolves the path relative to the active document's directory (or `--dir` folder), loads the file, pushes the previous location onto the history stack, and scrolls to `#section-id` if present.
- **Topic Link (`topic:<id>`, `topic:<id>#<anchor>`):** Navigates directly to a topic in the sidebar by its topic ID and optionally jumps to an anchor inside it.

## Multi-Topic Folder Structure & `help.index`

Pass a directory as the positional `[path]` or via `--dir <folder>` (or open any file inside a folder containing `help.index`) to populate the sidebar topic tree:

```text
docs/help/
  help.index
  index.html
  cli.html
  syntax.html
  ...
```

- **Structured Book Manifest (`help.index`):** If a folder contains a `help.index` file, the viewer loads topics in exact order with custom categories and titles (`#` comments and blank lines are ignored):
  ```text
  # Category | topic_id | Title | filename
  Getting Started | index | Overview & Topic Index | index.html
  Getting Started | cli | Compiler CLI & Toolchain | cli.html
  ```
- **Automatic Folder Scan:** Without `help.index`, all `.html`, `.htm`, `.md`, and `.txt` files at the top level of the folder are loaded (`index.*` first), using `<title>` as the sidebar label and the lowercase filename stem as the topic ID.
- **Automatic Section Index:** Any `<h2 id="...">` (or `<h3 id="...">`) heading inside an HTML or Markdown document is automatically added as a clickable child node under its topic in the sidebar, jumping straight to `#anchor`.
- Pass `--css theme.css` to apply a shared stylesheet across every topic in the folder (overriding the built-in light/dark CSS).

## Command-Line Parameters

- `[path]` — Optional `.html`, `.htm`, `.md`, or `.txt` file, or help folder to open on startup.
- `-d`, `--dir <path>` — Help folder to scan and populate sidebar topics.
- `-t`, `--topic <name>` — Initial topic ID or filename to display on startup.
- `-a`, `--anchor <id>` — Scroll directly to an `#anchor` ID on startup.
- `-s`, `--search <query>` — Run in-page search and highlight matches on startup.
- `--css <file>` — Apply an external CSS stylesheet file.
- `-z`, `--zoom <pct>` — Initial zoom percentage from `50` to `300` (default `100`).
- `--title <text>` — Custom window title (default `mylang Help Viewer`).
- `--width <px>` — Initial window width in pixels (default `1020`, minimum `640`).
- `--height <px>` — Initial window height in pixels (default `680`, minimum `420`).
- `--dark` — Start in dark mode with dark theme CSS.
- `--headless` — Load topics, apply all CLI options, print a one-line diagnostic summary, and exit without opening a window.
- `-h`, `--help` — Print CLI usage and options.
- `-V`, `--version` — Print compiler/viewer version.

## Navigation, Search, and Shortcuts

- **History:** Every topic or file visit pushes onto the Back/Forward history stack.
- **Sidebar Filter:** Type in the sidebar filter box to narrow the topic tree live.
- **In-Page Find:** Type in the toolbar Find box and press Enter to highlight all matches and step with **Prev** / **Next** (`F3`).
- **Cross-Topic Search:** Click **All Topics** (`Ctrl+Shift+F`) to search every loaded topic and generate a ranked HTML results page with clickable topic links.
- **Drag and Drop:** Drop any `.html`, `.htm`, `.md`, or `.txt` file onto the window to open it immediately.

### Keyboard Shortcuts

- `Ctrl+O` — Open help file
- `Ctrl+Shift+O` — Open help folder
- `Alt+Left` / `Alt+Right` — Navigate Back / Forward
- `Alt+Home` — Go to Home topic
- `Ctrl+F` — Focus in-page Find bar
- `F3` — Jump to next search match
- `Ctrl+Shift+F` — Search across all loaded topics
- `Ctrl++` / `Ctrl+-` / `Ctrl+0` — Zoom In / Zoom Out / Reset to 100%
- `Ctrl+D` — Toggle Dark Mode
