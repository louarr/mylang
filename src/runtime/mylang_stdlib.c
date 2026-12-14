/* Portable OS and string stdlib helpers for mylang (included by mylang_rt.c). */

#include <ctype.h>
#include <limits.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <process.h>
#else
#include <dirent.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

static int32_t g_mylang_argc = 0;
static char** g_mylang_argv = NULL;

void mylang_init_args(int32_t argc, char** argv) {
  g_mylang_argc = argc;
  g_mylang_argv = argv;
}

int32_t mylang_os_argc(void) { return g_mylang_argc; }

const char* mylang_os_argv(int32_t i) {
  if (!g_mylang_argv || i < 0 || i >= g_mylang_argc) return "";
  return g_mylang_argv[i] ? g_mylang_argv[i] : "";
}

const char* mylang_os_env(const char* name) {
  if (!name || !name[0]) return NULL;
  return getenv(name);
}

char* mylang_os_cwd(void) {
  size_t cap = 256;
  for (;;) {
    char* buf = (char*)mylang_alloc(cap);
    if (!buf) return NULL;
#ifdef _WIN32
    if (_getcwd(buf, (int)cap) != NULL) return buf;
#else
    if (getcwd(buf, cap) != NULL) return buf;
#endif
    mylang_free(buf);
    if (errno != ERANGE || cap > (size_t)65536) return NULL;
    cap = (cap * 1618 + 999) / 1000;
  }
}

void mylang_os_exit(int32_t code) { exit((int)code); }

int64_t mylang_os_clock_ms(void) {
#ifdef _WIN32
  return (int64_t)GetTickCount64();
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
#endif
}

const char* mylang_os_platform(void) {
#ifdef _WIN32
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#elif defined(__linux__)
  return "linux";
#else
  return "unix";
#endif
}

char* mylang_os_read_line(void) {
  size_t cap = 64;
  size_t len = 0;
  char* buf = (char*)mylang_alloc(cap);
  if (!buf) return NULL;
  int ch = 0;
  int got_any = 0;
  while ((ch = fgetc(stdin)) != EOF) {
    got_any = 1;
    if (ch == '\n') break;
    if (len + 2 > cap) {
      size_t ncap = (cap * 1618 + 999) / 1000;
      if (ncap <= cap) ncap = cap + 16;
      char* nb = (char*)mylang_realloc(buf, ncap);
      if (!nb) {
        mylang_free(buf);
        return NULL;
      }
      buf = nb;
      cap = ncap;
    }
    buf[len++] = (char)ch;
  }
  if (!got_any) {
    mylang_free(buf);
    return NULL;
  }
  if (len > 0 && buf[len - 1] == '\r') --len;
  buf[len] = '\0';
  return buf;
}

/* ---- String stdlib helpers ---- */

char* mylang_str_trim(const char* s) {
  if (!s) s = "";
  const char* a = s;
  while (*a && isspace((unsigned char)*a)) ++a;
  size_t n = strlen(a);
  while (n > 0 && isspace((unsigned char)a[n - 1])) --n;
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, a, n);
  out[n] = '\0';
  return out;
}

int32_t mylang_str_starts_with(const char* s, const char* prefix) {
  if (!s || !prefix) return 0;
  size_t sn = strlen(s), pn = strlen(prefix);
  if (pn > sn) return 0;
  return memcmp(s, prefix, pn) == 0 ? 1 : 0;
}

int32_t mylang_str_ends_with(const char* s, const char* suffix) {
  if (!s || !suffix) return 0;
  size_t sn = strlen(s), xn = strlen(suffix);
  if (xn > sn) return 0;
  return memcmp(s + (sn - xn), suffix, xn) == 0 ? 1 : 0;
}

int32_t mylang_str_find(const char* s, const char* sub) {
  if (!s || !sub) return -1;
  if (!sub[0]) return 0;
  const char* p = strstr(s, sub);
  if (!p) return -1;
  return (int32_t)(p - s);
}

int32_t mylang_str_contains(const char* s, const char* sub) {
  return mylang_str_find(s, sub) >= 0 ? 1 : 0;
}

char* mylang_str_replace(const char* s, const char* old_s, const char* new_s) {
  if (!s) s = "";
  if (!old_s) old_s = "";
  if (!new_s) new_s = "";
  size_t slen = strlen(s);
  size_t olen = strlen(old_s);
  size_t nlen = strlen(new_s);
  if (olen == 0) {
    char* cp = (char*)mylang_alloc(slen + 1);
    if (!cp) exit(1);
    memcpy(cp, s, slen + 1);
    return cp;
  }
  size_t cap = slen + 16;
  size_t len = 0;
  char* out = (char*)mylang_alloc(cap);
  if (!out) exit(1);
  const char* cur = s;
  while (*cur) {
    const char* hit = strstr(cur, old_s);
    if (!hit) {
      size_t rem = strlen(cur);
      if (len + rem + 1 > cap) {
        while (len + rem + 1 > cap) cap = (cap * 1618 + 999) / 1000;
        out = (char*)mylang_realloc(out, cap);
        if (!out) exit(1);
      }
      memcpy(out + len, cur, rem);
      len += rem;
      break;
    }
    size_t chunk = (size_t)(hit - cur);
    if (len + chunk + nlen + 1 > cap) {
      while (len + chunk + nlen + 1 > cap) cap = (cap * 1618 + 999) / 1000;
      out = (char*)mylang_realloc(out, cap);
      if (!out) exit(1);
    }
    if (chunk > 0) {
      memcpy(out + len, cur, chunk);
      len += chunk;
    }
    if (nlen > 0) {
      memcpy(out + len, new_s, nlen);
      len += nlen;
    }
    cur = hit + olen;
  }
  out[len] = '\0';
  return out;
}

char* mylang_str_to_upper(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  for (size_t i = 0; i < n; ++i)
    out[i] = (char)toupper((unsigned char)s[i]);
  out[n] = '\0';
  return out;
}

char* mylang_str_to_lower(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  for (size_t i = 0; i < n; ++i)
    out[i] = (char)tolower((unsigned char)s[i]);
  out[n] = '\0';
  return out;
}

int32_t mylang_str_parse_i64(const char* s, int64_t* out) {
  if (!s || !out) return 0;
  while (*s && isspace((unsigned char)*s)) ++s;
  if (!*s) return 0;
  errno = 0;
  char* endp = NULL;
  long long v = strtoll(s, &endp, 10);
  if (endp == s || errno == ERANGE) return 0;
  while (*endp && isspace((unsigned char)*endp)) ++endp;
  if (*endp != '\0') return 0;
  *out = (int64_t)v;
  return 1;
}

int32_t mylang_str_parse_float(const char* s, double* out) {
  if (!s || !out) return 0;
  while (*s && isspace((unsigned char)*s)) ++s;
  if (!*s) return 0;
  errno = 0;
  char* endp = NULL;
  double v = strtod(s, &endp);
  if (endp == s || errno == ERANGE) return 0;
  while (*endp && isspace((unsigned char)*endp)) ++endp;
  if (*endp != '\0') return 0;
  *out = v;
  return 1;
}

/* ---- Path & directory stdlib helpers ---- */

#ifdef _WIN32
static wchar_t* mylang_path_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) n = 1;
  wchar_t* w = (wchar_t*)mylang_alloc((size_t)n * sizeof(wchar_t));
  if (!w) exit(1);
  if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) w[0] = L'\0';
  return w;
}

static char* mylang_path_wide_to_utf8(const wchar_t* w) {
  if (!w) w = L"";
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  if (n <= 0) n = 1;
  char* out = (char*)mylang_alloc((size_t)n);
  if (!out) exit(1);
  if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL) <= 0)
    out[0] = '\0';
  return out;
}
#endif

const char* mylang_path_sep(void) {
#ifdef _WIN32
  return "\\";
#else
  return "/";
#endif
}

int32_t mylang_path_exists(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  struct __stat64 st;
  int rc = _wstat64(wp, &st);
  mylang_free(wp);
  return rc == 0 ? 1 : 0;
#else
  struct stat st;
  return stat(p, &st) == 0 ? 1 : 0;
#endif
}

int32_t mylang_path_is_file(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  struct __stat64 st;
  int rc = _wstat64(wp, &st);
  mylang_free(wp);
  if (rc != 0) return 0;
  return (st.st_mode & _S_IFREG) != 0 ? 1 : 0;
#else
  struct stat st;
  if (stat(p, &st) != 0) return 0;
  return S_ISREG(st.st_mode) ? 1 : 0;
#endif
}

int32_t mylang_path_is_dir(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  struct __stat64 st;
  int rc = _wstat64(wp, &st);
  mylang_free(wp);
  if (rc != 0) return 0;
  return (st.st_mode & _S_IFDIR) != 0 ? 1 : 0;
#else
  struct stat st;
  if (stat(p, &st) != 0) return 0;
  return S_ISDIR(st.st_mode) ? 1 : 0;
#endif
}

int32_t mylang_path_is_symlink(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  DWORD attr = GetFileAttributesW(wp);
  mylang_free(wp);
  if (attr == INVALID_FILE_ATTRIBUTES) return 0;
  return (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ? 1 : 0;
#else
  struct stat st;
  if (lstat(p, &st) != 0) return 0;
  return S_ISLNK(st.st_mode) ? 1 : 0;
#endif
}

int64_t mylang_path_size(const char* p) {
  if (!p || !p[0]) return -1;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  struct __stat64 st;
  int rc = _wstat64(wp, &st);
  mylang_free(wp);
  if (rc != 0) return -1;
  return (int64_t)st.st_size;
#else
  struct stat st;
  if (stat(p, &st) != 0) return -1;
  return (int64_t)st.st_size;
#endif
}

int64_t mylang_path_mtime_ms(const char* p) {
  if (!p || !p[0]) return -1;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  struct __stat64 st;
  int rc = _wstat64(wp, &st);
  mylang_free(wp);
  if (rc != 0) return -1;
  return (int64_t)st.st_mtime * 1000LL;
#else
  struct stat st;
  if (stat(p, &st) != 0) return -1;
  return (int64_t)st.st_mtime * 1000LL;
#endif
}

int32_t mylang_path_mkdir(const char* p) {
  if (!p || !p[0]) return 0;
  if (mylang_path_is_dir(p)) return 1;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  int rc = _wmkdir(wp);
  mylang_free(wp);
  return rc == 0 ? 1 : (mylang_path_is_dir(p) ? 1 : 0);
#else
  return mkdir(p, 0755) == 0 ? 1 : (mylang_path_is_dir(p) ? 1 : 0);
#endif
}

int32_t mylang_path_rmdir(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  int rc = _wrmdir(wp);
  mylang_free(wp);
  return rc == 0 ? 1 : 0;
#else
  return rmdir(p) == 0 ? 1 : 0;
#endif
}

char* mylang_path_resolve(const char* p) {
  if (!p || !p[0]) {
    char* empty = (char*)mylang_alloc(1);
    empty[0] = '\0';
    return empty;
  }
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  wchar_t* full = _wfullpath(NULL, wp, 0);
  mylang_free(wp);
  if (!full) {
    char* empty = (char*)mylang_alloc(1);
    empty[0] = '\0';
    return empty;
  }
  char* out = mylang_path_wide_to_utf8(full);
  free(full);
  for (char* c = out; *c; ++c) {
    if (*c == '\\') *c = '/';
  }
  return out;
#else
  char* real = realpath(p, NULL);
  if (!real) {
    char* empty = (char*)mylang_alloc(1);
    empty[0] = '\0';
    return empty;
  }
  size_t n = strlen(real);
  char* out = (char*)mylang_alloc(n + 1);
  memcpy(out, real, n + 1);
  free(real);
  return out;
#endif
}

char* mylang_path_home_dir(void) {
#ifdef _WIN32
  const wchar_t* up = _wgetenv(L"USERPROFILE");
  if (up && up[0]) {
    char* out = mylang_path_wide_to_utf8(up);
    for (char* c = out; *c; ++c) {
      if (*c == '\\') *c = '/';
    }
    return out;
  }
  const wchar_t* hm = _wgetenv(L"HOME");
  if (hm && hm[0]) {
    char* out = mylang_path_wide_to_utf8(hm);
    for (char* c = out; *c; ++c) {
      if (*c == '\\') *c = '/';
    }
    return out;
  }
  char* empty = (char*)mylang_alloc(1);
  empty[0] = '\0';
  return empty;
#else
  const char* hm = getenv("HOME");
  if (!hm) hm = "";
  size_t n = strlen(hm);
  char* out = (char*)mylang_alloc(n + 1);
  memcpy(out, hm, n + 1);
  return out;
#endif
}

int32_t mylang_path_rm_all(const char* p) {
  if (!p || !p[0]) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  DWORD attr = GetFileAttributesW(wp);
  if (attr == INVALID_FILE_ATTRIBUTES) {
    mylang_free(wp);
    return 1;
  }
  if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    int ok = (attr & FILE_ATTRIBUTE_DIRECTORY) ? (_wrmdir(wp) == 0)
                                               : (DeleteFileW(wp) != 0);
    mylang_free(wp);
    return ok ? 1 : 0;
  }
  if ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    if (attr & FILE_ATTRIBUTE_READONLY) {
      SetFileAttributesW(wp, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }
    int ok = DeleteFileW(wp) != 0;
    mylang_free(wp);
    return ok ? 1 : 0;
  }
  size_t wlen = wcslen(wp);
  wchar_t* pat = (wchar_t*)mylang_alloc((wlen + 3) * sizeof(wchar_t));
  memcpy(pat, wp, wlen * sizeof(wchar_t));
  if (wlen > 0 && wp[wlen - 1] != L'/' && wp[wlen - 1] != L'\\') {
    pat[wlen] = L'\\';
    pat[wlen + 1] = L'*';
    pat[wlen + 2] = L'\0';
  } else {
    pat[wlen] = L'*';
    pat[wlen + 1] = L'\0';
  }
  WIN32_FIND_DATAW ffd;
  HANDLE h = FindFirstFileW(pat, &ffd);
  mylang_free(pat);
  int32_t ok = 1;
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0)
        continue;
      char* child_name = mylang_path_wide_to_utf8(ffd.cFileName);
      size_t plen = strlen(p);
      size_t clen = strlen(child_name);
      char* full = (char*)mylang_alloc(plen + clen + 2);
      memcpy(full, p, plen);
      full[plen] = '/';
      memcpy(full + plen + 1, child_name, clen + 1);
      mylang_free(child_name);
      if (!mylang_path_rm_all(full)) ok = 0;
      mylang_free(full);
    } while (FindNextFileW(h, &ffd));
    FindClose(h);
  }
  if (_wrmdir(wp) != 0) ok = 0;
  mylang_free(wp);
  return ok;
#else
  struct stat st;
  if (lstat(p, &st) != 0) return 1;
  if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
    return unlink(p) == 0 ? 1 : 0;
  }
  DIR* d = opendir(p);
  if (!d) return 0;
  int32_t ok = 1;
  struct dirent* ent;
  size_t plen = strlen(p);
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
      continue;
    size_t clen = strlen(ent->d_name);
    char* full = (char*)mylang_alloc(plen + clen + 2);
    memcpy(full, p, plen);
    full[plen] = '/';
    memcpy(full + plen + 1, ent->d_name, clen + 1);
    if (!mylang_path_rm_all(full)) ok = 0;
    mylang_free(full);
  }
  closedir(d);
  if (rmdir(p) != 0) ok = 0;
  return ok;
#endif
}

typedef struct {
  char** items;
  int32_t count;
  int32_t cap;
} MylangDirList;

static int mylang_cstr_cmp(const void* a, const void* b) {
  const char* sa = *(const char* const*)a;
  const char* sb = *(const char* const*)b;
  return strcmp(sa, sb);
}

static void mylang_dir_push(MylangDirList* dl, const char* name) {
  if (dl->count >= dl->cap) {
    int32_t ncap = dl->cap == 0 ? 8 : (dl->cap * 1618 + 999) / 1000;
    if (ncap <= dl->cap) ncap = dl->cap + 4;
    char** ni = (char**)mylang_realloc(dl->items, (size_t)ncap * sizeof(char*));
    if (!ni) exit(1);
    dl->items = ni;
    dl->cap = ncap;
  }
  size_t n = strlen(name);
  char* cp = (char*)mylang_alloc(n + 1);
  if (!cp) exit(1);
  memcpy(cp, name, n + 1);
  dl->items[dl->count++] = cp;
}

void* mylang_dir_open(const char* p) {
  if (!p || !p[0]) return NULL;
  MylangDirList* dl = (MylangDirList*)mylang_calloc(1, sizeof(MylangDirList));
  if (!dl) return NULL;
#ifdef _WIN32
  wchar_t* wp = mylang_path_utf8_to_wide(p);
  size_t wlen = wcslen(wp);
  wchar_t* pat = (wchar_t*)mylang_alloc((wlen + 3) * sizeof(wchar_t));
  memcpy(pat, wp, wlen * sizeof(wchar_t));
  mylang_free(wp);
  if (wlen > 0 && pat[wlen - 1] != L'/' && pat[wlen - 1] != L'\\') {
    pat[wlen] = L'\\';
    pat[wlen + 1] = L'*';
    pat[wlen + 2] = L'\0';
  } else {
    pat[wlen] = L'*';
    pat[wlen + 1] = L'\0';
  }
  WIN32_FIND_DATAW ffd;
  HANDLE h = FindFirstFileW(pat, &ffd);
  mylang_free(pat);
  if (h == INVALID_HANDLE_VALUE) {
    mylang_free(dl);
    return NULL;
  }
  do {
    if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0)
      continue;
    char* utf8 = mylang_path_wide_to_utf8(ffd.cFileName);
    mylang_dir_push(dl, utf8);
    mylang_free(utf8);
  } while (FindNextFileW(h, &ffd));
  FindClose(h);
#else
  DIR* d = opendir(p);
  if (!d) {
    mylang_free(dl);
    return NULL;
  }
  struct dirent* ent;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
      continue;
    mylang_dir_push(dl, ent->d_name);
  }
  closedir(d);
#endif
  if (dl->count > 1)
    qsort(dl->items, (size_t)dl->count, sizeof(char*), mylang_cstr_cmp);
  return dl;
}

int32_t mylang_dir_count(void* handle) {
  if (!handle) return 0;
  return ((MylangDirList*)handle)->count;
}

const char* mylang_dir_item(void* handle, int32_t i) {
  if (!handle) return "";
  MylangDirList* dl = (MylangDirList*)handle;
  if (i < 0 || i >= dl->count) return "";
  size_t n = strlen(dl->items[i]);
  char* cp = (char*)mylang_alloc(n + 1);
  if (!cp) exit(1);
  memcpy(cp, dl->items[i], n + 1);
  return cp;
}

void mylang_dir_close(void* handle) {
  if (!handle) return;
  MylangDirList* dl = (MylangDirList*)handle;
  for (int32_t i = 0; i < dl->count; ++i) mylang_free(dl->items[i]);
  mylang_free(dl->items);
  mylang_free(dl);
}

/* ---- Hardened OS & Sys stdlib helpers ---- */

int32_t mylang_os_set_env(const char* name, const char* val) {
  if (!name || !name[0]) return 0;
  if (!val) val = "";
#ifdef _WIN32
  return _putenv_s(name, val) == 0 ? 1 : 0;
#else
  return setenv(name, val, 1) == 0 ? 1 : 0;
#endif
}

int32_t mylang_os_unset_env(const char* name) {
  if (!name || !name[0]) return 0;
#ifdef _WIN32
  return _putenv_s(name, "") == 0 ? 1 : 0;
#else
  return unsetenv(name) == 0 ? 1 : 0;
#endif
}

int32_t mylang_os_chdir(const char* dir) {
  if (!dir || !dir[0]) return 0;
#ifdef _WIN32
  return _chdir(dir) == 0 ? 1 : 0;
#else
  return chdir(dir) == 0 ? 1 : 0;
#endif
}

int32_t mylang_os_pid(void) {
#ifdef _WIN32
  return (int32_t)GetCurrentProcessId();
#else
  return (int32_t)getpid();
#endif
}

void mylang_os_sleep_ms(int32_t ms) {
  if (ms <= 0) return;
#ifdef _WIN32
  Sleep((DWORD)ms);
#else
  struct timespec ts;
  ts.tv_sec = ms / 1000;
  ts.tv_nsec = (long)(ms % 1000) * 1000000L;
  nanosleep(&ts, NULL);
#endif
}

int64_t mylang_os_time_ms(void) {
#ifdef _WIN32
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
  /* Windows FILETIME epoch (1601) -> Unix epoch (1970) in 100ns ticks */
  const uint64_t kEpochDiff = 116444736000000000ULL;
  if (t < kEpochDiff) return 0;
  return (int64_t)((t - kEpochDiff) / 10000ULL);
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
  return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
#endif
}

int32_t mylang_os_cpu_count(void) {
#ifdef _WIN32
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  return si.dwNumberOfProcessors > 0 ? (int32_t)si.dwNumberOfProcessors : 1;
#else
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  return n > 0 ? (int32_t)n : 1;
#endif
}

char* mylang_os_temp_dir(void) {
#ifdef _WIN32
  char buf[MAX_PATH + 2];
  DWORD n = GetTempPathA(MAX_PATH + 1, buf);
  if (n > 0 && n <= MAX_PATH) {
    while (n > 1 && (buf[n - 1] == '\\' || buf[n - 1] == '/')) --n;
    char* out = (char*)mylang_alloc((size_t)n + 1);
    if (!out) exit(1);
    memcpy(out, buf, (size_t)n);
    out[n] = '\0';
    return out;
  }
  const char* fallback = ".";
#else
  const char* fallback = getenv("TMPDIR");
  if (!fallback || !fallback[0]) fallback = "/tmp";
#endif
  size_t flen = strlen(fallback);
  while (flen > 1 && fallback[flen - 1] == '/') --flen;
  char* out = (char*)mylang_alloc(flen + 1);
  if (!out) exit(1);
  memcpy(out, fallback, flen);
  out[flen] = '\0';
  return out;
}

char* mylang_os_home_dir(void) {
#ifdef _WIN32
  const char* h = getenv("USERPROFILE");
  if (h && h[0]) {
    size_t n = strlen(h);
    char* out = (char*)mylang_alloc(n + 1);
    if (!out) exit(1);
    memcpy(out, h, n + 1);
    return out;
  }
  const char* drv = getenv("HOMEDRIVE");
  const char* hp = getenv("HOMEPATH");
  if (drv && hp) {
    size_t n1 = strlen(drv), n2 = strlen(hp);
    char* out = (char*)mylang_alloc(n1 + n2 + 1);
    if (!out) exit(1);
    memcpy(out, drv, n1);
    memcpy(out + n1, hp, n2 + 1);
    return out;
  }
  return NULL;
#else
  const char* h = getenv("HOME");
  if (!h || !h[0]) return NULL;
  size_t n = strlen(h);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, h, n + 1);
  return out;
#endif
}

int32_t mylang_os_exec(const char* cmd) {
  if (!cmd || !cmd[0]) return -1;
  int rc = system(cmd);
  if (rc < 0) return -1;
#ifdef _WIN32
  return (int32_t)rc;
#else
  if (WIFEXITED(rc)) return (int32_t)WEXITSTATUS(rc);
  return -1;
#endif
}

char* mylang_os_exec_capture(const char* cmd, int32_t* out_code) {
  if (out_code) *out_code = -1;
  if (!cmd || !cmd[0]) return NULL;
#ifdef _WIN32
  FILE* fp = _popen(cmd, "r");
#else
  FILE* fp = popen(cmd, "r");
#endif
  if (!fp) return NULL;
  size_t cap = 256;
  size_t len = 0;
  char* buf = (char*)mylang_alloc(cap);
  if (!buf) exit(1);
  char chunk[512];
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
#ifdef _WIN32
  int rc = _pclose(fp);
  if (out_code) *out_code = (int32_t)rc;
#else
  int rc = pclose(fp);
  if (out_code) {
    if (rc >= 0 && WIFEXITED(rc))
      *out_code = (int32_t)WEXITSTATUS(rc);
    else
      *out_code = -1;
  }
#endif
  return buf;
}

const char* mylang_sys_arch(void) {
#if defined(__x86_64__) || defined(_M_X64)
  return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
  return "arm64";
#elif defined(__i386__) || defined(_M_IX86)
  return "x86";
#elif defined(__arm__) || defined(_M_ARM)
  return "arm";
#else
  return "unknown";
#endif
}

int32_t mylang_sys_pointer_size(void) { return (int32_t)sizeof(void*); }

const char* mylang_sys_endian(void) {
  uint16_t x = 1;
  return (*(const uint8_t*)&x) == 1 ? "little" : "big";
}

char* mylang_sys_executable(void) {
#ifdef _WIN32
  char buf[MAX_PATH + 2];
  DWORD n = GetModuleFileNameA(NULL, buf, MAX_PATH + 1);
  if (n > 0 && n <= MAX_PATH) {
    char* out = (char*)mylang_alloc((size_t)n + 1);
    if (!out) exit(1);
    memcpy(out, buf, (size_t)n);
    out[n] = '\0';
    return out;
  }
#elif defined(__APPLE__)
  uint32_t sz = 0;
  _NSGetExecutablePath(NULL, &sz);
  if (sz > 0) {
    char* out = (char*)mylang_alloc((size_t)sz + 1);
    if (!out) exit(1);
    if (_NSGetExecutablePath(out, &sz) == 0) {
      out[sz] = '\0';
      return out;
    }
    mylang_free(out);
  }
#else
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n > 0) {
    char* out = (char*)mylang_alloc((size_t)n + 1);
    if (!out) exit(1);
    memcpy(out, buf, (size_t)n);
    out[n] = '\0';
    return out;
  }
#endif
  const char* fb = mylang_os_argv(0);
  size_t flen = strlen(fb);
  char* out = (char*)mylang_alloc(flen + 1);
  if (!out) exit(1);
  memcpy(out, fb, flen + 1);
  return out;
}

void mylang_sys_write(const char* s) {
  if (!s) return;
  fputs(s, stdout);
}

void mylang_sys_writeln(const char* s) {
  if (!s) s = "";
  fputs(s, stdout);
  fputc('\n', stdout);
}

void mylang_sys_ewrite(const char* s) {
  if (!s) return;
  fputs(s, stderr);
}

void mylang_sys_eprint(const char* s) {
  if (!s) s = "";
  fputs(s, stderr);
  fputc('\n', stderr);
}

void mylang_sys_flush(void) {
  fflush(stdout);
  fflush(stderr);
}

int32_t mylang_sys_isatty_stdout(void) {
#ifdef _WIN32
  return _isatty(_fileno(stdout)) ? 1 : 0;
#else
  return isatty(fileno(stdout)) ? 1 : 0;
#endif
}

int32_t mylang_sys_isatty_stdin(void) {
#ifdef _WIN32
  return _isatty(_fileno(stdin)) ? 1 : 0;
#else
  return isatty(fileno(stdin)) ? 1 : 0;
#endif
}

char* mylang_sys_read_all_stdin(void) {
  size_t cap = 256;
  size_t len = 0;
  char* buf = (char*)mylang_alloc(cap);
  if (!buf) exit(1);
  char chunk[512];
  for (;;) {
    size_t got = fread(chunk, 1, sizeof(chunk), stdin);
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

void mylang_sys_panic(const char* msg) {
  fprintf(stderr, "panic: %s\n", msg ? msg : "");
  fflush(stderr);
  exit(1);
}
