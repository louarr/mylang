#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "mylang_mem.c"

void mylang_ffie_null_abort(const char* ctx) {
  fprintf(stderr, "FFI error: null pointer (%s)\n", ctx ? ctx : "unknown");
  fflush(stderr);
  exit(1);
}

#if defined(_MSC_VER)
static __declspec(thread) char g_mylang_dl_err[256] = {0};
#else
static _Thread_local char g_mylang_dl_err[256] = {0};
#endif

const char* mylang_dlerror(void) { return g_mylang_dl_err; }

static void mylang_dl_set_err(const char* msg) {
  if (!msg) msg = "";
  snprintf(g_mylang_dl_err, sizeof(g_mylang_dl_err), "%s", msg);
}

#ifdef _WIN32
static void mylang_dl_set_winerr(const char* prefix, DWORD err) {
  wchar_t wbuf[256];
  DWORD n = FormatMessageW(
      FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, err, 0,
      wbuf, (DWORD)(sizeof(wbuf) / sizeof(wbuf[0])), NULL);
  while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' ||
                   wbuf[n - 1] == L' ')) {
    wbuf[--n] = L'\0';
  }
  char msg[192] = {0};
  if (n > 0) {
    WideCharToMultiByte(CP_UTF8, 0, wbuf, (int)n, msg, (int)sizeof(msg) - 1,
                        NULL, NULL);
  } else {
    snprintf(msg, sizeof(msg), "Win32 error %lu", (unsigned long)err);
  }
  snprintf(g_mylang_dl_err, sizeof(g_mylang_dl_err), "%s: %s",
           prefix ? prefix : "dl error", msg);
}
#endif

void* mylang_dlopen(const char* path) {
  g_mylang_dl_err[0] = '\0';
#ifdef _WIN32
  if (!path || path[0] == '\0') {
    HMODULE m = LoadLibraryW(L"ucrtbase.dll");
    if (!m) mylang_dl_set_winerr("dlopen(ucrtbase.dll)", GetLastError());
    return (void*)m;
  }
  int wlen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
  if (wlen <= 0) {
    mylang_dl_set_err("dlopen: invalid UTF-8 path");
    return (void*)0;
  }
  wchar_t* wp = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
  if (!wp) {
    mylang_dl_set_err("dlopen: out of memory");
    return (void*)0;
  }
  MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, wlen);
  HMODULE m = LoadLibraryW(wp);
  DWORD err = m ? 0 : GetLastError();
  free(wp);
  if (!m) mylang_dl_set_winerr("dlopen", err);
  return (void*)m;
#else
  void* h = (!path || path[0] == '\0') ? dlopen("libc.so.6", RTLD_NOW)
                                       : dlopen(path, RTLD_NOW);
  if (!h) {
    const char* e = dlerror();
    mylang_dl_set_err(e ? e : "dlopen failed");
  }
  return h;
#endif
}

#ifdef _WIN32
static void* win_dlsym_one(HMODULE mod, const char* name) {
  if (!mod || !name) return (void*)0;
  return (void*)GetProcAddress(mod, name);
}

static void* win_dlsym_fallback(const char* name) {
  static const char* const kMods[] = {"ucrtbase.dll", "msvcrt.dll",
                                      "api-ms-win-crt-stdio-l1-1-0.dll",
                                      NULL};
  for (int i = 0; kMods[i]; ++i) {
    HMODULE m = GetModuleHandleA(kMods[i]);
    void* p = win_dlsym_one(m, name);
    if (p) return p;
  }
  return (void*)0;
}
#endif

void* mylang_dlsym(void* handle, const char* name) {
  g_mylang_dl_err[0] = '\0';
  if (!name) {
    mylang_dl_set_err("dlsym: null symbol name");
    return (void*)0;
  }
#ifdef _WIN32
  void* p = handle ? win_dlsym_one((HMODULE)handle, name)
                   : win_dlsym_fallback(name);
  if (!p) mylang_dl_set_winerr("dlsym", GetLastError());
  return p;
#else
  dlerror();
  void* p = handle ? dlsym(handle, name) : dlsym(RTLD_DEFAULT, name);
  if (!p) {
    const char* e = dlerror();
    mylang_dl_set_err(e ? e : "dlsym: symbol not found");
  }
  return p;
#endif
}

int mylang_dlclose(void* handle) {
  if (!handle) return 0;
#ifdef _WIN32
  if (FreeLibrary((HMODULE)handle)) return 0;
  mylang_dl_set_winerr("dlclose", GetLastError());
  return 1;
#else
  int rc = dlclose(handle);
  if (rc != 0) {
    const char* e = dlerror();
    mylang_dl_set_err(e ? e : "dlclose failed");
  }
  return rc;
#endif
}

/* ---- FFI memory, C-string, and UTF-16 wide-string helpers ---- */

void* mylang_ffi_alloc(size_t n) { return malloc(n > 0 ? n : 1); }
void* mylang_ffi_calloc(size_t count, size_t size) {
  return calloc(count > 0 ? count : 1, size > 0 ? size : 1);
}
void* mylang_ffi_realloc(void* p, size_t n) { return realloc(p, n > 0 ? n : 1); }
void mylang_ffi_free(void* p) { free(p); }

void mylang_ffi_zero(void* p, size_t n) {
  if (p && n > 0) memset(p, 0, n);
}

void mylang_ffi_copy(void* dst, const void* src, size_t n) {
  if (dst && src && n > 0) memcpy(dst, src, n);
}

void mylang_ffi_move(void* dst, const void* src, size_t n) {
  if (dst && src && n > 0) memmove(dst, src, n);
}

int mylang_ffi_cmp(const void* a, const void* b, size_t n) {
  if (n == 0) return 0;
  if (!a && !b) return 0;
  if (!a) return -1;
  if (!b) return 1;
  int r = memcmp(a, b, n);
  return (r < 0) ? -1 : (r > 0 ? 1 : 0);
}

size_t mylang_ffi_c_strlen(const char* p) { return p ? strlen(p) : 0; }
size_t mylang_ffi_str_len(const char* s) { return s ? strlen(s) : 0; }
int mylang_ffi_c_strcmp(const char* a, const char* b) {
  if (!a && !b) return 0;
  if (!a) return -1;
  if (!b) return 1;
  return strcmp(a, b);
}

const char* mylang_ffi_copy_str(const char* p) {
  if (!p) {
    char* empty = (char*)mylang_alloc(1);
    if (!empty) exit(1);
    empty[0] = '\0';
    return empty;
  }
  size_t n = strlen(p);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, p, n);
  out[n] = '\0';
  return out;
}

const char* mylang_ffi_copy_str_n(const char* p, size_t max_len) {
  if (!p || max_len == 0) {
    char* empty = (char*)mylang_alloc(1);
    if (!empty) exit(1);
    empty[0] = '\0';
    return empty;
  }
  size_t n = 0;
  while (n < max_len && p[n] != '\0') n++;
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, p, n);
  out[n] = '\0';
  return out;
}

uint8_t* mylang_ffi_bytes_copy(const void* p, size_t n) {
  uint8_t* out = (uint8_t*)mylang_alloc(n > 0 ? n : 1);
  if (!out) exit(1);
  if (p && n > 0) memcpy(out, p, n);
  return out;
}

void* mylang_ffi_to_wide(const char* s) {
  if (!s) s = "";
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) n = 1;
  uint16_t* w = (uint16_t*)malloc((size_t)n * sizeof(uint16_t));
  if (!w) return NULL;
  if (MultiByteToWideChar(CP_UTF8, 0, s, -1, (wchar_t*)w, n) <= 0) w[0] = 0;
  return (void*)w;
#else
  size_t slen = strlen(s);
  uint16_t* w = (uint16_t*)malloc((slen + 1) * sizeof(uint16_t));
  if (!w) return NULL;
  size_t i = 0, j = 0;
  while (i < slen) {
    uint8_t c = (uint8_t)s[i];
    uint32_t cp = 0;
    if (c < 0x80u) {
      cp = c;
      i += 1;
    } else if ((c & 0xE0u) == 0xC0u && i + 1 < slen) {
      cp = ((uint32_t)(c & 0x1Fu) << 6) | (uint32_t)(s[i + 1] & 0x3Fu);
      i += 2;
    } else if ((c & 0xF0u) == 0xE0u && i + 2 < slen) {
      cp = ((uint32_t)(c & 0x0Fu) << 12) |
           ((uint32_t)(s[i + 1] & 0x3Fu) << 6) | (uint32_t)(s[i + 2] & 0x3Fu);
      i += 3;
    } else if ((c & 0xF8u) == 0xF0u && i + 3 < slen) {
      cp = ((uint32_t)(c & 0x07u) << 18) |
           ((uint32_t)(s[i + 1] & 0x3Fu) << 12) |
           ((uint32_t)(s[i + 2] & 0x3Fu) << 6) | (uint32_t)(s[i + 3] & 0x3Fu);
      i += 4;
    } else {
      cp = 0xFFFDu;
      i += 1;
    }
    if (cp <= 0xFFFFu) {
      w[j++] = (uint16_t)cp;
    } else {
      cp -= 0x10000u;
      w[j++] = (uint16_t)(0xD800u + (cp >> 10));
      w[j++] = (uint16_t)(0xDC00u + (cp & 0x3FFu));
    }
  }
  w[j] = 0;
  return (void*)w;
#endif
}

const char* mylang_ffi_from_wide(const void* wp) {
  if (!wp) {
    char* empty = (char*)mylang_alloc(1);
    if (!empty) exit(1);
    empty[0] = '\0';
    return empty;
  }
#ifdef _WIN32
  const wchar_t* w = (const wchar_t*)wp;
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  if (n <= 0) n = 1;
  char* out = (char*)mylang_alloc((size_t)n);
  if (!out) exit(1);
  if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL) <= 0)
    out[0] = '\0';
  return out;
#else
  const uint16_t* w = (const uint16_t*)wp;
  size_t wlen = 0;
  while (w[wlen] != 0) wlen++;
  char* out = (char*)mylang_alloc(wlen * 3 + 1);
  if (!out) exit(1);
  size_t i = 0, j = 0;
  while (i < wlen) {
    uint32_t cp = w[i++];
    if (cp >= 0xD800u && cp <= 0xDBFFu && i < wlen && w[i] >= 0xDC00u &&
        w[i] <= 0xDFFFu) {
      cp = 0x10000u + (((cp - 0xD800u) << 10) | (uint32_t)(w[i++] - 0xDC00u));
    }
    if (cp < 0x80u) {
      out[j++] = (char)cp;
    } else if (cp < 0x800u) {
      out[j++] = (char)(0xC0u | (cp >> 6));
      out[j++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp < 0x10000u) {
      out[j++] = (char)(0xE0u | (cp >> 12));
      out[j++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
      out[j++] = (char)(0x80u | (cp & 0x3Fu));
    } else {
      out[j++] = (char)(0xF0u | (cp >> 18));
      out[j++] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
      out[j++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
      out[j++] = (char)(0x80u | (cp & 0x3Fu));
    }
  }
  out[j] = '\0';
  return out;
#endif
}

static int mylang_fseek64(FILE* f, int64_t off, int whence) {
#ifdef _WIN32
  return _fseeki64(f, off, whence);
#else
  return fseeko(f, (off_t)off, whence);
#endif
}

static int64_t mylang_ftell64(FILE* f) {
#ifdef _WIN32
  return _ftelli64(f);
#else
  return (int64_t)ftello(f);
#endif
}

#if defined(_MSC_VER)
static __declspec(thread) int g_mylang_fs_errno = 0;
#else
static _Thread_local int g_mylang_fs_errno = 0;
#endif

#ifdef _WIN32
static wchar_t* mylang_fs_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) n = 1;
  wchar_t* w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (!w) return NULL;
  if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) w[0] = L'\0';
  return w;
}

static char* mylang_fs_wide_to_utf8(const wchar_t* w) {
  if (!w) w = L"";
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  if (n <= 0) n = 1;
  char* out = (char*)mylang_alloc((size_t)n);
  if (!out) exit(1);
  if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL) <= 0)
    out[0] = '\0';
  return out;
}

static int mylang_fs_winerr_to_errno(DWORD err) {
  switch (err) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
      return ENOENT;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
      return EACCES;
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
      return EEXIST;
    case ERROR_INVALID_PARAMETER:
    case ERROR_INVALID_NAME:
      return EINVAL;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
      return ENOMEM;
    case ERROR_DISK_FULL:
      return ENOSPC;
    default:
      return EIO;
  }
}
#endif

static FILE* mylang_fs_fopen(const char* path, const char* mode) {
  if (!path || !mode) {
    errno = EINVAL;
    return NULL;
  }
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  wchar_t* wm = mylang_fs_utf8_to_wide(mode);
  if (!wp || !wm) {
    free(wp);
    free(wm);
    errno = ENOMEM;
    return NULL;
  }
  FILE* f = _wfopen(wp, wm);
  int saved = errno;
  free(wp);
  free(wm);
  errno = saved;
  return f;
#else
  return fopen(path, mode);
#endif
}

const char* mylang_fs_last_error(void) {
  if (g_mylang_fs_errno == 0) return "";
  return strerror(g_mylang_fs_errno);
}

int mylang_fs_write_bytes(const char* path, const void* data, size_t len) {
  if (!path || (!data && len > 0)) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  errno = 0;
  FILE* f = mylang_fs_fopen(path, "wb");
  if (!f) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  size_t written = len > 0 ? fwrite(data, 1, len, f) : 0;
  int close_rc = fclose(f);
  if (written != len || close_rc != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  g_mylang_fs_errno = 0;
  return 1;
}

int mylang_fs_write_text(const char* path, const char* text) {
  if (!path || !text) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  return mylang_fs_write_bytes(path, text, strlen(text));
}

int mylang_fs_append_bytes(const char* path, const void* data, size_t len) {
  if (!path || (!data && len > 0)) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  errno = 0;
  FILE* f = mylang_fs_fopen(path, "ab");
  if (!f) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  size_t written = len > 0 ? fwrite(data, 1, len, f) : 0;
  int close_rc = fclose(f);
  if (written != len || close_rc != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  g_mylang_fs_errno = 0;
  return 1;
}

int mylang_fs_append_text(const char* path, const char* text) {
  if (!path || !text) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  return mylang_fs_append_bytes(path, text, strlen(text));
}

void* mylang_fs_read_bytes(const char* path, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!path) {
    g_mylang_fs_errno = EINVAL;
    return NULL;
  }
  errno = 0;
  FILE* f = mylang_fs_fopen(path, "rb");
  if (!f) {
    g_mylang_fs_errno = errno ? errno : ENOENT;
    return NULL;
  }
  if (mylang_fseek64(f, 0, SEEK_END) == 0) {
    int64_t sz = mylang_ftell64(f);
    if (sz >= 0 && mylang_fseek64(f, 0, SEEK_SET) == 0) {
      size_t n = (size_t)sz;
      char* buf = (char*)malloc(n + 1);
      if (!buf) {
        g_mylang_fs_errno = ENOMEM;
        fclose(f);
        return NULL;
      }
      size_t got = n > 0 ? fread(buf, 1, n, f) : 0;
      int err = ferror(f);
      fclose(f);
      if (err) {
        g_mylang_fs_errno = errno ? errno : EIO;
        free(buf);
        return NULL;
      }
      buf[got] = '\0';
      if (out_len) *out_len = got;
      g_mylang_fs_errno = 0;
      return buf;
    }
  }
  /* Streaming fallback for non-seekable files (FIFOs, procfs, pipes). */
  size_t cap = 4096;
  size_t len = 0;
  char* buf = (char*)malloc(cap);
  if (!buf) {
    g_mylang_fs_errno = ENOMEM;
    fclose(f);
    return NULL;
  }
  char chunk[4096];
  for (;;) {
    size_t got = fread(chunk, 1, sizeof(chunk), f);
    if (got == 0) {
      if (ferror(f)) {
        g_mylang_fs_errno = errno ? errno : EIO;
        free(buf);
        fclose(f);
        return NULL;
      }
      break;
    }
    if (len + got + 1 > cap) {
      while (len + got + 1 > cap) cap = (cap * 1618 + 999) / 1000;
      char* nb = (char*)realloc(buf, cap);
      if (!nb) {
        g_mylang_fs_errno = ENOMEM;
        free(buf);
        fclose(f);
        return NULL;
      }
      buf = nb;
    }
    memcpy(buf + len, chunk, got);
    len += got;
  }
  fclose(f);
  buf[len] = '\0';
  if (out_len) *out_len = len;
  g_mylang_fs_errno = 0;
  return buf;
}

void* mylang_fs_read_text(const char* path) {
  return mylang_fs_read_bytes(path, NULL);
}

int mylang_fs_exists(const char* path) {
  if (!path) return 0;
  FILE* f = mylang_fs_fopen(path, "rb");
  if (!f) return 0;
  fclose(f);
  return 1;
}

int mylang_fs_remove(const char* path) {
  if (!path) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  errno = 0;
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  if (!wp) {
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
  int rc = _wremove(wp);
  int saved = errno;
  free(wp);
  if (rc != 0) {
    g_mylang_fs_errno = saved ? saved : EIO;
    return 0;
  }
#else
  if (remove(path) != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
#endif
  g_mylang_fs_errno = 0;
  return 1;
}

size_t mylang_fs_file_size(const char* path) {
  if (!path) return 0;
  FILE* f = mylang_fs_fopen(path, "rb");
  if (!f) return 0;
  if (mylang_fseek64(f, 0, SEEK_END) != 0) {
    fclose(f);
    return 0;
  }
  int64_t sz = mylang_ftell64(f);
  fclose(f);
  return sz > 0 ? (size_t)sz : 0;
}

int mylang_fs_copy(const char* src, const char* dst) {
  if (!src || !dst) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  errno = 0;
  FILE* in = mylang_fs_fopen(src, "rb");
  if (!in) {
    g_mylang_fs_errno = errno ? errno : ENOENT;
    return 0;
  }
  FILE* out = mylang_fs_fopen(dst, "wb");
  if (!out) {
    g_mylang_fs_errno = errno ? errno : EIO;
    fclose(in);
    return 0;
  }
  char* buf = (char*)malloc(65536);
  if (!buf) {
    g_mylang_fs_errno = ENOMEM;
    fclose(in);
    fclose(out);
    return 0;
  }
  int ok = 1;
  for (;;) {
    size_t got = fread(buf, 1, 65536, in);
    if (got > 0) {
      if (fwrite(buf, 1, got, out) != got) {
        g_mylang_fs_errno = errno ? errno : EIO;
        ok = 0;
        break;
      }
    }
    if (got < 65536) {
      if (ferror(in)) {
        g_mylang_fs_errno = errno ? errno : EIO;
        ok = 0;
      }
      break;
    }
  }
  free(buf);
  fclose(in);
  if (fclose(out) != 0 && ok) {
    g_mylang_fs_errno = errno ? errno : EIO;
    ok = 0;
  }
  if (ok) g_mylang_fs_errno = 0;
  return ok;
}

int mylang_fs_rename(const char* src, const char* dst) {
  if (!src || !dst) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
#ifdef _WIN32
  wchar_t* ws = mylang_fs_utf8_to_wide(src);
  wchar_t* wd = mylang_fs_utf8_to_wide(dst);
  if (!ws || !wd) {
    free(ws);
    free(wd);
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
  BOOL ok = MoveFileExW(ws, wd, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
  DWORD err = ok ? 0 : GetLastError();
  free(ws);
  free(wd);
  if (!ok) {
    g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
    return 0;
  }
#else
  errno = 0;
  if (rename(src, dst) != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
#endif
  g_mylang_fs_errno = 0;
  return 1;
}

static volatile long g_mylang_fs_tmp_seq = 0;

static long mylang_fs_next_seq(void) {
#ifdef _WIN32
  return InterlockedIncrement(&g_mylang_fs_tmp_seq);
#else
  return __sync_add_and_fetch(&g_mylang_fs_tmp_seq, 1);
#endif
}

int mylang_fs_write_bytes_atomic(const char* path, const void* data, size_t len) {
  if (!path || (!data && len > 0)) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  size_t plen = strlen(path);
  char* tmp = (char*)malloc(plen + 64);
  if (!tmp) {
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
#ifdef _WIN32
  unsigned long pid = (unsigned long)GetCurrentProcessId();
#else
  unsigned long pid = (unsigned long)getpid();
#endif
  long seq = mylang_fs_next_seq();
  snprintf(tmp, plen + 64, "%s.mylang_tmp.%lu.%ld", path, pid, seq);
  if (!mylang_fs_write_bytes(tmp, data, len)) {
    mylang_fs_remove(tmp);
    free(tmp);
    return 0;
  }
  if (!mylang_fs_rename(tmp, path)) {
    int saved = g_mylang_fs_errno;
    mylang_fs_remove(tmp);
    g_mylang_fs_errno = saved;
    free(tmp);
    return 0;
  }
  free(tmp);
  g_mylang_fs_errno = 0;
  return 1;
}

int mylang_fs_write_text_atomic(const char* path, const char* text) {
  if (!path || !text) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  return mylang_fs_write_bytes_atomic(path, text, strlen(text));
}

int mylang_fs_touch(const char* path) {
  if (!path) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  if (!wp) {
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
  HANDLE h = CreateFileW(wp, FILE_WRITE_ATTRIBUTES | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  DWORD err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
  free(wp);
  if (h == INVALID_HANDLE_VALUE) {
    g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
    return 0;
  }
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  SetFileTime(h, NULL, &ft, &ft);
  CloseHandle(h);
#else
  errno = 0;
  int fd = open(path, O_WRONLY | O_CREAT, 0666);
  if (fd < 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  (void)futimens(fd, NULL);
  close(fd);
#endif
  g_mylang_fs_errno = 0;
  return 1;
}

int mylang_fs_truncate(const char* path, int64_t size) {
  if (!path || size < 0) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  if (!wp) {
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
  HANDLE h = CreateFileW(wp, GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  DWORD err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
  free(wp);
  if (h == INVALID_HANDLE_VALUE) {
    g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
    return 0;
  }
  LARGE_INTEGER li;
  li.QuadPart = size;
  BOOL ok = SetFilePointerEx(h, li, NULL, FILE_BEGIN) && SetEndOfFile(h);
  if (!ok) err = GetLastError();
  CloseHandle(h);
  if (!ok) {
    g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
    return 0;
  }
#else
  errno = 0;
  if (truncate(path, (off_t)size) != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
#endif
  g_mylang_fs_errno = 0;
  return 1;
}

int mylang_fs_mkdir_p_parent(const char* path) {
  if (!path || !path[0]) return 1;
  size_t n = strlen(path);
  size_t last_sep = (size_t)-1;
  for (size_t i = 0; i < n; i++) {
    if (path[i] == '/' || path[i] == '\\') last_sep = i;
  }
  if (last_sep == (size_t)-1 || last_sep == 0) return 1;
  char* dir = (char*)malloc(last_sep + 1);
  if (!dir) {
    g_mylang_fs_errno = ENOMEM;
    return 0;
  }
  memcpy(dir, path, last_sep);
  dir[last_sep] = '\0';

  size_t start = 0;
#ifdef _WIN32
  if (last_sep >= 2 && dir[1] == ':') start = 2;
  else if (last_sep >= 2 && (dir[0] == '\\' || dir[0] == '/') && (dir[1] == '\\' || dir[1] == '/')) {
    /* Skip UNC \\server\share prefix */
    size_t j = 2;
    int parts = 0;
    while (j < last_sep && parts < 2) {
      if (dir[j] == '\\' || dir[j] == '/') parts++;
      j++;
    }
    start = j;
  }
#else
  if (dir[0] == '/') start = 1;
#endif

  for (size_t i = start; i <= last_sep; i++) {
    if (i == last_sep || dir[i] == '/' || dir[i] == '\\') {
      if (i == start) continue;
      char saved = dir[i];
      dir[i] = '\0';
#ifdef _WIN32
      wchar_t* wd = mylang_fs_utf8_to_wide(dir);
      if (wd) {
        if (!CreateDirectoryW(wd, NULL)) {
          DWORD err = GetLastError();
          if (err != ERROR_ALREADY_EXISTS) {
            free(wd);
            free(dir);
            g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
            return 0;
          }
        }
        free(wd);
      }
#else
      if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        g_mylang_fs_errno = errno ? errno : EIO;
        free(dir);
        return 0;
      }
#endif
      dir[i] = saved;
    }
  }
  free(dir);
  g_mylang_fs_errno = 0;
  return 1;
}

char* mylang_fs_create_temp_file(const char* prefix) {
  if (!prefix || !prefix[0]) prefix = "mylang_";
#ifdef _WIN32
  wchar_t wdir[MAX_PATH + 2];
  DWORD dn = GetTempPathW(MAX_PATH + 1, wdir);
  if (dn == 0 || dn > MAX_PATH) {
    g_mylang_fs_errno = EIO;
    return NULL;
  }
  char* dir_u8 = mylang_fs_wide_to_utf8(wdir);
  unsigned long pid = (unsigned long)GetCurrentProcessId();
  size_t dlen = strlen(dir_u8);
  size_t plen = strlen(prefix);
  for (int attempt = 0; attempt < 128; attempt++) {
    long seq = mylang_fs_next_seq();
    size_t cap = dlen + plen + 64;
    char* cand = (char*)mylang_alloc(cap);
    if (!cand) exit(1);
    const char* sep = (dlen > 0 && (dir_u8[dlen - 1] == '\\' || dir_u8[dlen - 1] == '/')) ? "" : "\\";
    snprintf(cand, cap, "%s%s%s%lu_%ld.tmp", dir_u8, sep, prefix, pid, seq);
    wchar_t* wc = mylang_fs_utf8_to_wide(cand);
    if (!wc) {
      mylang_free(cand);
      mylang_free(dir_u8);
      g_mylang_fs_errno = ENOMEM;
      return NULL;
    }
    HANDLE h = CreateFileW(wc, GENERIC_WRITE | GENERIC_READ, 0, NULL,
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    free(wc);
    if (h != INVALID_HANDLE_VALUE) {
      CloseHandle(h);
      mylang_free(dir_u8);
      g_mylang_fs_errno = 0;
      return cand;
    }
    mylang_free(cand);
    if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) {
      mylang_free(dir_u8);
      g_mylang_fs_errno = mylang_fs_winerr_to_errno(err);
      return NULL;
    }
  }
  mylang_free(dir_u8);
  g_mylang_fs_errno = EEXIST;
  return NULL;
#else
  const char* dir = getenv("TMPDIR");
  if (!dir || !dir[0]) dir = "/tmp";
  unsigned long pid = (unsigned long)getpid();
  size_t dlen = strlen(dir);
  size_t plen = strlen(prefix);
  for (int attempt = 0; attempt < 128; attempt++) {
    long seq = mylang_fs_next_seq();
    size_t cap = dlen + plen + 64;
    char* cand = (char*)mylang_alloc(cap);
    if (!cand) exit(1);
    const char* sep = (dlen > 0 && dir[dlen - 1] == '/') ? "" : "/";
    snprintf(cand, cap, "%s%s%s%lu_%ld.tmp", dir, sep, prefix, pid, seq);
    errno = 0;
    int fd = open(cand, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
      close(fd);
      g_mylang_fs_errno = 0;
      return cand;
    }
    int saved = errno;
    mylang_free(cand);
    if (saved != EEXIST) {
      g_mylang_fs_errno = saved ? saved : EIO;
      return NULL;
    }
  }
  g_mylang_fs_errno = EEXIST;
  return NULL;
#endif
}

int mylang_fs_same_content(const char* a, const char* b) {
  if (!a || !b) return 0;
  FILE* fa = mylang_fs_fopen(a, "rb");
  if (!fa) return 0;
  FILE* fb = mylang_fs_fopen(b, "rb");
  if (!fb) {
    fclose(fa);
    return 0;
  }
  if (mylang_fseek64(fa, 0, SEEK_END) == 0 && mylang_fseek64(fb, 0, SEEK_END) == 0) {
    int64_t sa = mylang_ftell64(fa);
    int64_t sb = mylang_ftell64(fb);
    if (sa >= 0 && sb >= 0 && sa != sb) {
      fclose(fa);
      fclose(fb);
      return 0;
    }
    mylang_fseek64(fa, 0, SEEK_SET);
    mylang_fseek64(fb, 0, SEEK_SET);
  }
  char ba[16384];
  char bb[16384];
  int same = 1;
  for (;;) {
    size_t na = fread(ba, 1, sizeof(ba), fa);
    size_t nb = fread(bb, 1, sizeof(bb), fb);
    if (na != nb || (na > 0 && memcmp(ba, bb, na) != 0)) {
      same = 0;
      break;
    }
    if (na == 0) {
      if (ferror(fa) || ferror(fb)) same = 0;
      break;
    }
  }
  fclose(fa);
  fclose(fb);
  return same;
}

void* mylang_fs_open(const char* path, const char* mode) {
  if (!path || !mode) {
    g_mylang_fs_errno = EINVAL;
    return NULL;
  }
  errno = 0;
  FILE* f = mylang_fs_fopen(path, mode);
  if (!f) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return NULL;
  }
  g_mylang_fs_errno = 0;
  return (void*)f;
}

int mylang_fs_close(void* f) {
  if (!f) return 0;
  return fclose((FILE*)f);
}

size_t mylang_fs_read(void* f, void* buf, size_t n) {
  if (!f || !buf || n == 0) return 0;
  return fread(buf, 1, n, (FILE*)f);
}

size_t mylang_fs_write(void* f, const void* buf, size_t n) {
  if (!f || !buf || n == 0) return 0;
  return fwrite(buf, 1, n, (FILE*)f);
}

int64_t mylang_fs_write_str(void* f, const char* s) {
  if (!f || !s) return 0;
  size_t n = strlen(s);
  if (n == 0) return 0;
  return (int64_t)fwrite(s, 1, n, (FILE*)f);
}

int mylang_fs_seek(void* f, size_t off, int whence) {
  if (!f) return -1;
  return mylang_fseek64((FILE*)f, (int64_t)off, whence);
}

int mylang_fs_seek64(void* f, int64_t off, int whence) {
  if (!f) return 0;
  return mylang_fseek64((FILE*)f, off, whence) == 0 ? 1 : 0;
}

size_t mylang_fs_tell(void* f) {
  if (!f) return 0;
  int64_t pos = mylang_ftell64((FILE*)f);
  return pos > 0 ? (size_t)pos : 0;
}

int64_t mylang_fs_tell64(void* f) {
  if (!f) return -1;
  return mylang_ftell64((FILE*)f);
}

int mylang_fs_flush(void* f) {
  if (!f) return -1;
  return fflush((FILE*)f);
}

int mylang_fs_eof(void* f) {
  if (!f) return 1;
  return feof((FILE*)f) ? 1 : 0;
}

char* mylang_fs_read_line(void* f) {
  if (!f) return NULL;
  FILE* fp = (FILE*)f;
  int c = fgetc(fp);
  if (c == EOF) return NULL;
  size_t cap = 128;
  size_t len = 0;
  char* buf = (char*)mylang_alloc(cap);
  if (!buf) exit(1);
  while (c != EOF && c != '\n') {
    if (len + 2 > cap) {
      cap = (cap * 1618 + 999) / 1000;
      char* nb = (char*)mylang_realloc(buf, cap);
      if (!nb) exit(1);
      buf = nb;
    }
    buf[len++] = (char)c;
    c = fgetc(fp);
  }
  if (len > 0 && buf[len - 1] == '\r') len--;
  buf[len] = '\0';
  return buf;
}

void* mylang_fs_read_n_bytes(void* f, size_t n, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!f || n == 0) return NULL;
  char* buf = (char*)malloc(n);
  if (!buf) {
    g_mylang_fs_errno = ENOMEM;
    return NULL;
  }
  size_t got = fread(buf, 1, n, (FILE*)f);
  if (got == 0) {
    free(buf);
    return NULL;
  }
  if (out_len) *out_len = got;
  return buf;
}

char* mylang_fs_read_all_handle(void* f) {
  if (!f) {
    char* empty = (char*)mylang_alloc(1);
    if (!empty) exit(1);
    empty[0] = '\0';
    return empty;
  }
  FILE* fp = (FILE*)f;
  size_t cap = 4096;
  size_t len = 0;
  char* buf = (char*)mylang_alloc(cap);
  if (!buf) exit(1);
  char chunk[4096];
  for (;;) {
    size_t got = fread(chunk, 1, sizeof(chunk), fp);
    if (got == 0) break;
    if (len + got + 1 > cap) {
      while (len + got + 1 > cap) cap = (cap * 1618 + 999) / 1000;
      char* nb = (char*)mylang_realloc(buf, cap);
      if (!nb) exit(1);
      buf = nb;
    }
    memcpy(buf + len, chunk, got);
    len += got;
  }
  buf[len] = '\0';
  return buf;
}

/* ---- Dynamic arrays, slicing, splicing, and string byte helpers ---- */

typedef struct {
  int32_t len;
  int32_t cap;
  void* data;
} MylangArray;

/* Golden-ratio geometric growth (~1.618x), initial minimum capacity 4. */
static int32_t mylang_grow_cap(int32_t cap, int32_t needed) {
  int64_t next = cap < 4 ? 4 : ((int64_t)cap * 1618 + 999) / 1000;
  while (next < (int64_t)needed) {
    next = (next * 1618 + 999) / 1000;
  }
  return (int32_t)next;
}

int32_t mylang_norm_index(int32_t idx, int32_t len) {
  if (idx < 0) idx += len;
  if (idx < 0 || idx >= len) {
    printf("array index out of range\n");
    exit(1);
  }
  return idx;
}

static void mylang_norm_range(int32_t len, int32_t lo, int32_t has_lo,
                              int32_t hi, int32_t has_hi,
                              int32_t* out_lo, int32_t* out_hi) {
  int32_t a = has_lo ? (lo < 0 ? len + lo : lo) : 0;
  int32_t b = has_hi ? (hi < 0 ? len + hi : hi) : len;
  if (a < 0 || b < 0 || a > b || b > len) {
    printf("slice range out of bounds\n");
    exit(1);
  }
  *out_lo = a;
  *out_hi = b;
}

void mylang_arr_slice(const MylangArray* src, int32_t lo, int32_t has_lo,
                      int32_t hi, int32_t has_hi, int32_t elem_sz,
                      MylangArray* out) {
  int32_t a = 0, b = 0;
  mylang_norm_range(src->len, lo, has_lo, hi, has_hi, &a, &b);
  int32_t n = b - a;
  void* buf = n > 0 ? mylang_alloc((size_t)n * (size_t)elem_sz) : NULL;
  if (n > 0 && buf && src->data) {
    memcpy(buf, (const char*)src->data + (size_t)a * (size_t)elem_sz,
           (size_t)n * (size_t)elem_sz);
  }
  out->len = n;
  out->cap = n;
  out->data = buf;
}

void mylang_arr_splice(const MylangArray* src, int32_t lo, int32_t hi,
                       const MylangArray* repl, int32_t elem_sz,
                       MylangArray* out) {
  int32_t a = 0, b = 0;
  mylang_norm_range(src->len, lo, 1, hi, 1, &a, &b);
  int32_t tail = src->len - b;
  int32_t n = a + repl->len + tail;
  void* buf = n > 0 ? mylang_alloc((size_t)n * (size_t)elem_sz) : NULL;
  if (buf) {
    char* dst = (char*)buf;
    if (a > 0 && src->data) {
      memcpy(dst, src->data, (size_t)a * (size_t)elem_sz);
      dst += (size_t)a * (size_t)elem_sz;
    }
    if (repl->len > 0 && repl->data) {
      memcpy(dst, repl->data, (size_t)repl->len * (size_t)elem_sz);
      dst += (size_t)repl->len * (size_t)elem_sz;
    }
    if (tail > 0 && src->data) {
      memcpy(dst, (const char*)src->data + (size_t)b * (size_t)elem_sz,
             (size_t)tail * (size_t)elem_sz);
    }
  }
  out->len = n;
  out->cap = n;
  out->data = buf;
}

void mylang_arr_concat(const MylangArray* lhs, const MylangArray* rhs,
                       int32_t elem_sz, MylangArray* out) {
  int32_t n = lhs->len + rhs->len;
  void* buf = n > 0 ? mylang_alloc((size_t)n * (size_t)elem_sz) : NULL;
  if (buf) {
    char* dst = (char*)buf;
    if (lhs->len > 0 && lhs->data) {
      memcpy(dst, lhs->data, (size_t)lhs->len * (size_t)elem_sz);
      dst += (size_t)lhs->len * (size_t)elem_sz;
    }
    if (rhs->len > 0 && rhs->data) {
      memcpy(dst, rhs->data, (size_t)rhs->len * (size_t)elem_sz);
    }
  }
  out->len = n;
  out->cap = n;
  out->data = buf;
}

void* mylang_arr_push_slot(MylangArray* arr, int32_t elem_sz) {
  int32_t needed = arr->len + 1;
  if (needed > arr->cap) {
    int32_t new_cap = mylang_grow_cap(arr->cap, needed);
    void* next = mylang_realloc(arr->data, (size_t)new_cap * (size_t)elem_sz);
    if (!next) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    arr->data = next;
    arr->cap = new_cap;
  }
  char* slot = (char*)arr->data + (size_t)arr->len * (size_t)elem_sz;
  arr->len = needed;
  return slot;
}

void* mylang_arr_pop_slot(MylangArray* arr, int32_t elem_sz) {
  if (arr->len <= 0) {
    printf("pop from empty array\n");
    exit(1);
  }
  arr->len -= 1;
  return (char*)arr->data + (size_t)arr->len * (size_t)elem_sz;
}

void mylang_arr_splice_mut(MylangArray* arr, int32_t lo, int32_t hi,
                           const MylangArray* repl, int32_t elem_sz) {
  int32_t a = 0, b = 0;
  mylang_norm_range(arr->len, lo, 1, hi, 1, &a, &b);
  int32_t rlen = repl->len;
  void* rcopy = NULL;
  const void* rdata = repl->data;
  if (rlen > 0 && repl->data && repl->data == arr->data) {
    rcopy = mylang_alloc((size_t)rlen * (size_t)elem_sz);
    if (!rcopy) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    memcpy(rcopy, repl->data, (size_t)rlen * (size_t)elem_sz);
    rdata = rcopy;
  }
  int32_t tail = arr->len - b;
  int32_t new_len = a + rlen + tail;
  if (new_len > arr->cap) {
    int32_t new_cap = mylang_grow_cap(arr->cap, new_len);
    void* next = mylang_realloc(arr->data, (size_t)new_cap * (size_t)elem_sz);
    if (!next) {
      mylang_free(rcopy);
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    arr->data = next;
    arr->cap = new_cap;
  }
  if (tail > 0 && arr->data) {
    memmove((char*)arr->data + (size_t)(a + rlen) * (size_t)elem_sz,
            (const char*)arr->data + (size_t)b * (size_t)elem_sz,
            (size_t)tail * (size_t)elem_sz);
  }
  if (rlen > 0 && rdata && arr->data) {
    memcpy((char*)arr->data + (size_t)a * (size_t)elem_sz, rdata,
           (size_t)rlen * (size_t)elem_sz);
  }
  arr->len = new_len;
  mylang_free(rcopy);
}

void mylang_arr_free(MylangArray* arr) {
  if (!arr) return;
  mylang_free(arr->data);
  arr->data = NULL;
  arr->len = 0;
  arr->cap = 0;
}

char* mylang_str_slice(const char* s, int32_t lo, int32_t has_lo,
                       int32_t hi, int32_t has_hi) {
  int32_t len = s ? (int32_t)strlen(s) : 0;
  int32_t a = 0, b = 0;
  mylang_norm_range(len, lo, has_lo, hi, has_hi, &a, &b);
  int32_t n = b - a;
  char* out = (char*)mylang_alloc((size_t)n + 1);
  if (!out) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  if (n > 0 && s) memcpy(out, s + a, (size_t)n);
  out[n] = '\0';
  return out;
}

char* mylang_str_splice(const char* s, int32_t lo, int32_t hi,
                        const char* repl) {
  int32_t len = s ? (int32_t)strlen(s) : 0;
  int32_t rlen = repl ? (int32_t)strlen(repl) : 0;
  int32_t a = 0, b = 0;
  mylang_norm_range(len, lo, 1, hi, 1, &a, &b);
  int32_t tail = len - b;
  int32_t n = a + rlen + tail;
  char* out = (char*)mylang_alloc((size_t)n + 1);
  if (!out) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  char* dst = out;
  if (a > 0 && s) {
    memcpy(dst, s, (size_t)a);
    dst += a;
  }
  if (rlen > 0 && repl) {
    memcpy(dst, repl, (size_t)rlen);
    dst += rlen;
  }
  if (tail > 0 && s) {
    memcpy(dst, s + b, (size_t)tail);
    dst += tail;
  }
  *dst = '\0';
  return out;
}

uint8_t mylang_str_byte_at(const char* s, int32_t idx) {
  int32_t len = s ? (int32_t)strlen(s) : 0;
  int32_t i = mylang_norm_index(idx, len);
  return (uint8_t)s[i];
}

void mylang_str_bytes(const char* s, MylangArray* out) {
  int32_t len = s ? (int32_t)strlen(s) : 0;
  void* buf = len > 0 ? mylang_alloc((size_t)len) : NULL;
  if (len > 0 && buf && s) memcpy(buf, s, (size_t)len);
  out->len = len;
  out->cap = len;
  out->data = buf;
}

char* mylang_bytes_to_str(const MylangArray* bs) {
  int32_t len = bs ? bs->len : 0;
  char* out = (char*)mylang_alloc((size_t)len + 1);
  if (!out) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  if (len > 0 && bs->data) memcpy(out, bs->data, (size_t)len);
  out[len] = '\0';
  return out;
}

/* ---- Dictionaries (open-addressing hash map, golden-ratio growth) ---- */

enum {
  MYLANG_KEY_U8 = 0,   /* 1-byte u8 / bool */
  MYLANG_KEY_I32 = 1,  /* 4-byte int / unit enum */
  MYLANG_KEY_I64 = 2,  /* 8-byte usize / ptr */
  MYLANG_KEY_STR = 3   /* null-terminated UTF-8 C string */
};

typedef struct {
  int32_t len;
  int32_t cap;
  int32_t used;
  int32_t key_kind;
  int32_t key_sz;
  int32_t val_sz;
  uint8_t* states; /* 0 = empty, 1 = occupied, 2 = tombstone */
  void* keys;
  void* vals;
} MylangMap;

static uint64_t mylang_hash_u64(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

static uint64_t mylang_map_hash_key(int32_t key_kind, const void* key) {
  if (key_kind == MYLANG_KEY_U8) {
    uint8_t v = *(const uint8_t*)key;
    return mylang_hash_u64((uint64_t)v);
  }
  if (key_kind == MYLANG_KEY_I32) {
    uint32_t v = *(const uint32_t*)key;
    return mylang_hash_u64((uint64_t)v);
  }
  if (key_kind == MYLANG_KEY_I64) {
    uint64_t v = *(const uint64_t*)key;
    return mylang_hash_u64(v);
  }
  /* MYLANG_KEY_STR: FNV-1a 64-bit */
  const char* s = *(const char* const*)key;
  uint64_t h = 14695981039346656037ULL;
  if (s) {
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
      h ^= (uint64_t)(*p);
      h *= 1099511628211ULL;
    }
  }
  return h;
}

static int mylang_map_keys_eq(int32_t key_kind, const void* a, const void* b) {
  if (key_kind == MYLANG_KEY_U8)
    return *(const uint8_t*)a == *(const uint8_t*)b;
  if (key_kind == MYLANG_KEY_I32)
    return *(const uint32_t*)a == *(const uint32_t*)b;
  if (key_kind == MYLANG_KEY_I64)
    return *(const uint64_t*)a == *(const uint64_t*)b;
  const char* sa = *(const char* const*)a;
  const char* sb = *(const char* const*)b;
  if (sa == sb) return 1;
  if (!sa || !sb) return 0;
  return strcmp(sa, sb) == 0;
}

static int32_t mylang_map_grow_cap(int32_t cap) {
  if (cap < 8) return 8;
  return (int32_t)(((int64_t)cap * 1618 + 999) / 1000);
}

static void mylang_map_rehash(MylangMap* m, int32_t new_cap) {
  uint8_t* nstates = (uint8_t*)mylang_calloc((size_t)new_cap, 1);
  void* nkeys = mylang_alloc((size_t)new_cap * (size_t)m->key_sz);
  void* nvals = mylang_alloc((size_t)new_cap * (size_t)m->val_sz);
  if (!nstates || !nkeys || !nvals) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  for (int32_t i = 0; i < m->cap; ++i) {
    if (m->states[i] != 1) continue;
    const void* ok = (const char*)m->keys + (size_t)i * (size_t)m->key_sz;
    const void* ov = (const char*)m->vals + (size_t)i * (size_t)m->val_sz;
    uint64_t h = mylang_map_hash_key(m->key_kind, ok);
    int32_t idx = (int32_t)(h % (uint64_t)new_cap);
    while (nstates[idx] == 1) {
      idx = (idx + 1) % new_cap;
    }
    nstates[idx] = 1;
    memcpy((char*)nkeys + (size_t)idx * (size_t)m->key_sz, ok,
           (size_t)m->key_sz);
    memcpy((char*)nvals + (size_t)idx * (size_t)m->val_sz, ov,
           (size_t)m->val_sz);
  }
  mylang_free(m->states);
  mylang_free(m->keys);
  mylang_free(m->vals);
  m->states = nstates;
  m->keys = nkeys;
  m->vals = nvals;
  m->cap = new_cap;
  m->used = m->len;
}

void* mylang_map_new(int32_t key_kind, int32_t key_sz, int32_t val_sz) {
  MylangMap* m = (MylangMap*)mylang_calloc(1, sizeof(MylangMap));
  if (!m) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  m->key_kind = key_kind;
  m->key_sz = key_sz;
  m->val_sz = val_sz;
  return m;
}

void* mylang_map_set_slot(void* mp, const void* key, int32_t key_kind,
                          int32_t key_sz, int32_t val_sz) {
  MylangMap* m = (MylangMap*)mp;
  if (m->key_sz == 0) {
    m->key_kind = key_kind;
    m->key_sz = key_sz;
    m->val_sz = val_sz;
  }
  if (m->cap == 0 || (m->used + 1) * 10 >= m->cap * 7) {
    int32_t next_cap =
        (m->cap > 0 && m->len * 10 < m->cap * 4) ? m->cap
                                                 : mylang_map_grow_cap(m->cap);
    mylang_map_rehash(m, next_cap);
  }
  uint64_t h = mylang_map_hash_key(m->key_kind, key);
  int32_t idx = (int32_t)(h % (uint64_t)m->cap);
  int32_t first_tomb = -1;
  while (m->states[idx] != 0) {
    if (m->states[idx] == 1) {
      const void* ek = (const char*)m->keys + (size_t)idx * (size_t)m->key_sz;
      if (mylang_map_keys_eq(m->key_kind, ek, key)) {
        return (char*)m->vals + (size_t)idx * (size_t)m->val_sz;
      }
    } else if (first_tomb < 0) {
      first_tomb = idx;
    }
    idx = (idx + 1) % m->cap;
  }
  int32_t dst = first_tomb >= 0 ? first_tomb : idx;
  if (m->states[dst] == 0) m->used += 1;
  m->states[dst] = 1;
  m->len += 1;
  if (m->key_kind == MYLANG_KEY_STR) {
    const char* s = *(const char* const*)key;
    size_t slen = s ? strlen(s) : 0;
    char* dup = (char*)mylang_alloc(slen + 1);
    if (!dup) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    if (slen > 0 && s) memcpy(dup, s, slen);
    dup[slen] = '\0';
    memcpy((char*)m->keys + (size_t)dst * (size_t)m->key_sz, &dup,
           sizeof(char*));
  } else {
    memcpy((char*)m->keys + (size_t)dst * (size_t)m->key_sz, key,
           (size_t)m->key_sz);
  }
  return (char*)m->vals + (size_t)dst * (size_t)m->val_sz;
}

static int32_t mylang_map_find_idx(const MylangMap* m, const void* key) {
  if (!m || m->len == 0 || m->cap == 0) return -1;
  uint64_t h = mylang_map_hash_key(m->key_kind, key);
  int32_t idx = (int32_t)(h % (uint64_t)m->cap);
  for (int32_t step = 0; step < m->cap; ++step) {
    if (m->states[idx] == 0) return -1;
    if (m->states[idx] == 1) {
      const void* ek = (const char*)m->keys + (size_t)idx * (size_t)m->key_sz;
      if (mylang_map_keys_eq(m->key_kind, ek, key)) return idx;
    }
    idx = (idx + 1) % m->cap;
  }
  return -1;
}

void* mylang_map_get_slot(void* mp, const void* key) {
  MylangMap* m = (MylangMap*)mp;
  int32_t idx = mylang_map_find_idx(m, key);
  if (idx < 0) return NULL;
  return (char*)m->vals + (size_t)idx * (size_t)m->val_sz;
}

void* mylang_map_get_slot_checked(void* mp, const void* key) {
  void* slot = mylang_map_get_slot(mp, key);
  if (!slot) {
    printf("key not found in dict\n");
    exit(1);
  }
  return slot;
}

int32_t mylang_map_has(void* mp, const void* key) {
  return mylang_map_find_idx((const MylangMap*)mp, key) >= 0 ? 1 : 0;
}

int32_t mylang_map_del(void* mp, const void* key) {
  MylangMap* m = (MylangMap*)mp;
  int32_t idx = mylang_map_find_idx(m, key);
  if (idx < 0) return 0;
  if (m->key_kind == MYLANG_KEY_STR) {
    char* dup = NULL;
    memcpy(&dup, (char*)m->keys + (size_t)idx * (size_t)m->key_sz,
           sizeof(char*));
    mylang_free(dup);
  }
  m->states[idx] = 2; /* tombstone */
  m->len -= 1;
  return 1;
}

int32_t mylang_map_len(void* mp) {
  const MylangMap* m = (const MylangMap*)mp;
  return m ? m->len : 0;
}

void mylang_map_keys(void* mp, MylangArray* out) {
  const MylangMap* m = (const MylangMap*)mp;
  int32_t n = m ? m->len : 0;
  void* buf = (n > 0 && m->key_sz > 0)
                  ? mylang_alloc((size_t)n * (size_t)m->key_sz)
                  : NULL;
  int32_t k = 0;
  if (buf) {
    for (int32_t i = 0; i < m->cap; ++i) {
      if (m->states[i] != 1) continue;
      memcpy((char*)buf + (size_t)k * (size_t)m->key_sz,
             (const char*)m->keys + (size_t)i * (size_t)m->key_sz,
             (size_t)m->key_sz);
      ++k;
    }
  }
  out->len = n;
  out->cap = n;
  out->data = buf;
}

void mylang_map_values(void* mp, MylangArray* out) {
  const MylangMap* m = (const MylangMap*)mp;
  int32_t n = m ? m->len : 0;
  void* buf = (n > 0 && m->val_sz > 0)
                  ? mylang_alloc((size_t)n * (size_t)m->val_sz)
                  : NULL;
  int32_t k = 0;
  if (buf) {
    for (int32_t i = 0; i < m->cap; ++i) {
      if (m->states[i] != 1) continue;
      memcpy((char*)buf + (size_t)k * (size_t)m->val_sz,
             (const char*)m->vals + (size_t)i * (size_t)m->val_sz,
             (size_t)m->val_sz);
      ++k;
    }
  }
  out->len = n;
  out->cap = n;
  out->data = buf;
}

void mylang_map_clear(void* mp) {
  MylangMap* m = (MylangMap*)mp;
  if (!m) return;
  if (m->key_kind == MYLANG_KEY_STR && m->states && m->keys) {
    for (int32_t i = 0; i < m->cap; ++i) {
      if (m->states[i] == 1) {
        char* dup = NULL;
        memcpy(&dup, (char*)m->keys + (size_t)i * (size_t)m->key_sz,
               sizeof(char*));
        mylang_free(dup);
      }
    }
  }
  if (m->states && m->cap > 0) memset(m->states, 0, (size_t)m->cap);
  m->len = 0;
  m->used = 0;
}

void mylang_map_free(void* mp) {
  MylangMap* m = (MylangMap*)mp;
  if (!m) return;
  if (m->key_kind == MYLANG_KEY_STR && m->states && m->keys) {
    for (int32_t i = 0; i < m->cap; ++i) {
      if (m->states[i] == 1) {
        char* dup = NULL;
        memcpy(&dup, (char*)m->keys + (size_t)i * (size_t)m->key_sz,
               sizeof(char*));
        mylang_free(dup);
      }
    }
  }
  mylang_free(m->states);
  mylang_free(m->keys);
  mylang_free(m->vals);
  m->states = NULL;
  m->keys = NULL;
  m->vals = NULL;
  m->len = 0;
  m->cap = 0;
  m->used = 0;
  mylang_free(m);
}

#include "mylang_json.c"
#include "mylang_stdlib.c"
#include "mylang_toml.c"
#include "mylang_time.c"
#include "mylang_http.c"
#include "mylang_process.c"
#include "mylang_regex.c"
#include "mylang_crypto.c"
#include "mylang_test.c"
#include "mylang_csv.c"
#include "mylang_webview.c"
#include "mylang_gui.c"
#include "mylang_thread.c"
#include "mylang_soup.c"
#include "mylang_zip.c"
#include "mylang_sqlite.c"
#include "mylang_term.c"
#include "mylang_yaml.c"
#include "mylang_xml.c"
#include "mylang_net.c"
#include "mylang_mime.c"
#include "mylang_mmap.c"