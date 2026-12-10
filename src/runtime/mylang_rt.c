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
#include <windows.h>
#else
#include <dlfcn.h>
#endif

void mylang_ffie_null_abort(const char* ctx) {
  fprintf(stderr, "FFI error: null pointer (%s)\n", ctx ? ctx : "unknown");
  fflush(stderr);
  exit(1);
}

void* mylang_dlopen(const char* path) {
#ifdef _WIN32
  if (!path || path[0] == '\0')
    return (void*)LoadLibraryA("ucrtbase.dll");
  return (void*)LoadLibraryA(path);
#else
  if (!path || path[0] == '\0') return dlopen("libc.so.6", RTLD_NOW);
  return dlopen(path, RTLD_NOW);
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
  if (!name) return (void*)0;
#ifdef _WIN32
  if (!handle) return win_dlsym_fallback(name);
  return win_dlsym_one((HMODULE)handle, name);
#else
  if (!handle) return dlsym(RTLD_DEFAULT, name);
  return dlsym(handle, name);
#endif
}

int mylang_dlclose(void* handle) {
  if (!handle) return 0;
#ifdef _WIN32
  return FreeLibrary((HMODULE)handle) ? 0 : 1;
#else
  return dlclose(handle);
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

static int g_mylang_fs_errno = 0;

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
  FILE* f = fopen(path, "wb");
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

int mylang_fs_append_text(const char* path, const char* text) {
  if (!path || !text) {
    g_mylang_fs_errno = EINVAL;
    return 0;
  }
  errno = 0;
  FILE* f = fopen(path, "ab");
  if (!f) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  size_t len = strlen(text);
  size_t written = len > 0 ? fwrite(text, 1, len, f) : 0;
  int close_rc = fclose(f);
  if (written != len || close_rc != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    return 0;
  }
  g_mylang_fs_errno = 0;
  return 1;
}

void* mylang_fs_read_bytes(const char* path, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!path) {
    g_mylang_fs_errno = EINVAL;
    return NULL;
  }
  errno = 0;
  FILE* f = fopen(path, "rb");
  if (!f) {
    g_mylang_fs_errno = errno ? errno : ENOENT;
    return NULL;
  }
  if (mylang_fseek64(f, 0, SEEK_END) != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    fclose(f);
    return NULL;
  }
  int64_t sz = mylang_ftell64(f);
  if (sz < 0 || mylang_fseek64(f, 0, SEEK_SET) != 0) {
    g_mylang_fs_errno = errno ? errno : EIO;
    fclose(f);
    return NULL;
  }
  size_t n = (size_t)sz;
  char* buf = (char*)malloc(n + 1);
  if (!buf) {
    g_mylang_fs_errno = ENOMEM;
    fclose(f);
    return NULL;
  }
  size_t got = n > 0 ? fread(buf, 1, n, f) : 0;
  fclose(f);
  if (got != n) {
    g_mylang_fs_errno = errno ? errno : EIO;
    free(buf);
    return NULL;
  }
  buf[n] = '\0';
  if (out_len) *out_len = n;
  g_mylang_fs_errno = 0;
  return buf;
}

void* mylang_fs_read_text(const char* path) {
  return mylang_fs_read_bytes(path, NULL);
}

int mylang_fs_exists(const char* path) {
  if (!path) return 0;
  FILE* f = fopen(path, "rb");
  if (!f) return 0;
  fclose(f);
  return 1;
}

int mylang_fs_remove(const char* path) {
  if (!path) return 0;
  return remove(path) == 0 ? 1 : 0;
}

size_t mylang_fs_file_size(const char* path) {
  if (!path) return 0;
  FILE* f = fopen(path, "rb");
  if (!f) return 0;
  if (mylang_fseek64(f, 0, SEEK_END) != 0) {
    fclose(f);
    return 0;
  }
  int64_t sz = mylang_ftell64(f);
  fclose(f);
  return sz > 0 ? (size_t)sz : 0;
}

void* mylang_fs_open(const char* path, const char* mode) {
  if (!path || !mode) {
    g_mylang_fs_errno = EINVAL;
    return NULL;
  }
  errno = 0;
  FILE* f = fopen(path, mode);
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

int mylang_fs_seek(void* f, size_t off, int whence) {
  if (!f) return -1;
  return mylang_fseek64((FILE*)f, (int64_t)off, whence);
}

size_t mylang_fs_tell(void* f) {
  if (!f) return 0;
  int64_t pos = mylang_ftell64((FILE*)f);
  return pos > 0 ? (size_t)pos : 0;
}

int mylang_fs_flush(void* f) {
  if (!f) return -1;
  return fflush((FILE*)f);
}