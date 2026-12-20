# Mylang Standard Library Reference (`lib/`)

All 49 standard library modules live in `lib/` and are resolved globally from any directory using bare imports:

```mylang
import str
import path
import json
import gui
```

Any module can also be aliased with `as` (for example, `import mylang_syntax as syn` or `import webview as wv`).

## Module Index

| Category | Modules |
| :--- | :--- |
| **Core, Collections & Text** | [`str`](#str), [`regex`](#regex), [`iter`](#iter), [`result`](#result), [`math`](#math) |
| **Filesystem, OS & CLI** | [`fs`](#fs), [`path`](#path), [`os`](#os), [`sys`](#sys), [`process`](#process), [`args`](#args), [`time`](#time), [`datetime`](#datetime), [`log`](#log) |
| **Data Formats & Documents** | [`json`](#json), [`toml`](#toml), [`yaml`](#yaml), [`xml`](#xml), [`mime`](#mime), [`csv`](#csv), [`xlsx`](#xlsx), [`md`](#md), [`soup`](#soup), [`zip`](#zip), [`tar`](#tar), [`sqlite`](#sqlite), [`crypto`](#crypto) |
| **Networking & Web** | [`net`](#net), [`smtp`](#smtp), [`imap`](#imap), [`mail`](#mail), [`http`](#http), [`http_server`](#http_server), [`ws`](#ws) |
| **GUI, Graphics & Terminal** | [`gui`](#gui), [`webview`](#webview), [`plot`](#plot), [`term`](#term), [`mylang_syntax`](#mylang_syntax) |
| **Concurrency & Testing** | [`thread`](#thread), [`test`](#test) |
| **Memory & Low-Level FFI** | [`alloc`](#alloc), [`bin`](#bin), [`bits`](#bits), [`mmap`](#mmap), [`ringbuf`](#ringbuf), [`mem`](#mem), [`ffi`](#ffi), [`c_rt`](#c_rt), [`user32`](#user32) |

## Core, Collections & Text

### `str`
Portable string utilities, UTF-8 helpers, numeric parsing, and `StringBuilder` (`lib/str.myl`).

- **Types:** `StringBuilder`, `I64Result`, `IntResult`, `FloatResult`
- **API:** `trim`, `trim_left`, `trim_right`, `trim_chars`, `to_upper`, `to_lower`, `starts_with`, `ends_with`, `contains`, `find`, `find_from`, `rfind`, `count`, `eq_ignore_case`, `replace`, `replace_n`, `split`, `lines`, `join`, `repeat`, `reverse`, `char_len`, `is_valid_utf8`, `char_slice`, `levenshtein`, `parse_i64`, `parse_int`, `parse_int_or`, `parse_float`, `builder()`

```mylang
import str

let parts = str.split(str.trim("  alpha,beta,gamma  "), ",")
let joined = str.join(parts, " | ")
let count = str.parse_int_or("42", 0)
print(f"{joined} ({count})")
```

### `regex`
Linear-time PikeVM regular expression engine (`lib/regex.myl`).

- **Types:** `Regex`, `Match`, `CompileResult`, `MatchResult`
- **API:** `compile`, `Regex.is_match`, `full_match`, `find`, `find_from`, `find_all`, `replace`, `replace_all`, `split`, `free`; `Match.start`, `end_pos`, `text`, `group_count`, `group`, `free`; one-shot `is_match`, `full_match`, `find_str`, `find_all`, `replace`, `replace_all`, `split`

```mylang
import regex

if regex.is_match("^[0-9]{4}-[0-9]{2}-[0-9]{2}$", "2026-12-16")
  let clean = regex.replace_all("[0-9]", "Order #42", "X")
  print(clean)
end
```

### `iter`
Generic higher-order collection helpers (`lib/iter.myl`).

- **API:** `map[A, B](xs, f)`, `filter[T](xs, pred)`, `reduce[A, B](xs, init, f)`, `any[T](xs, pred)`, `all[T](xs, pred)`

```mylang
import iter

let nums = [1, 2, 3, 4, 5]
let evens = iter.filter(nums, fn(x: int) -> bool return x % 2 == 0 end)
let total = iter.reduce(evens, 0, fn(acc: int, x: int) -> int return acc + x end)
print(total)
```

### `result`
Generic `Option[T]` and `Result[T, E]` sum types (`lib/result.myl`).

- **Types:** `Option[T]` (`Some(T)`, `None`), `Result[T, E]` (`Ok(T)`, `Err(E)`)
- **Methods:** `Option.is_some`, `Option.unwrap_or`, `Result.is_ok`, `Result.unwrap_or`

```mylang
import result

let maybe = result.Option[int].Some(42)
print(maybe.unwrap_or(0))

let ok = result.Result[int, str].Ok(100)
print(ok.is_ok())
```

### `math`
Numeric constants and small integer helpers (`lib/math.myl`).

- **Constants & API:** `PI`, `FLAG_MASK`, `square(n)`, `cube(n)`

```mylang
import math

print(math.PI)
print(math.square(6))
print(math.cube(3))
```

## Filesystem, OS & CLI

### `fs`
Portable text, binary, atomic, and streaming file I/O (`lib/fs.myl`).

- **Types:** `File`, `IoResult`, `TextResult`, `BytesResult`, `FileResult`, `LinesResult`, `LineResult`, `OpenResult`
- **API:** `read_text`, `read_text_or`, `try_read_text`, `write_text`, `append_text`, `read_bytes`, `try_read_u8`, `write_bytes`, `exists`, `remove`, `copy`, `rename`, `touch`, `truncate`, `same_content`, `file_size`, `open`/`File` (`read_line`, `read_bytes`, `read_all`, `write_str`, `write_line`, `seek`, `tell`, `flush`, `close`)

```mylang
import fs

fs.write_text("hello.txt", "line 1\nline 2\n")
let body = fs.read_text_or("hello.txt", "")
let sz = fs.file_size("hello.txt")
print(f"size={sz}, len={body.len()}")
fs.remove("hello.txt")
```

### `path`
Lexical path manipulation, tilde/environment-variable expansion, globbing, and directory walking (`lib/path.myl`).

- **Types:** `Path` (fluent wrapper via `path.of(p)` and `path.home()`)
- **API:**
  - Lexical: `sep`, `to_posix`, `to_native`, `is_abs`, `clean`, `join`, `join_all`, `dirname`, `basename`, `ext`, `stem`, `has_ext`, `with_ext`, `with_name`, `with_stem`, `split`, `relative`, `is_subpath`, `common_prefix`, `matches`
  - Tilde & env vars: `home_dir`, `is_tilde`, `expand_tilde`, `expand_tilde_with`, `expand_user`, `contract_tilde`, `contract_tilde_with`, `contract_user`, `expand_vars`, `expand_vars_with`, `expand`, `expand_with`
  - Filesystem: `abs`, `resolve`, `exists`, `is_file`, `is_dir`, `is_symlink`, `size`, `mtime_ms`, `mkdir`, `mkdir_all`, `rmdir`, `rm_all`, `is_empty_dir`, `list_dir`, `list_dir_full`, `list_files`, `list_dirs`, `walk`, `walk_filter`, `glob`, `make_temp_dir`

```mylang
import path

let cfg = path.expand("~/$APP_NAME/settings.toml")
let disp = path.contract_tilde(cfg)
let files = path.glob("examples", "*.myl")
print(f"{disp} ({files.len()} examples)")
```

### `os`
OS environment, CLI arguments, host info, timing, and shell execution (`lib/os.myl`).

- **Types:** `ExecResult`, `EnvResult`, `LineResult`
- **API:** `argc`, `argv`, `args`, `has_env`, `env`, `env_or`, `set_env`, `unset_env`, `cwd`, `chdir`, `temp_dir`, `home_dir`, `config_dir`, `cache_dir`, `platform`, `hostname`, `username`, `cpu_count`, `total_memory_mb`, `avail_memory_mb`, `pid`, `is_tty`, `sleep_ms`, `clock_ms`, `clock_us`, `clock_ns`, `time_ms`, `exec`, `exec_capture`, `exit`

```mylang
import os

let user = os.env_or("USERNAME", os.username())
print(f"host={os.hostname()} user={user} cpus={os.cpu_count()}")
print(f"cwd={os.cwd()}")
```

### `sys`
Runtime introspection, standard streams, terminal size, and memory counters (`lib/sys.myl`).

- **Types:** `VersionInfo`, `TermSize`, `MemStats`, `ExitBox`
- **API:** `os`, `arch`, `pointer_size`, `endian`, `executable`, `version`, `uptime_ms`, `write`, `writeln`, `ewrite`, `eprint`, `flush`, `read_line`, `read_all_stdin`, `is_tty_stdout`, `is_tty_stdin`, `is_tty_stderr`, `term_cols`, `term_rows`, `enable_ansi`, `live_allocs`, `live_bytes`, `total_allocs`, `exit`, `panic`, `abort`

```mylang
import sys

sys.writeln(f"{sys.os()}/{sys.arch()} ({sys.pointer_size() * 8}-bit)")
sys.eprint(f"live_bytes={sys.live_bytes()}")
```

### `process`
Argv-safe child process spawning with piped stdin/stdout/stderr and timeouts (`lib/process.myl`).

- **Types:** `Command`, `Child`, `Output`, `OutputResult`, `SpawnResult`
- **API:** `which`, `cmd` → `Command` (`arg`, `args`, `cwd`, `env`, `env_remove`, `env_clear`, `stdin_str`, `inherit_stdio`, `no_window`, `timeout`, `run`, `spawn`), `Child` (`pid`, `write_stdin`, `close_stdin`, `read_stdout`, `read_stderr`, `read_stdout_line`, `poll`, `wait`, `wait_timeout`, `is_running`, `kill`, `free`)

```mylang
import process

match process.cmd("git").args(["rev-parse", "--short", "HEAD"]).run()
  case process.OutputResult.Ok(out):
    print(f"exit={out.exit_code} commit={out.stdout}")
  case process.OutputResult.Err(err):
    print("failed: " + err)
end
```

### `args`
Declarative CLI argument parser with flags, typed options, subcommands, and aligned help text (`lib/args.myl`).

- **Types:** `Parser`, `Parsed`, `FlagSpec`, `PosSpec`, `SubcmdSpec`
- **API:** `new_parser` → `Parser` (`version`, `flag`, `option`, `required_option`, `multi_option`, `env_option`, `option_choices`, `positional`, `subcommand`, `usage`, `parse`, `parse_os`, `parse_or_exit`, `parse_os_or_exit`, `free`), `Parsed` (`flag`, `is_set`, `count`, `get`, `get_or`, `get_all`, `get_bool`, `get_int`, `get_i64`, `get_float`)

```mylang
import args

let p = args.new_parser("myapp", "Demo CLI")
  .flag("verbose", "v", "Enable verbose output")
  .option("port", "p", "8080", "Listen port")
defer p.free()

let parsed = p.parse_os_or_exit()
let port = parsed.get_int("port", 8080)
let verb = parsed.flag("verbose")
print(f"port={port} verbose={verb}")
```

### `time`
Clocks, monotonic `Instant`, `Duration`, and calendar `DateTime` (`lib/time.myl`).

- **Types:** `Duration`, `Instant`, `DateTime`, `TimeResult`
- **API:** `now_ms`, `now_ns`, `monotonic_ms`, `monotonic_ns`, `sleep_ms`, `instant()` (`elapsed_ms`, `elapsed_ns`, `elapsed`), `from_ms`, `from_secs`, `from_mins`, `from_hours`, `utc_now`, `local_now`, `make`, `make_tz`, `from_unix_ms`, `local_from_unix_ms`, `parse_iso`, `is_leap_year`, `days_in_month`, `DateTime.to_unix_ms`, `to_utc`, `to_offset`, `add_ms`, `format_date`, `format_time`

```mylang
import time

let t0 = time.instant()
let now = time.local_now()
print(f"{now.format_date()} {now.format_time()} (elapsed {t0.elapsed_ms()} ms)")
```

### `datetime`
`strftime`/`strptime`-style formatting and custom parsing, standard presets (ISO-8601, RFC 2822, HTTP date), human durations, and relative time built on top of `lib/time` (`lib/datetime.myl`).

- **API:**
  - Formatting & parsing: `format(dt, fmt)` (`%Y`/`%y`, `%m`/`%-m`, `%B`/`%b`, `%d`/`%-d`/`%e`, `%j`, `%A`/`%a`, `%w`/`%u`, `%V`, `%H`/`%-H`, `%I`/`%-I`, `%M`/`%-M`, `%S`/`%-S`, `%f`/`%L`, `%p`/`%P`, `%z`/`%:z`/`%Z`, `%s`, `%F`, `%T`, `%R`, `%r`, `%D`, `%%`), `parse(s, fmt)`
  - Presets: `iso`, `rfc3339`, `iso_date`, `iso_time`, `rfc2822`, `http_date`, `us_date`, `eu_date`, `long_date`, `short_date`, `time_12h`, `time_12h_secs`, `time_24h`, `human`, `filename_stamp`
  - Human durations & relative time: `format_duration`, `format_duration_ms`, `relative`, `relative_now`
  - Helpers & constructors: `now`, `local_now`, `utc_now`, `make`, `make_tz`, `from_unix_ms`, `from_unix_ms_tz`, `local_from_unix_ms`, `parse_iso`, `weekday_short`, `month_short`, `ordinal`, `iso_weekday`, `iso_week`, `start_of_day`, `end_of_day`, `is_same_day`, `format_tz_offset`

```mylang
import datetime

let dt = datetime.make_tz(2026, 7, 4, 9, 5, 8, 42, 540)
print(datetime.format(dt, "%A, %B %-d, %Y %-I:%M %p (%:z)"))
print(datetime.rfc2822(dt))
print(datetime.format_duration_ms(i64(3665000)))
```

### `log`
Structured leveled logger with Text and JSON output, timestamps, and file sinks (`lib/log.myl`).

- **Types:** `Logger`, `Level` (`Debug`, `Info`, `Warn`, `Error`), `Format` (`Text`, `Json`)
- **API:** top-level `debug`, `info`, `warn`, `error`, `*_kv`; `new_logger()`, `named(name)` → `Logger` (`level`, `format`, `with_timestamp`, `to_stdout`, `to_stderr`, `to_file`, `debug`/`info`/`warn`/`error`, `*_kv`)

```mylang
import log

let lg = log.named("server").level(log.Level.Info).format(log.Format.Json)
lg.info_kv("started", {"port": "8080", "env": "prod"})
```

## Data Formats & Documents

### `json`
RFC 8259 JSON parser, mutable DOM, and serializer (`lib/json.myl`).

- **Types:** `Json`, `JsonKind`, `JsonResult`, `DocResult`
- **API:** `parse`, `parse_file`, `stringify`, `stringify_pretty`, `save_file`, `kind`, `as_bool`, `as_int`, `as_float`, `as_str`, `len`, `at`, `get`, `has`, `key_at`, `null_val`, `bool_val`, `int_val`, `float_val`, `str_val`, `array`, `object`, `push`, `set`, `remove`, `merge`, `clone`, `equals`, `free`

```mylang
import json

match json.parse("{\"name\": \"mylang\", \"stars\": 42}")
  case json.JsonResult.Ok(doc):
    let name = doc.get("name").as_str()
    let stars = doc.get("stars").as_int()
    print(f"{name} ({stars})")
    doc.free()
  case json.JsonResult.Err(err):
    print(err)
end
```

### `toml`
TOML v1.0 parser, DOM, dotted-path lookup, and serializer (`lib/toml.myl`).

- **Types:** `Toml`, `TomlKind`, `TomlResult`, `DocResult`
- **API:** `parse`, `parse_file`, `save_file`, `stringify`, `kind`, `get`, `get_path`, `has`, `len`, `at`, `key_at`, `as_bool`, `as_int`, `as_i64`, `as_float`, `as_str`, `table`, `array`, `set`, `push`, `remove`, `merge`, `clone`, `equals`, `free`

```mylang
import toml

match toml.parse_file("ide/mylang.toml")
  case toml.DocResult.Ok(doc):
    print(doc.get_path("project.name").as_str())
    doc.free()
  case toml.DocResult.Err(err):
    print(err)
end
```

### `yaml`
YAML 1.2 Core Schema parser, multi-document stream support (`---`/`...`), anchors/aliases (`&`/`*`/`<<`), block scalars (`|`/`>`), dotted-path lookup, JSON interop, and serializer (`lib/yaml.myl`).

- **Types:** `Yaml`, `YamlKind`, `YamlResult`, `DocResult`
- **API:** `parse`, `parse_all`, `parse_file`, `parse_all_file`, `parse_doc`, `parse_all_doc`, `parse_doc_file`, `save_file`, `stringify`, `kind`, `get`, `get_path`, `get_str`, `get_int`, `get_i64`, `get_float`, `get_bool`, `has`, `has_path`, `len`, `at`, `key_at`, `as_bool`, `as_int`, `as_i64`, `as_float`, `as_str`, `new_map`, `new_array`, `set`, `push`, `remove`, `merge`, `clone`, `equals`, `to_json`, `from_json`, `free`

```mylang
import yaml

match yaml.parse_doc("server:\n  host: localhost\n  port: 8080\n")
  case yaml.DocResult.Ok(doc):
    defer doc.free()
    print(f"{doc.get_str("server.host")}:{doc.get_int("server.port")}")
  case yaml.DocResult.Err(err):
    print(err)
end
```

### `xml`
Strict XML 1.0 parser, mutable DOM, namespace-aware tag/path queries, entity escaping, and compact/pretty serializer (`lib/xml.myl`).

- **Types:** `XmlNode`, `XmlKind`, `XmlResult`, `DocResult`
- **API:** `parse`, `parse_file`, `parse_doc`, `parse_doc_file`, `save_file`, `stringify`, `stringify_pretty`, `escape`, `unescape`, `element`, `text_node`, `cdata_node`, `comment_node`, `pi_node`; `XmlNode.tag`, `local_name`, `prefix`, `text`, `own_text`, `attr`, `has_attr`, `attr_count`, `attr_name_at`, `attr_val_at`, `child_count`, `child_at`, `elem_count`, `elem_at`, `find`, `find_all`, `find_descendant`, `find_path`, `text_at`, `set_attr`, `remove_attr`, `add_child`, `add_text`, `add_cdata`, `add_comment`, `set_text`, `remove_child`, `clear_children`, `clone`, `equals`, `to_str`, `to_pretty`, `free`

```mylang
import xml

match xml.parse_doc("<feed><title>Mylang &amp; Friends</title></feed>")
  case xml.DocResult.Ok(doc):
    defer doc.free()
    print(doc.text_at("title"))
  case xml.DocResult.Err(err):
    print(err)
end
```

### `mime`
RFC 5322 / MIME email parser, RFC 2047/2231 header & filename codec, charset transcoding to UTF-8, Base64/Quoted-Printable codecs, multipart tree & attachment extractor, and outgoing `.eml` builder (`lib/mime.myl`).

- **Types:** `MimeMessage`, `MimePart`, `MailAddress`, `MimeResult`
- **API:** `parse`, `parse_bytes`, `parse_file`, `new_message`, `decode_header`, `encode_header`, `qp_decode`, `qp_encode`, `b64_decode_bytes`, `b64_encode_bytes`, `extract_email`, `extract_name`, `parse_addresses`, `guess_mime_type`, `generate_message_id`, `last_error`; `MimeMessage.from`, `to`, `cc`, `bcc`, `reply_to`, `subject`, `date`, `message_id`, `in_reply_to`, `references`, `header`, `header_decoded`, `headers_all`, `has_header`, `header_count`, `header_name_at`, `header_val_at`, `content_type`, `charset`, `part_count`, `part_at`, `parts`, `body_text`, `body_bytes`, `text_body`, `html_body`, `attachment_count`, `attachment_at`, `attachments`, `set_from`, `set_to`, `set_cc`, `set_bcc`, `set_reply_to`, `set_subject`, `set_date`, `set_message_id`, `set_in_reply_to`, `set_references`, `set_header`, `add_header`, `set_text`, `set_html`, `add_attachment`, `add_inline`, `add_attachment_file`, `add_inline_file`, `build`, `free`; `MimePart.content_type`, `charset`, `disposition`, `filename`, `content_id`, `is_attachment`, `header`, `header_decoded`, `part_count`, `part_at`, `body_text`, `body_bytes`

```mylang
import mime

let out = mime.new_message()
defer out.free()
out.set_from("Alice <alice@example.com>")
out.set_to("Bob <bob@example.com>")
out.set_subject("Café Report")
out.set_text("Plain body")
out.set_html("<p>HTML body</p>")
let eml = out.build()
```

### `csv`
RFC 4180 CSV/TSV parser with delimiter sniffing, header-mapped queries, and serializer (`lib/csv.myl`).

- **Types:** `CsvDoc`, `CsvResult`
- **API:** `parse`, `parse_tsv`, `parse_auto`, `parse_with`, `parse_file`, `parse_tsv_file`, `parse_file_auto`, `new_doc`, `sniff_delimiter`; `CsvDoc.rows`, `data_rows`, `cols`, `col_index`, `has_column`, `get`, `get_by`, `get_int`, `get_i64`, `get_float`, `get_bool`, `row_map`, `add_row`, `stringify`, `save_file`, `free`

```mylang
import csv

match csv.parse("item,qty\napple,4\npear,7\n")
  case csv.CsvResult.Ok(doc):
    let qty = doc.get_by(1, "qty")
    print(f"rows={doc.data_rows()} apples={qty}")
    doc.free()
  case csv.CsvResult.Err(err):
    print(err)
end
```

### `xlsx`
Pure-Mylang OOXML (`.xlsx`) workbook reader & writer built on `zip` + `str` (`lib/xlsx.myl`).

- **Types:** `Workbook`, `XlsxSheet`, `CellStyle`, `CellPos`, `XlsxResult`, `SaveResult`
- **API:** `open`, `new_workbook`, `default_style`, `Workbook.add_sheet`, `sheet_count`, `sheet`, `sheet_by_name`, `save`; `XlsxSheet.name`, `set_name`, `set_str`, `set_num`, `set_bool`, `set_formula`, `set_err`, `set_raw`, `get`, `get_cached`, `kind`, `has`, `set_col_width`, `col_width`, `set_style`, `get_style`, `has_style`, `max_row`, `max_col`, `populated_count` (persists OOXML `xl/styles.xml`: number formats, bold/italic/underline, alignment, text/fill colors)

```mylang
import xlsx

let wb = xlsx.new_workbook()
let sh = wb.add_sheet("Sales")
sh.set_str(0, 0, "Item")
sh.set_num(1, 0, 120.5)
sh.set_formula(2, 0, "=SUM(A2:A2)", "120.5")
let _saved = wb.save("report.xlsx")
```

### `md`
Pure-Mylang GitHub-Flavored Markdown renderer, YAML frontmatter parser, TOC builder, and plain-text converter (`lib/md.myl`).

- **Types:** `Heading`, `Frontmatter`
- **API:** `to_html`, `to_document(src, title, dark, toc, extra_css)`, `render_file`, `render_file_document`, `render_inline`, `parse_frontmatter`, `extract_headings`, `toc_html`, `to_plain_text`, `slugify`, `escape_html`

```mylang
import md

let html = md.to_document("# Guide\n\nBuilt with **Mylang**.", title: "Guide", dark: true, toc: true)
print(html.len())
```

### `soup`
BeautifulSoup-inspired HTML/XML DOM parser, CSS selector engine, mutator, and serializer (`lib/soup.myl`).

- **Types:** `Soup`, `Tag`, `SoupResult`
- **API:** `parse`, `parse_xml`, `parse_file`, `parse_xml_file`, `select`, `select_one`, `find`, `find_all`, `Tag.name`, `id`, `attr`, `has_attr`, `attrs`, `classes`, `has_class`, `text`, `text_clean`, `get_text`, `stripped_strings`, `set_name`, `set_attr`, `remove_attr`, `add_class`, `remove_class`, `toggle_class`

```mylang
import soup

match soup.parse("<html><body><a class=\"btn\" href=\"/docs\">Docs</a></body></html>")
  case soup.SoupResult.Ok(doc):
    let link = doc.select_one("a.btn")
    let href = link.attr("href")
    print(f"{link.text_clean()} -> {href}")
    doc.free()
  case soup.SoupResult.Err(err):
    print(err)
end
```

### `zip`
Zero-dependency ZIP reader/writer, DEFLATE/INFLATE, and GZIP (`lib/zip.myl`).

- **Types:** `ZipArchive`, `ZipWriter`, `ZipEntry`, `ZipResult`, `EntryResult`, `TextResult`, `BytesResult`, `LinesResult`, `NamesResult`, `IntResult`, `BoolResult`
- **API:** `open`, `from_bytes`, `is_zip`, `writer`, `pack_dir`, `ZipArchive.count`, `has`, `stat`, `names`, `files`, `entries`, `read_bytes`, `read_text`, `read_lines`, `extract_entry`, `extract_all`, `extract_matching`, `verify`, `free`; `deflate`, `inflate`, `gzip`, `gunzip`, `gzip_text`, `gunzip_text`, `crc32`

```mylang
import zip

let gz = zip.gzip_text("hello compressed world")
match zip.gunzip_text(gz)
  case zip.TextResult.Ok(s):
    print(s)
  case zip.TextResult.Err(err):
    print(err)
end
```

### `tar`
Pure-Mylang POSIX ustar & GNU LongName TAR / TAR.GZ archive reader and writer with automatic gzip detection (`lib/tar.myl`, `VERSION = "0.1.0"`).

- **Types:** `TarArchive`, `TarWriter`, `TarEntry`, `TarResult`, `EntryResult`, `BytesResult`, `TextResult`, `BoolResult`, `IntResult`
- **API:** `open`, `from_bytes`, `writer`, `is_tar_name`, `is_gz_only_name`, `is_gzip_bytes`, `is_safe_tar_path`; `TarArchive.count`, `entries`, `names`, `has`, `stat`, `read_bytes`, `read_text`, `verify`, `extract_entry`, `extract_all`; `TarWriter.add_bytes`, `add_text`, `add_dir_entry`, `add_file`, `add_dir`, `to_bytes`, `save`, `free`

```mylang
import tar

let w = tar.writer()
defer w.free()
w.add_text("hello.txt", "Hello TAR!")
w.save("bundle.tar.gz", 6)
```

### `sqlite`
SQLite 3 database wrapper (dynamically loads `winsqlite3.dll` on Windows or `libsqlite3` on POSIX) (`lib/sqlite.myl`).

- **Types:** `Db`, `Stmt`, `Row`, `Value`, `DbResult`, `StmtResult`, `StepStatus`, `QueryResult`, `RowResult`
- **API:** `open`, `open_memory`, `open_readonly`, `open_flags`, `Db.exec`, `exec_params`, `query_params`, `query_params_checked`, `query_scalar_i64`, `prepare`, `begin`, `commit`, `rollback`, `close`; values `null`, `i`, `i64v`, `f`, `s`, `blob`; `Row.get_str`, `get_int`, `get_i64`, `get_float`, `get_by`

```mylang
import sqlite

match sqlite.open_memory()
  case sqlite.DbResult.Ok(db):
    db.exec("CREATE TABLE items (name TEXT, qty INT)")
    db.exec_params("INSERT INTO items VALUES (?, ?)", [sqlite.s("widget"), sqlite.i(5)])
    print(db.query_scalar_i64("SELECT SUM(qty) FROM items", i64(0)))
    db.close()
  case sqlite.DbResult.Err(err):
    print(err)
end
```

### `crypto`
Cryptographic hashing, HMAC, checksums, Hex/Base64/Base64URL, CSPRNG, and UUID v4 (`lib/crypto.myl`).

- **Types:** `CryptoResult`
- **API:** `sha256`, `sha256_file`, `hmac_sha256`, `crc32`, `fnv1a64`, `constant_time_eq`, `hex_encode`, `hex_decode`, `base64_encode`, `base64_decode`, `base64url_encode`, `base64url_decode`, `random_hex`, `random_token`, `random_u64`, `uuid_v4`, `last_error`

```mylang
import crypto

print(crypto.sha256("hello"))
print(crypto.base64_encode("mylang"))
print(crypto.uuid_v4())
```

## Networking & Web

### `net`
Portable TCP client/server, DNS lookup, and Win32 SChannel TLS (`tls_connect` + in-place `STARTTLS` via `upgrade_tls`) (`lib/net.myl`).

- **Types:** `TcpStream`, `TcpListener`, `StreamResult`, `ListenerResult`, `ReadResult`
- **API:** `tcp_connect`, `tls_connect`, `tls_connect_insecure`, `tcp_listen`, `dns_lookup`, `last_error`; `TcpStream.is_tls`, `upgrade_tls`, `write`, `write_line`, `write_bytes`, `read`, `try_read`, `read_line`, `try_read_line`, `read_exact`, `read_bytes`, `read_exact_bytes`, `wait_readable`, `set_nodelay`, `shutdown_write`, `eof`, `timed_out`, `has_error`, `peer_addr`, `peer_port`, `set_timeout`, `close`, `free`; `TcpListener.local_port`, `accept`, `close`, `free`

```mylang
import net

match net.tls_connect("example.com", 443, 10000)
  case net.StreamResult.Ok(s):
    defer s.free()
    s.write("HEAD / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n")
    print(s.read_line())
  case net.StreamResult.Err(err):
    print(err)
end
```

### `smtp`
Pure-Mylang SMTP / ESMTP client supporting plain TCP, implicit TLS (SMTPS 465), RFC 3207 `STARTTLS` (587), `AUTH PLAIN`/`LOGIN`/`XOAUTH2`, RFC 5321 dot-stuffing, and `mime.MimeMessage` sending (`lib/smtp.myl`).

- **Types:** `SmtpClient`, `SmtpResponse`, `SmtpError`, `SmtpResult`, `SendResult`
- **API:** `connect`, `connect_tls`, `connect_starttls`, `send_mail`, `send_mail_xoauth2`, `dot_stuff`; `SmtpClient.is_tls`, `set_timeout`, `greeting`, `is_authenticated`, `capabilities`, `supports`, `supports_auth`, `max_message_size`, `ehlo`, `starttls`, `auth`, `auth_plain`, `auth_login`, `auth_xoauth2`, `send_raw`, `send_message`, `noop`, `rset`, `command`, `quit`, `close`, `free`; `SmtpResponse.lines`; `SmtpError.is_transient`, `is_permanent`, `is_network`, `to_str`

```mylang
import smtp
import mime

let msg = mime.new_message()
defer msg.free()
msg.set_from("Alice <alice@example.com>")
msg.set_to("Bob <bob@example.com>")
msg.set_subject("Hello from Mylang")
msg.set_text("Sent over STARTTLS.")

match smtp.send_mail("smtp.example.com", 587, "alice@example.com", "app-password", msg)
  case smtp.SendResult.Ok(r):
    print(f"sent ({r.code}): {r.text}")
  case smtp.SendResult.Err(e):
    print("error: " + e.to_str())
end
```

### `imap`
Pure-Mylang IMAP4rev1 client supporting IMAPS (993), `STARTTLS` (143), `LOGIN`/`XOAUTH2`, Modified UTF-7 folder names, `{N}` binary literal streaming, `STATUS`, UID-based search/fetch/flags/copy/move/expunge (`UIDPLUS`), `APPEND`, and RFC 2177 `IDLE` push (`lib/imap.myl`).

- **Types:** `ImapClient`, `ImapResponse`, `ImapMailbox`, `MailboxInfo`, `ImapHeader`, `ImapResult`, `CmdResult`, `SelectResult`, `FetchResult`, `IdleEvent`
- **API:** `connect`, `connect_tls`, `connect_starttls`, `encode_mutf7`, `decode_mutf7`; `ImapClient.is_tls`, `set_timeout`, `last_error`, `greeting`, `selected_mailbox`, `capabilities`, `supports`, `capability`, `starttls`, `login`, `auth_xoauth2`, `list`, `status`, `select`, `examine`, `create_mailbox`, `delete_mailbox`, `rename_mailbox`, `uid_search`, `uid_fetch_headers`, `uid_fetch_bytes`, `uid_fetch_raw`, `uid_fetch_section`, `uid_fetch_message`, `uid_add_flags`, `uid_remove_flags`, `mark_seen`, `mark_unseen`, `mark_flagged`, `mark_deleted`, `uid_copy`, `uid_move`, `uid_expunge`, `expunge`, `append`, `idle_wait`, `noop`, `command`, `logout`, `close`, `free`; `ImapHeader.is_seen`, `is_flagged`, `is_answered`, `is_deleted`, `is_draft`, `has_flag`; `ImapMailbox.has_flag`

```mylang
import imap
import mime

match imap.connect_tls("imap.example.com", 993)
  case imap.ImapResult.Ok(cli):
    defer cli.free()
    cli.login("alice@example.com", "app-password")
    cli.select("INBOX")
    let hdrs = cli.uid_fetch_headers("1:*")
    for h in hdrs
      print(f"[{h.uid}] {h.from} — {h.subject}")
    end
    cli.logout()
  case imap.ImapResult.Err(e):
    print("error: " + e)
end
```

### `mail`
High-level pure-Mylang email facade over `imap`, `smtp`, and `mime` (`lib/mail.myl`): unified `AccountConfig` & provider presets (`gmail`, `outlook`, `fastmail`, `icloud`, `local_dev`), TLS/STARTTLS/XOAUTH2 connection factories and diagnostics, RFC 6154 special-use mailbox role detection, `Bcc`-safe MIME building & sending with Sent-folder append, deduplicated reply/reply-all/forward builders, `cid:` → `data:` URI rewriting, and storage-agnostic incremental `sync_delta`.

- **Types:** `AccountConfig`, `MailError`, `Mailbox`, `Attachment`, `Message`, `OutgoingMessage`, `CachedUid`, `SyncDelta`, `TestReport`, `BuiltMessage`, `ImapConnResult`, `SmtpConnResult`, `BuildResult`, `SendResult`, `MessageResult`, `DeltaResult`, `OpResult`
- **API:** `config`, `gmail`, `outlook`, `fastmail`, `icloud`, `local_dev`, `connect_imap`, `connect_smtp`, `test_imap`, `test_smtp`, `list_mailboxes`, `detect_mailbox_role`, `mailbox_leaf`, `compose`, `build_reply`, `build_forward`, `build_message`, `send`, `fetch_message`, `fetch_headers_chunked`, `sync_delta`, `move_uids`, `delete_uids`, `collect_recipients`, `strip_bcc_header`, `thread_root`, `inline_cid_to_data_uri`, `is_automated_sender`, `guess_mime_type`

```mylang
import mail

let cfg = mail.gmail("alice@gmail.com", "app-password", "Alice")
let msg = mail.compose("", "bob@example.com", "Hello", "Sent from Mylang!")
match mail.send(cfg, msg, true)
  case mail.SendResult.Ok(mid):
    print("sent: " + mid)
  case mail.SendResult.Err(e):
    print("error: " + e.to_str())
end
```

### `http`
Portable HTTP/1.1 + HTTPS client, low-level server, URL parser, and query helpers (`lib/http.myl`).

- **Types:** `Url`, `Request`, `Response`, `PendingResponse`, `IncomingRequest`, `Server`, `UrlResult`, `HttpResult`, `DownloadResult`, `PendingResult`, `IncomingResult`, `ServerResult`
- **API:** `get`, `post`, `put`, `delete`, `head`, `download`, `new_request`, `parse_url`, `url_encode`, `url_decode`, `build_query`, `parse_query`, `listen`

```mylang
import http

match http.get("https://example.com")
  case http.HttpResult.Ok(resp):
    print(f"status={resp.status()} bytes={resp.body_len()}")
    resp.free()
  case http.HttpResult.Err(err):
    print(err)
end
```

### `http_server`
High-level HTTP/1.1 router, middleware, route groups, cookies, and static file server built on `http` (`lib/http_server.myl`).

- **Types:** `App`, `Context`, `Route`, `RouteGroup`, `StaticMount`, `RouteMatch`
- **API:** `new_app()`, `App.use`, `get`, `post`, `put`, `delete`, `route`, `group`, `static_dir`, `listen`, `listen_threaded`, `mime_type`; `Context.param`, `query_param`, `json_body`, `header`, `cookie`, `set_header`, `set_cookie`, `text`, `html`, `json`, `file`, `redirect`, `not_found`, `bad_request`, `error`

```mylang
import http_server

let app = http_server.new_app()
app.get("/hello/:name", fn(ctx: http_server.Context) -> void
  ctx.text("Hello, " + ctx.param("name") + "!")
end)
app.listen("127.0.0.1", 8080)
```

### `ws`
Pure-Mylang RFC 6455 WebSocket client (`ws://` & `wss://`) and server with split upgrade handshakes, subprotocol negotiation, fragmentation, UTF-8/control validation, and thread-safe writes (`lib/ws.myl`).

- **Types:** `Message`, `WsConn`, `WsServer`, `ConnectOptions`, `UpgradeRequest`, `ParsedUrl`, `ConnectResult`, `HandshakeResult`, `ListenResult`, `RecvResult`
- **Constants:** `OP_CONT`, `OP_TEXT`, `OP_BINARY`, `OP_CLOSE`, `OP_PING`, `OP_PONG`, `CLOSE_NORMAL`, `CLOSE_GOING_AWAY`, `CLOSE_PROTOCOL_ERROR`, `CLOSE_UNSUPPORTED_DATA`, `CLOSE_INVALID_PAYLOAD`, `CLOSE_POLICY_VIOLATION`, `CLOSE_MESSAGE_TOO_BIG`, `CLOSE_INTERNAL_ERROR`
- **API:** `connect`, `connect_with_headers`, `default_connect_options`, `connect_options`, `listen`, `read_handshake`, `accept_stream`, `parse_url`, `compute_accept_key`, `sha1_bytes`; `WsServer.local_port`, `accept`, `accept_handshake`, `close`, `free`; `UpgradeRequest.header`, `has_protocol`, `accept`, `reject`, `free`; `WsConn.send_text`, `send_binary`, `send_frame`, `send_ping`, `send_ping_bytes`, `send_pong`, `send_pong_bytes`, `recv`, `recv_timeout`, `close`, `set_timeout`, `set_auto_pong`, `set_max_frame_bytes`, `wait_readable`, `is_closed`, `peer_addr`, `peer_port`, `header`, `free`; `Message.is_text`, `is_binary`, `is_ping`, `is_pong`, `is_close`, `free`

```mylang
import ws

match ws.connect("ws://127.0.0.1:8080/chat")
  case ws.ConnectResult.Ok(conn):
    defer conn.free()
    conn.send_text("hello")
    match conn.recv_timeout(5000)
      case ws.RecvResult.Msg(msg):
        print(msg.text)
        msg.free()
      case _:
        pass
    end
    conn.close()
  case ws.ConnectResult.Err(err):
    print(err)
end
```

## GUI, Graphics & Terminal

### `gui`
Native Win32 GUI toolkit with Common Controls v6, PerMonitorV2 DPI scaling, dark mode, menus, dialogs, `Canvas`, `HtmlView`, and custom GDI controls (`lib/gui.myl`).

- **Types:** `Window`, `Widget`, `Canvas`, `TreeView`, `DataGrid`, `Tabs`, `ScrollPane`, `Splitter`, `HtmlView`, `WebViewPanel`, `CustomControl`, `PaintContext`, `FontChoice`
- **API:** `window`, `show`, `hide`, `x`, `y`, `set_pos`, `set_size`, `set_dark_mode`, `set_theme_colors`, `begin_row`/`end_row`, `begin_pane`/`end_pane`, `add_menu`, `add_submenu`, `clear_menu`, `add_menu_item`, `add_shortcut`, `set_status`, `label`, `button`, `input`, `textarea`, `checkbox`, `select`, `treeview`, `grid`, `splitter`, `canvas`, `html_view`, `add_webview`, `add_custom`, `register_class`, `alert`, `confirm`, `open_file`, `save_file`, `pick_font`, `clipboard_set`, `clipboard_get`, `clipboard_clear`, `on_drop_files`, `dropped_files`, `tray_create`, `tray_set_tooltip`, `tray_set_icon`, `tray_notify`, `tray_add_menu_item`, `tray_add_menu_separator`, `tray_clear_menu`, `tray_show_menu`, `tray_remove`, `on_tray_click`, `on_tray_dblclick`, `on_tray_right_click`

```mylang
import gui

let win = gui.window(title: "Counter", width: 320, height: 140)
let count = 0
let lbl = win.label("Count: 0", width: 200)
let btn = win.button("Increment", width: 120)
win.on_click(btn, fn() -> void
  count += 1
  lbl.set_text(f"Count: {count}")
end)
win.run()
win.free()
```

### `webview`
Dynamically loaded Microsoft Edge WebView2 panel (zero SDK / zero bundled DLL) (`lib/webview.myl`).

- **Types:** `WebView`
- **API:** `WebView.is_available`, `runtime_version`, `create`, `from_handle`, `attach`, `navigate`, `set_html`, `reload`, `go_back`, `go_forward`, `eval`, `eval_async`, `add_init_script`, `post_message`, `on_ready`, `on_message`, `on_title_changed`, `bind`, `set_bounds`, `set_window_bounds`, `window_x`, `window_y`, `window_w`, `window_h`, `is_maximized`, `set_zoom`, `set_devtools`, `destroy`

```mylang
import webview as wv

if wv.WebView.is_available()
  let view = wv.WebView.create("Mylang WebView", 900, 600)
  view.set_html("<h1>Hello from WebView2</h1>")
  view.run()
  view.destroy()
end
```

### `plot`
2D charting library (line, area, scatter, bar, histogram, reference lines) rendering to `gui.Canvas` or headless SVG (`lib/plot.myl`).

- **Types:** `Chart`, `PlotBounds`
- **API:** `chart(title)`, `Chart.add_line`, `add_line_y`, `add_area`, `add_scatter`, `add_bar`, `add_bar_named`, `add_histogram`, `add_hline`, `add_vline`, `set_x_lim`, `set_y_lim`, `set_dark`, `set_subtitle`, `show_values`, `set_x_labels`, `draw_canvas`, `to_svg`, `save_svg`, `free`

```mylang
import plot

let ch = plot.chart(title: "Quarterly Sales")
ch.add_bar_named("Revenue", ["Q1", "Q2", "Q3", "Q4"], [12.0, 18.5, 15.0, 24.0])
ch.save_svg("sales.svg", 640, 360)
ch.free()
```

### `term`
Cross-platform Terminal, ANSI styling, raw keyboard input, tables, spinners, and interactive prompts (`lib/term.myl`).

- **Types:** `Size`, `Style`, `Spinner`
- **API:** `init`, `is_tty`, `supports_color`, `cols`, `rows`, `size`, `set_raw`, `key_available`, `read_key`, `clear`, `move_to`, `hide_cursor`, `show_cursor`, `style()` (`bold`, `dim`, `italic`, `fg`, `bg`, `paint`), `red`, `green`, `yellow`, `blue`, `cyan`, `table`, `table_aligned`, `box`, `progress_bar`, `confirm`, `prompt`, `select`, `Spinner`

```mylang
import term

term.init()
let badge = term.style().bold().cyan().paint("MYLANG")
term.writeln(f"{badge} " + term.green("ready"))
```

### `mylang_syntax`
GapBuffer, $O(\log N)$ line index, incremental `.myl` syntax tokenizer, undo stack, and editor themes (`lib/mylang_syntax.myl`).

- **Types:** `GapBuffer`, `UndoStack`, `UndoOp`, `TokenSpan`, `LineTokens`, `EditorTheme`, `EditorConfig`
- **API:** `gap_buffer_new`, `undo_stack_new`, `tokenize_line`, `scan_line_end_state`, `token_color`, `theme_dark`, `theme_light`, `theme_monokai`, `editor_config_default`, `visual_col`, `byte_col_from_visual`, `expand_tabs_segment`

```mylang
import mylang_syntax as syn

let gb = syn.gap_buffer_new("def main() -> int\n  return 0\nend\n")
let lt = syn.tokenize_line(gb.line_text(0), syn.STATE_NORMAL)
print(f"lines={gb.line_count()} tokens_on_line0={lt.spans.len()}")
```

## Concurrency & Testing

### `thread`
Portable multithreading, synchronization primitives, thread pool, and channels (`lib/thread.myl`).

- **Types:** `Thread`, `TaskBox`, `Mutex`, `RwLock`, `AtomicInt`, `AtomicBool`, `WaitGroup`, `Event`, `Semaphore`, `Once`, `ThreadPool`, `Channel`, `RecvResult`, `RecvIntResult`, `RecvPtrResult`
- **API:** `spawn`, `sleep_ms`, `yield_now`, `current_id`, `cpu_count`, `mutex`, `rwlock`, `atomic_int`, `atomic_bool`, `wait_group`, `event`, `semaphore`, `once`, `pool`, `channel`

```mylang
import thread

let ctr = thread.atomic_int(0)
let t = thread.spawn(fn() -> void
  ctr.add(10)
end)
t.join()
print(ctr.load())
ctr.free()
```

### `test`
Closure-driven unit test runner and assertion helpers (`lib/test.myl`).

- **Types:** `Suite`, `T`
- **API:** `suite(name)` → `Suite` (`it`, `skip`, `passed`, `failed`, `finish`), `T` (`ok`, `fail`, `eq_int`, `ne_int`, `eq_i64`, `eq_bool`, `eq_str`, `ne_str`, `near`, `contains`)

```mylang
import test

let s = test.suite("arithmetic")
s.it("adds integers", fn(t: test.T)
  t.eq_int(2 + 2, 4)
end)
return s.finish()
```

## Memory & Low-Level FFI

### `alloc`
Pure-Mylang deterministic low-level allocators over raw `ptr` (`lib/ffi`): `BumpArena` (true hardware-aligned linear bump + `mark`/`restore`/`reset`/`alloc_array`/`alloc_bytes`), `PoolAllocator` (O(1) fixed-size or cache-line-aligned slab with double-free & alignment guards), and `FreeListAllocator` (variable-size first-fit with `realloc`, splitting, address-order bidirectional coalescing, `block_size`, `largest_free`, and magic/double-free guards) (`lib/alloc.myl`).

- **Types:** `BumpArena`, `PoolAllocator`, `FreeListAllocator`, `PtrResult`, `ArenaResult`, `PoolResult`, `FreeListResult`
- **API:** `is_power_of_two`, `align_up`, `align_up_i64`, `arena`, `pool`, `pool_aligned`, `free_list`; `BumpArena.alloc`, `alloc_zeroed`, `alloc_array`, `alloc_bytes`, `mark`, `restore`, `reset`, `used`, `capacity`, `remaining`, `free`; `PoolAllocator.alloc`, `alloc_zeroed`, `dealloc`, `owns`, `is_allocated`, `reset`, `used`, `capacity`, `slot_size`, `available`, `free`; `FreeListAllocator.alloc`, `alloc_zeroed`, `realloc`, `dealloc`, `block_size`, `largest_free`, `reset`, `used`, `capacity`, `free_blocks`, `free`

```mylang
import alloc

match alloc.pool(64, 16)
  case alloc.PoolResult.Ok(pl):
    defer pl.free()
    match pl.alloc_zeroed()
      case alloc.PtrResult.Ok(p):
        store_i32(p, 42)
        pl.dealloc(p)
      case _:
        pass
    end
  case alloc.PoolResult.Err(err):
    print(err)
end
```

### `bin`
Pure-Mylang binary packing, endian-aware `ByteReader`/`ByteWriter`, bounded zero-copy sub-readers, IEEE-754 float bit conversions, ULEB128/SLEB128, UTF-16LE, MSB/LSB `BitReader`/`BitWriter`, checksums (`crc32`, `adler32`, `fnv1a64`), and hex/hexdump utilities (`lib/bin.myl`).

- **Types:** `ByteReader`, `ByteWriter`, `BitReader`, `BitWriter`, `ReaderResult`, `IntResult`, `I64Result`, `FloatResult`, `BytesResult`, `StrResult`, `VoidResult`
- **API:** `reader`, `reader_from_str`, `reader_from_ptr`, `writer`, `bit_reader`, `bit_writer`, `f32_to_bits`, `bits_to_f32`, `f64_to_bits`, `bits_to_f64`, `bswap16`, `bswap32`, `bswap64`, `get_u8`, `get_u16_le`/`be`, `get_u32_le`/`be`, `get_i32_le`/`be`, `get_i64_le`/`be`, `get_f32_le`/`be`, `get_f64_le`/`be`, `get_bytes`, `get_cstr`, `crc32`, `adler32`, `fnv1a64`, `to_hex`, `from_hex`, `hexdump`; `ByteReader.pos`, `len`, `remaining`, `eof`, `seek`, `skip`, `align`, `sub_reader`, `slice`, `peek_u8`, `read_u8`/`i8`, `read_u16_le`/`be`, `read_i16_le`/`be`, `read_u32_le`/`be`, `read_i32_le`/`be`, `read_i64_le`/`be`, `read_f32_le`/`be`, `read_f64_le`/`be`, `read_uleb128`, `read_sleb128`, `read_bytes`, `read_str`, `read_cstr`, `read_until`, `read_utf16le`, `match_magic`, `free`; `ByteWriter.len`, `data_ptr`, `clear`, `to_bytes`, `write_*`, `write_uleb128`, `write_sleb128`, `write_bytes`, `write_str`, `write_cstr`, `write_utf16le`, `write_zeros`, `align`, `patch_u16_le`/`be`, `patch_u32_le`/`be`, `patch_i64_le`/`be`, `patch_bytes`, `free`; `BitReader.bits_remaining`, `align_byte`, `read_bits`, `read_bits_lsb`, `read_bit`; `BitWriter.write_bit`, `write_bits`, `write_bits_lsb`, `flush`, `flush_lsb`, `free`

```mylang
import bin

let w = bin.writer()
defer w.free()
w.write_str("MZ")
w.write_u16_le(144)
let buf = w.to_bytes()
defer buf.free()
print(bin.hexdump(buf))
```

### `bits`
Pure-Mylang bit manipulation (`rotl`/`rotr`, `popcnt`, `clz`/`ctz`, bit reversal, byte swap, power-of-two helpers, bitfield `extract`/`insert`) and heap-backed `BitSet` (`lib/bits.myl`).

- **Types:** `BitSet`, `BitSetResult`
- **API:** `rotl32`, `rotr32`, `rotl64`, `rotr64`, `popcnt32`, `popcnt64`, `clz32`, `clz64`, `ctz32`, `ctz64`, `reverse32`, `reverse64`, `bswap16`, `bswap32`, `bswap64`, `is_pow2`, `next_pow2`, `extract`, `insert`, `bitset`; `BitSet.len`, `set`, `clear`, `toggle`, `test`, `set_all`, `clear_all`, `invert`, `set_range`, `clear_range`, `count`, `any`, `none`, `first_set`, `first_clear`, `and_with`, `or_with`, `xor_with`, `equals`, `is_subset_of`, `clone`, `free`

```mylang
import bits

match bits.bitset(128)
  case bits.BitSetResult.Ok(bs):
    defer bs.free()
    let _ = bs.set(5)
    let _ = bs.set(70)
    print(f"count={bs.count()} first={bs.first_set(0)}")
  case bits.BitSetResult.Err(err):
    print(err)
end
```

### `mmap`
Portable Win32/POSIX memory-mapped files (`CreateFileMappingW`/`MapViewOfFile` / `mmap`) and anonymous virtual memory with page protection (`VirtualAlloc`/`VirtualProtect` / `mprotect` + instruction-cache flush for W^X JITs) (`lib/mmap.myl`, `src/runtime/mylang_mmap.c`).

- **Types:** `MmapFile`, `MmapResult`, `VMem`, `VMemResult`
- **Constants:** `PROT_NONE`, `PROT_READ`, `PROT_WRITE`, `PROT_EXEC`, `PROT_RW`, `PROT_RX`, `PROT_RWX`
- **API:** `page_size`, `last_error`, `open_readonly`, `open_rw`, `open_cow`, `create`, `vmem_alloc`; `MmapFile.is_open`, `data`, `size`, `len`, `is_writable`, `read_u8`, `write_u8`, `write_bytes`, `to_bytes`, `flush`, `close`, `free`; `VMem.is_valid`, `data`, `size`, `prot`, `protect`, `protect_range`, `free`

```mylang
import mmap

match mmap.vmem_alloc(i64(mmap.page_size()), mmap.PROT_RW)
  case mmap.VMemResult.Ok(vm):
    defer vm.free()
    store_i64(vm.data(), i64(42))
    let _ = vm.protect(mmap.PROT_RX)
  case mmap.VMemResult.Err(err):
    print(err)
end
```

### `ringbuf`
Pure-Mylang fixed-capacity circular buffers (`RingBuf` for bytes with two-chunk wrap-around `memcpy` and `I64RingBuf` for `i64` queues) (`lib/ringbuf.myl`).

- **Types:** `RingBuf`, `RingResult`, `ByteResult`, `BytesResult`, `I64RingBuf`, `I64RingResult`, `I64Result`
- **API:** `new`, `new_i64`; `RingBuf.len`, `capacity`, `available`, `is_empty`, `is_full`, `clear`, `push_byte`, `push_overwrite`, `pop_byte`, `peek_byte`, `write`, `write_all`, `write_str`, `write_ptr`, `write_overwrite`, `read`, `read_exact`, `read_until`, `read_into_ptr`, `peek`, `peek_into_ptr`, `consume`, `find_byte`, `free`; `I64RingBuf.len`, `capacity`, `available`, `is_empty`, `is_full`, `clear`, `push`, `push_overwrite`, `pop`, `peek`, `free`

```mylang
import ringbuf

match ringbuf.new(1024)
  case ringbuf.RingResult.Ok(rb):
    defer rb.free()
    rb.write_str("ping\n")
    let nl = rb.find_byte(10)
    print(f"nl={nl} len={rb.len()}")
  case ringbuf.RingResult.Err(err):
    print(err)
end
```

### `mem`
Scoped bump-arena allocator and heap tracking helpers (`lib/mem.myl`).

- **API:** `arena_push`, `arena_pop`, `arena_reset`, `persist_str`, `live_allocs`, `live_bytes`, `total_allocs`, `arena_used`, `arena_depth`

```mylang
import mem

mem.arena_push()
let tmp = "allocated inside arena"
let saved = mem.persist_str(tmp)
mem.arena_pop()
print(f"{saved} (depth={mem.arena_depth()})")
```

### `ffi`
Dynamic library loading (`dlopen`/`LoadLibrary`), symbol resolution, C-string & UTF-16 conversions, and raw memory helpers (`lib/ffi.myl`).

- **Types:** `Lib`, `LibResult`, `PtrResult`
- **API:** `open`, `open_self`, `Lib.is_open`, `sym`, `has`, `close`, `alloc`, `calloc`, `realloc`, `zero`, `copy`, `move`, `cmp`, `c_strlen`, `copy_str`, `copy_str_n`, `to_wide`, `from_wide`, `bytes_copy`, `free_ptr`, `last_error`

```mylang
import ffi

match ffi.open("kernel32.dll")
  case ffi.LibResult.Ok(lib):
    let ok = lib.has("GetTickCount64")
    print(f"has GetTickCount64={ok}")
    lib.close()
  case ffi.LibResult.Err(err):
    print(err)
end
```

### `c_rt`
Direct FFI bindings to standard C runtime functions (`lib/c_rt.myl`).

- **API:** `puts`, `malloc`, `calloc`, `realloc`, `free`, `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`

```mylang
import c_rt

c_rt.puts("Hello via C puts()")
print(c_rt.strlen("mylang"))
```

### `user32`
Minimal Win32 `user32.dll` binding (`lib/user32.myl`).

- **API:** `MessageBoxA(hwnd: int, text: str, caption: str, flags: int) -> int`

```mylang
import user32

user32.MessageBoxA(0, "Hello from Mylang!", "Win32 FFI", 0)
```
