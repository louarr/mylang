# MylZip

A modern Win11/Fluent 7-Zip File Manager alternative written in **mylang** (`lib/zip`, `lib/webview`, `lib/gui`, `lib/fs`, `lib/path`, `lib/json`, `lib/os`, `lib/args`), starting with `.zip` archives and a clean format-agnostic archive layer (`src/archive.myl`).

## Build & Run

From the `mylang` repository root:

```powershell
# Run GUI (optionally pass a .zip or folder path)
.\build-cpp\mylangc.exe run mylzip
.\build-cpp\mylangc.exe run mylzip -- path\to\archive.zip

# Build standalone GUI executable
.\build-cpp\mylangc.exe build mylzip

# Run automated headless verification
.\build-cpp\mylangc.exe run mylzip -- --headless-check
```
