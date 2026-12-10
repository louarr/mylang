#include <stdio.h>
#include <stdlib.h>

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