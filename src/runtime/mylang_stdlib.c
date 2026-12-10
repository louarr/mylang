/* Portable OS and string stdlib helpers for mylang (included by mylang_rt.c). */

#include <ctype.h>
#include <limits.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <time.h>
#include <unistd.h>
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
      out = (char*)realloc(out, cap);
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
