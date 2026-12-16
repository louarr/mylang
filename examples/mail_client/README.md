# mail_client

A native Win32 desktop mail client starter written in **mylang**, demonstrating `lib/imap`, `lib/smtp`, `lib/mime`, `lib/sqlite`, `lib/webview`, `lib/thread`, `lib/json`, `lib/fs`, and `lib/args`.

Includes a built-in local dev IMAP4rev1 + ESMTP loopback server (`src/mock_server.myl`) so you can run and test sync, search, reading, flagging, archiving, and compose/send locally without credentials.

## Project Layout

- `mylang.toml` — Project manifest
- `src/main.myl` — Entrypoint, WebView2 RPC bridge, and `--headless-check` mode
- `src/store.myl` — Local-first SQLite cache (WAL) and MIME-to-JSON renderer (`cid:` → `data:` URI)
- `src/mock_server.myl` — Built-in local dev IMAP4rev1 + ESMTP loopback server
- `assets/ui.html` — 3-pane desktop mail UI with sandboxed HTML reader

## Commands

From `examples/mail_client/`:

```powershell
..\..\build-cpp\mylangc.exe check
..\..\build-cpp\mylangc.exe run
..\..\build-cpp\mylangc.exe build
```

Or from the repository root:

```powershell
build-cpp\mylangc.exe check examples\mail_client
build-cpp\mylangc.exe run examples\mail_client
build-cpp\mylangc.exe build examples\mail_client
```

Run automated end-to-end verification (no GUI window):

```powershell
build-cpp\mylangc.exe run examples\mail_client -- --headless-check
```
