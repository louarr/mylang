# mail_client

A real multi-account Win32 desktop mail client written in **mylang**, built on `lib/imap`, `lib/smtp`, `lib/mime`, `lib/sqlite`, `lib/webview`, `lib/gui`, `lib/thread`, `lib/json`, `lib/fs`, `lib/os`, `lib/path`, and `lib/args`.

## Features

- **Real IMAP & SMTP Accounts**: TLS (993/465), STARTTLS (143/587), Plain, Password/App Password, and OAuth2 (`XOAUTH2`), with one-click presets for **Gmail**, **Outlook / 365**, **Fastmail**, **iCloud**, and **Custom IMAP**, plus a built-in **Test Connection** check.
- **Zero-Setup Local Dev Mode**: Starts with a built-in loopback IMAP4rev1 + ESMTP server (`src/mock_server.myl`) so you can test the full workflow immediately.
- **Local-First SQLite Cache**: Stored in `%APPDATA%\mylang_mail\mail_cache.db` (WAL mode) with incremental `UID <next>:*` sync, `UIDVALIDITY` reset handling, automatic special-use folder detection (`\Sent`, `\Archive`, `\Trash`, `\Drafts`), offline retryable **Outbox**, and **Local Drafts**.
- **Native Attachments & Sandboxed HTML Reader**: Click attachment chips to save via Win32 Save File dialog, attach files via Win32 Open Files dialog, inline `cid:` → `data:` URI rendering inside `<iframe sandbox="" srcdoc="...">`, plus **Reply**, **Reply All**, **Forward**, **Archive**, **Trash**, and permanent **Expunge**.
- **Keyboard Shortcuts**: `c` compose, `r` reply, `e` archive, `#` delete, `/` search, `Esc` close modal.

## Project Layout

- `mylang.toml` — Project manifest (`gui = true`, `dynamic_crt = true`, `optimize_size = true`)
- `src/main.myl` — Entrypoint, WebView2 RPC bridge, native file pickers, and `--headless-check`
- `src/accounts.myl` — Multi-account model, IMAP/SMTP TLS/STARTTLS/XOAUTH2 connection factory, and connection tester
- `src/sync.myl` — Incremental IMAP sync engine, SMTP outbox delivery, flag/move/delete/expunge operations
- `src/store.myl` — Multi-account SQLite schema (`accounts`, `mailboxes_v2`, `messages_v2`, `outbox`, `drafts`), attachment extraction, and MIME-to-JSON renderer
- `src/mock_server.myl` — Built-in local dev IMAP4rev1 + ESMTP server
- `assets/ui.html` — 3-pane desktop mail UI + Account Settings & Compose modals

## Commands

```powershell
build-cpp\mylangc.exe check examples\mail_client
build-cpp\mylangc.exe run examples\mail_client
build-cpp\mylangc.exe build examples\mail_client
```

Run automated end-to-end verification (no GUI window):

```powershell
build-cpp\mylangc.exe run examples\mail_client -- --headless-check
```
