# mail_client

A real multi-account Win32 desktop mail client written in **mylang**, built on `lib/imap`, `lib/smtp`, `lib/mime`, `lib/sqlite`, `lib/webview`, `lib/gui`, `lib/crypto`, `lib/thread`, `lib/process`, `lib/json`, `lib/fs`, `lib/os`, `lib/path`, and `lib/args`.

## Features

- **Real IMAP & SMTP Accounts**: TLS (993/465), STARTTLS (143/587), Plain, Password/App Password, separate SMTP credentials, OAuth2 (`XOAUTH2`), and per-account **Email Signatures**, with one-click presets for **Gmail**, **Outlook / 365**, **Fastmail**, **iCloud**, and **Custom IMAP**, plus dedicated **Test IMAP**, **Test SMTP**, and **Test Both** diagnostics.
- **DPAPI Credential Protection**: Account IMAP and SMTP secrets are encrypted at rest with Windows DPAPI (`crypto.dpapi_protect` / `crypto.dpapi_unprotect`) before being stored in SQLite.
- **Zero-Setup Local Dev Mode**: Starts with a built-in loopback IMAP4rev1 + ESMTP server (`src/mock_server.myl`) so you can test the full workflow immediately.
- **Non-Blocking Async Sync & Local-First SQLite Cache**: Network RPCs run on background `lib/thread` workers so WebView2 stays responsive. Cache and WebView2 profile live under `%APPDATA%\mylang_mail\` (`mail_cache.db` in WAL mode + `webview2/`). Supports incremental `UID <next>:*` sync, two-way flag and delete reconciliation, **Load Older Messages** pagination, multi-account periodic background sync with unread counts in the account switcher, automatic special-use folder detection (`\Sent`, `\Archive`, `\Trash`, `\Drafts`), an inspectable **Outbox** virtual folder (status, attempts, error details, per-item Retry/Edit/Delete), and auto-saved **Local Drafts**.
- **Conversation Threading, Bulk Actions & Body Search**: Groups replies via `Message-ID` / `In-Reply-To` / `References`, supports **Mark All Read** and multi-select bulk actions (Read, Unread, Archive, Delete with safety confirmations), local search across subject/sender/recipient/cached body text, and on-demand IMAP **Server** (`UID SEARCH TEXT`) search for uncached messages.
- **Native Attachments, Inline Translation & Sandboxed HTML Reader**: Click attachment chips to save via Win32 Save File dialog, attach files via Win32 Open Files dialog, inline `cid:` → `data:` URI rendering inside `<iframe sandbox="allow-same-origin">` with strict CSP, per-message **Show remote images** toggle, one-click **🌐 Translate** (subject + body, with target language selector and **Show Original** toggle), safe external link opening in the system browser (`http:`/`https:`), `mailto:` compose links, and **Reply**, deduplicated **Reply All**, **Forward**, **Archive**, **Trash**, and permanent **Expunge**.
- **Address Book & Recipient Autocomplete**: Local SQLite `contacts` store accessible from the sidebar (**👥**), with Add/Edit/Delete, search, one-click **Import from Mail** from cached messages, **+ Contact** next to email senders, automatic recipient capture on send, and comma-aware autocomplete in Compose `To` / `Cc` / `Bcc` fields.
- **Keyboard Shortcuts**: `j`/`k` (or `↑`/`↓`) navigate list, `c` compose (`Ctrl+Enter` send), `r` reply, `a` reply all, `s` star, `u` toggle read/unread, `e` archive, `#` delete, `/` search, `Esc` close modal.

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
