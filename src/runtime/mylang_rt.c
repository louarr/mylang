#ifndef _WIN32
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
#else
#include <dlfcn.h>
#endif

#include "mylang_mem.c"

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
#include "mylang_gui.c"
#include "mylang_thread.c"
#include "mylang_soup.c"