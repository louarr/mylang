/* YAML 1.2 Core Schema parser, DOM, dotted-path lookup, JSON interop, and serializer (included by mylang_rt.c). */

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
  MYLANG_YAML_NULL = 0,
  MYLANG_YAML_BOOL = 1,
  MYLANG_YAML_INT = 2,
  MYLANG_YAML_FLOAT = 3,
  MYLANG_YAML_STRING = 4,
  MYLANG_YAML_ARRAY = 5,
  MYLANG_YAML_MAP = 6
};

typedef struct MylangYamlVal MylangYamlVal;

typedef struct {
  char* key;
  MylangYamlVal* val;
} MylangYamlEntry;

struct MylangYamlVal {
  int32_t kind;
  int32_t bool_v;
  int64_t int_v;
  double float_v;
  char* str_v;
  MylangYamlVal** items;
  int32_t arr_len;
  int32_t arr_cap;
  MylangYamlEntry* entries;
  int32_t map_len;
  int32_t map_cap;
};

static char g_yaml_err[256] = {0};

static void yaml_set_err(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_yaml_err, sizeof(g_yaml_err), fmt, ap);
  va_end(ap);
}

const char* mylang_yaml_last_error(void) { return g_yaml_err; }

static char* yaml_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* yaml_strdup(const char* s) {
  if (!s) return yaml_strdup_n("", 0);
  return yaml_strdup_n(s, strlen(s));
}

static MylangYamlVal* yaml_new(int32_t kind) {
  MylangYamlVal* v = (MylangYamlVal*)mylang_alloc(sizeof(MylangYamlVal));
  if (!v) exit(1);
  memset(v, 0, sizeof(MylangYamlVal));
  v->kind = kind;
  return v;
}

void mylang_yaml_free(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return;
  if (v->str_v) mylang_free(v->str_v);
  if (v->items) {
    for (int32_t i = 0; i < v->arr_len; ++i) mylang_yaml_free(v->items[i]);
    mylang_free(v->items);
  }
  if (v->entries) {
    for (int32_t i = 0; i < v->map_len; ++i) {
      mylang_free(v->entries[i].key);
      mylang_yaml_free(v->entries[i].val);
    }
    mylang_free(v->entries);
  }
  mylang_free(v);
}

void* mylang_yaml_null(void) { return yaml_new(MYLANG_YAML_NULL); }

void* mylang_yaml_bool(int32_t b) {
  MylangYamlVal* v = yaml_new(MYLANG_YAML_BOOL);
  v->bool_v = b ? 1 : 0;
  return v;
}

void* mylang_yaml_int(int64_t n) {
  MylangYamlVal* v = yaml_new(MYLANG_YAML_INT);
  v->int_v = n;
  return v;
}

void* mylang_yaml_float(double f) {
  MylangYamlVal* v = yaml_new(MYLANG_YAML_FLOAT);
  v->float_v = f;
  return v;
}

void* mylang_yaml_str(const char* s) {
  MylangYamlVal* v = yaml_new(MYLANG_YAML_STRING);
  v->str_v = yaml_strdup(s ? s : "");
  return v;
}

void* mylang_yaml_array(void) { return yaml_new(MYLANG_YAML_ARRAY); }
void* mylang_yaml_map(void) { return yaml_new(MYLANG_YAML_MAP); }

void mylang_yaml_array_push(void* arrp, void* valp) {
  MylangYamlVal* a = (MylangYamlVal*)arrp;
  if (!a || a->kind != MYLANG_YAML_ARRAY) return;
  if (!valp) valp = mylang_yaml_null();
  if (a->arr_len >= a->arr_cap) {
    int32_t ncap = a->arr_cap ? a->arr_cap * 2 : 8;
    MylangYamlVal** nitems = (MylangYamlVal**)mylang_alloc((size_t)ncap * sizeof(MylangYamlVal*));
    if (!nitems) exit(1);
    if (a->items) {
      memcpy(nitems, a->items, (size_t)a->arr_len * sizeof(MylangYamlVal*));
      mylang_free(a->items);
    }
    a->items = nitems;
    a->arr_cap = ncap;
  }
  a->items[a->arr_len++] = (MylangYamlVal*)valp;
}

void mylang_yaml_map_set(void* mapp, const char* key, void* valp) {
  MylangYamlVal* m = (MylangYamlVal*)mapp;
  if (!m || m->kind != MYLANG_YAML_MAP || !key) return;
  if (!valp) valp = mylang_yaml_null();
  for (int32_t i = 0; i < m->map_len; ++i) {
    if (strcmp(m->entries[i].key, key) == 0) {
      mylang_yaml_free(m->entries[i].val);
      m->entries[i].val = (MylangYamlVal*)valp;
      return;
    }
  }
  if (m->map_len >= m->map_cap) {
    int32_t ncap = m->map_cap ? m->map_cap * 2 : 8;
    MylangYamlEntry* ne = (MylangYamlEntry*)mylang_alloc((size_t)ncap * sizeof(MylangYamlEntry));
    if (!ne) exit(1);
    if (m->entries) {
      memcpy(ne, m->entries, (size_t)m->map_len * sizeof(MylangYamlEntry));
      mylang_free(m->entries);
    }
    m->entries = ne;
    m->map_cap = ncap;
  }
  m->entries[m->map_len].key = yaml_strdup(key);
  m->entries[m->map_len].val = (MylangYamlVal*)valp;
  m->map_len++;
}

int32_t mylang_yaml_map_remove(void* mapp, const char* key) {
  MylangYamlVal* m = (MylangYamlVal*)mapp;
  if (!m || m->kind != MYLANG_YAML_MAP || !key) return 0;
  for (int32_t i = 0; i < m->map_len; ++i) {
    if (strcmp(m->entries[i].key, key) == 0) {
      mylang_free(m->entries[i].key);
      mylang_yaml_free(m->entries[i].val);
      for (int32_t j = i + 1; j < m->map_len; ++j) m->entries[j - 1] = m->entries[j];
      m->map_len--;
      return 1;
    }
  }
  return 0;
}

int32_t mylang_yaml_array_set(void* arrp, int32_t idx, void* valp) {
  MylangYamlVal* a = (MylangYamlVal*)arrp;
  if (!a || a->kind != MYLANG_YAML_ARRAY || idx < 0 || idx >= a->arr_len) return 0;
  if (!valp) valp = mylang_yaml_null();
  mylang_yaml_free(a->items[idx]);
  a->items[idx] = (MylangYamlVal*)valp;
  return 1;
}

int32_t mylang_yaml_array_remove(void* arrp, int32_t idx) {
  MylangYamlVal* a = (MylangYamlVal*)arrp;
  if (!a || a->kind != MYLANG_YAML_ARRAY || idx < 0 || idx >= a->arr_len) return 0;
  mylang_yaml_free(a->items[idx]);
  for (int32_t j = idx + 1; j < a->arr_len; ++j) a->items[j - 1] = a->items[j];
  a->arr_len--;
  return 1;
}

void mylang_yaml_clear(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return;
  if (v->kind == MYLANG_YAML_ARRAY) {
    for (int32_t i = 0; i < v->arr_len; ++i) mylang_yaml_free(v->items[i]);
    v->arr_len = 0;
  } else if (v->kind == MYLANG_YAML_MAP) {
    for (int32_t i = 0; i < v->map_len; ++i) {
      mylang_free(v->entries[i].key);
      mylang_yaml_free(v->entries[i].val);
    }
    v->map_len = 0;
  }
}

void* mylang_yaml_clone(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return NULL;
  switch (v->kind) {
    case MYLANG_YAML_NULL: return mylang_yaml_null();
    case MYLANG_YAML_BOOL: return mylang_yaml_bool(v->bool_v);
    case MYLANG_YAML_INT: return mylang_yaml_int(v->int_v);
    case MYLANG_YAML_FLOAT: return mylang_yaml_float(v->float_v);
    case MYLANG_YAML_STRING: return mylang_yaml_str(v->str_v ? v->str_v : "");
    case MYLANG_YAML_ARRAY: {
      void* out = mylang_yaml_array();
      for (int32_t i = 0; i < v->arr_len; ++i) {
        mylang_yaml_array_push(out, mylang_yaml_clone(v->items[i]));
      }
      return out;
    }
    case MYLANG_YAML_MAP: {
      void* out = mylang_yaml_map();
      for (int32_t i = 0; i < v->map_len; ++i) {
        mylang_yaml_map_set(out, v->entries[i].key, mylang_yaml_clone(v->entries[i].val));
      }
      return out;
    }
    default: return mylang_yaml_null();
  }
}

void mylang_yaml_map_merge(void* dstp, void* srcp) {
  MylangYamlVal* dst = (MylangYamlVal*)dstp;
  MylangYamlVal* src = (MylangYamlVal*)srcp;
  if (!dst || !src || dst->kind != MYLANG_YAML_MAP || src->kind != MYLANG_YAML_MAP) return;
  for (int32_t i = 0; i < src->map_len; ++i) {
    mylang_yaml_map_set(dst, src->entries[i].key, mylang_yaml_clone(src->entries[i].val));
  }
}

int32_t mylang_yaml_kind(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  return v ? v->kind : MYLANG_YAML_NULL;
}

int32_t mylang_yaml_as_bool(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  return (v && v->kind == MYLANG_YAML_BOOL) ? v->bool_v : 0;
}

int64_t mylang_yaml_as_i64(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return 0;
  if (v->kind == MYLANG_YAML_INT) return v->int_v;
  if (v->kind == MYLANG_YAML_FLOAT) return (int64_t)v->float_v;
  return 0;
}

int32_t mylang_yaml_as_int(void* vp) { return (int32_t)mylang_yaml_as_i64(vp); }

double mylang_yaml_as_float(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return 0.0;
  if (v->kind == MYLANG_YAML_FLOAT) return v->float_v;
  if (v->kind == MYLANG_YAML_INT) return (double)v->int_v;
  return 0.0;
}

const char* mylang_yaml_as_str(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  return (v && v->kind == MYLANG_YAML_STRING && v->str_v) ? v->str_v : "";
}

int32_t mylang_yaml_len(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return 0;
  if (v->kind == MYLANG_YAML_ARRAY) return v->arr_len;
  if (v->kind == MYLANG_YAML_MAP) return v->map_len;
  if (v->kind == MYLANG_YAML_STRING && v->str_v) return (int32_t)strlen(v->str_v);
  return 0;
}

void* mylang_yaml_at(void* vp, int32_t idx) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v || v->kind != MYLANG_YAML_ARRAY || idx < 0 || idx >= v->arr_len) return NULL;
  return v->items[idx];
}

void* mylang_yaml_get(void* vp, const char* key) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v || v->kind != MYLANG_YAML_MAP || !key) return NULL;
  for (int32_t i = 0; i < v->map_len; ++i) {
    if (strcmp(v->entries[i].key, key) == 0) return v->entries[i].val;
  }
  return NULL;
}

int32_t mylang_yaml_has(void* vp, const char* key) {
  return mylang_yaml_get(vp, key) != NULL ? 1 : 0;
}

const char* mylang_yaml_key_at(void* vp, int32_t idx) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v || v->kind != MYLANG_YAML_MAP || idx < 0 || idx >= v->map_len) return "";
  return v->entries[idx].key;
}

int32_t mylang_yaml_equals(void* ap, void* bp) {
  MylangYamlVal* a = (MylangYamlVal*)ap;
  MylangYamlVal* b = (MylangYamlVal*)bp;
  if (a == b) return 1;
  if (!a || !b || a->kind != b->kind) return 0;
  switch (a->kind) {
    case MYLANG_YAML_NULL: return 1;
    case MYLANG_YAML_BOOL: return a->bool_v == b->bool_v ? 1 : 0;
    case MYLANG_YAML_INT: return a->int_v == b->int_v ? 1 : 0;
    case MYLANG_YAML_FLOAT: return a->float_v == b->float_v ? 1 : 0;
    case MYLANG_YAML_STRING:
      return strcmp(a->str_v ? a->str_v : "", b->str_v ? b->str_v : "") == 0 ? 1 : 0;
    case MYLANG_YAML_ARRAY:
      if (a->arr_len != b->arr_len) return 0;
      for (int32_t i = 0; i < a->arr_len; ++i) {
        if (!mylang_yaml_equals(a->items[i], b->items[i])) return 0;
      }
      return 1;
    case MYLANG_YAML_MAP:
      if (a->map_len != b->map_len) return 0;
      for (int32_t i = 0; i < a->map_len; ++i) {
        void* bv = mylang_yaml_get(b, a->entries[i].key);
        if (!bv || !mylang_yaml_equals(a->entries[i].val, bv)) return 0;
      }
      return 1;
    default: return 0;
  }
}

void* mylang_yaml_get_path(void* vp, const char* path) {
  MylangYamlVal* cur = (MylangYamlVal*)vp;
  if (!cur || !path || !path[0]) return cur;
  const char* p = path;
  while (*p && cur) {
    const char* dot = strchr(p, '.');
    size_t seg_len = dot ? (size_t)(dot - p) : strlen(p);
    if (cur->kind == MYLANG_YAML_MAP) {
      char* seg = yaml_strdup_n(p, seg_len);
      cur = (MylangYamlVal*)mylang_yaml_get(cur, seg);
      mylang_free(seg);
    } else if (cur->kind == MYLANG_YAML_ARRAY) {
      if (seg_len == 0) return NULL;
      int32_t idx = 0;
      for (size_t i = 0; i < seg_len; ++i) {
        if (p[i] < '0' || p[i] > '9') return NULL;
        idx = idx * 10 + (int32_t)(p[i] - '0');
      }
      cur = (MylangYamlVal*)mylang_yaml_at(cur, idx);
    } else {
      return NULL;
    }
    if (!dot) break;
    p = dot + 1;
  }
  return cur;
}

/* ---- Dynamic string buffer ---- */

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} YamlBuf;

static void ybuf_init(YamlBuf* b, size_t cap) {
  b->cap = cap < 32 ? 32 : cap;
  b->len = 0;
  b->data = (char*)mylang_alloc(b->cap);
  if (!b->data) exit(1);
  b->data[0] = '\0';
}

static void ybuf_reserve(YamlBuf* b, size_t extra) {
  if (b->len + extra + 1 <= b->cap) return;
  size_t ncap = b->cap * 2;
  while (ncap < b->len + extra + 1) ncap *= 2;
  char* nd = (char*)mylang_alloc(ncap);
  if (!nd) exit(1);
  if (b->len > 0) memcpy(nd, b->data, b->len);
  nd[b->len] = '\0';
  mylang_free(b->data);
  b->data = nd;
  b->cap = ncap;
}

static void ybuf_putc(YamlBuf* b, char c) {
  ybuf_reserve(b, 1);
  b->data[b->len++] = c;
  b->data[b->len] = '\0';
}

static void ybuf_putn(YamlBuf* b, const char* s, size_t n) {
  if (n == 0) return;
  ybuf_reserve(b, n);
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void ybuf_puts(YamlBuf* b, const char* s) {
  if (!s) return;
  ybuf_putn(b, s, strlen(s));
}

static void ybuf_put_utf8(YamlBuf* b, uint32_t cp) {
  if (cp < 0x80) {
    ybuf_putc(b, (char)cp);
  } else if (cp < 0x800) {
    ybuf_putc(b, (char)(0xC0 | (cp >> 6)));
    ybuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    ybuf_putc(b, (char)(0xE0 | (cp >> 12)));
    ybuf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    ybuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    ybuf_putc(b, (char)(0xF0 | (cp >> 18)));
    ybuf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
    ybuf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    ybuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  }
}

static void ybuf_free(YamlBuf* b) {
  if (b->data) mylang_free(b->data);
  b->data = NULL;
  b->len = 0;
  b->cap = 0;
}

/* ---- Line-oriented YAML 1.2 Parser ---- */

typedef struct {
  const char* text; /* pointer into normalized line buffer (no \r\n) */
  size_t len;
  int32_t indent;   /* leading spaces (-1 if blank/comment-only) */
  int32_t lineno;   /* 1-based */
} YamlLine;

typedef struct {
  char* name;
  MylangYamlVal* val; /* owned clone */
} YamlAnchor;

typedef struct {
  char* raw;
  YamlLine* lines;
  int32_t line_count;
  int32_t cur;
  YamlAnchor* anchors;
  int32_t anchor_len;
  int32_t anchor_cap;
  int32_t error;
} YamlParser;

static void yp_anchor_set(YamlParser* p, const char* name, MylangYamlVal* val) {
  if (!name || !name[0] || !val) return;
  for (int32_t i = 0; i < p->anchor_len; ++i) {
    if (strcmp(p->anchors[i].name, name) == 0) {
      mylang_yaml_free(p->anchors[i].val);
      p->anchors[i].val = (MylangYamlVal*)mylang_yaml_clone(val);
      return;
    }
  }
  if (p->anchor_len >= p->anchor_cap) {
    int32_t ncap = p->anchor_cap ? p->anchor_cap * 2 : 8;
    YamlAnchor* na = (YamlAnchor*)mylang_alloc((size_t)ncap * sizeof(YamlAnchor));
    if (!na) exit(1);
    if (p->anchors) {
      memcpy(na, p->anchors, (size_t)p->anchor_len * sizeof(YamlAnchor));
      mylang_free(p->anchors);
    }
    p->anchors = na;
    p->anchor_cap = ncap;
  }
  p->anchors[p->anchor_len].name = yaml_strdup(name);
  p->anchors[p->anchor_len].val = (MylangYamlVal*)mylang_yaml_clone(val);
  p->anchor_len++;
}

static MylangYamlVal* yp_anchor_get(YamlParser* p, const char* name) {
  if (!name || !name[0]) return NULL;
  for (int32_t i = 0; i < p->anchor_len; ++i) {
    if (strcmp(p->anchors[i].name, name) == 0) {
      return (MylangYamlVal*)mylang_yaml_clone(p->anchors[i].val);
    }
  }
  return NULL;
}

static void yp_clear_anchors(YamlParser* p) {
  for (int32_t i = 0; i < p->anchor_len; ++i) {
    mylang_free(p->anchors[i].name);
    mylang_yaml_free(p->anchors[i].val);
  }
  p->anchor_len = 0;
}

static void yp_init(YamlParser* p, const char* src) {
  memset(p, 0, sizeof(*p));
  if (!src) src = "";
  size_t slen = strlen(src);
  /* Skip UTF-8 BOM if present */
  if (slen >= 3 && (unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
    src += 3;
    slen -= 3;
  }
  /* Normalize CRLF / CR to LF */
  p->raw = (char*)mylang_alloc(slen + 1);
  if (!p->raw) exit(1);
  size_t out_n = 0;
  for (size_t i = 0; i < slen; ++i) {
    if (src[i] == '\r') {
      if (i + 1 < slen && src[i + 1] == '\n') i++;
      p->raw[out_n++] = '\n';
    } else {
      p->raw[out_n++] = src[i];
    }
  }
  p->raw[out_n] = '\0';

  int32_t cap = 64;
  p->lines = (YamlLine*)mylang_alloc((size_t)cap * sizeof(YamlLine));
  if (!p->lines) exit(1);

  size_t pos = 0;
  int32_t lno = 1;
  while (pos <= out_n) {
    size_t start = pos;
    while (pos < out_n && p->raw[pos] != '\n') pos++;
    size_t len = pos - start;
    if (pos == out_n && len == 0 && lno > 1) break;
    if (p->line_count >= cap) {
      cap *= 2;
      YamlLine* nl = (YamlLine*)mylang_alloc((size_t)cap * sizeof(YamlLine));
      if (!nl) exit(1);
      memcpy(nl, p->lines, (size_t)p->line_count * sizeof(YamlLine));
      mylang_free(p->lines);
      p->lines = nl;
    }
    const char* lt = p->raw + start;
    size_t k = 0;
    while (k < len && lt[k] == ' ') k++;
    int32_t indent = -1;
    if (k < len && lt[k] != '#') {
      indent = (int32_t)k;
    }
    p->lines[p->line_count].text = lt;
    p->lines[p->line_count].len = len;
    p->lines[p->line_count].indent = indent;
    p->lines[p->line_count].lineno = lno++;
    p->line_count++;
    if (pos >= out_n) break;
    pos++; /* skip '\n' */
  }
}

static void yp_free(YamlParser* p) {
  yp_clear_anchors(p);
  if (p->anchors) mylang_free(p->anchors);
  if (p->lines) mylang_free(p->lines);
  if (p->raw) mylang_free(p->raw);
}

static int yaml_is_doc_start(const YamlLine* ln) {
  if (ln->indent != 0 || ln->len < 3) return 0;
  if (memcmp(ln->text, "---", 3) != 0) return 0;
  return ln->len == 3 || ln->text[3] == ' ' || ln->text[3] == '\t' || ln->text[3] == '#';
}

static int yaml_is_doc_end(const YamlLine* ln) {
  if (ln->indent != 0 || ln->len < 3) return 0;
  if (memcmp(ln->text, "...", 3) != 0) return 0;
  return ln->len == 3 || ln->text[3] == ' ' || ln->text[3] == '\t' || ln->text[3] == '#';
}

static void yp_skip_blank(YamlParser* p) {
  while (p->cur < p->line_count && p->lines[p->cur].indent < 0) p->cur++;
}

/* Strip trailing inline comment (outside quotes) and trailing spaces/tabs. */
static size_t yaml_strip_comment(const char* s, size_t n) {
  int in_sq = 0, in_dq = 0;
  size_t end = n;
  for (size_t i = 0; i < n; ++i) {
    char c = s[i];
    if (in_dq) {
      if (c == '\\' && i + 1 < n) { i++; continue; }
      if (c == '"') in_dq = 0;
    } else if (in_sq) {
      if (c == '\'' && i + 1 < n && s[i + 1] == '\'') { i++; continue; }
      if (c == '\'') in_sq = 0;
    } else {
      if (c == '"') in_dq = 1;
      else if (c == '\'') in_sq = 1;
      else if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) {
        end = i;
        break;
      }
    }
  }
  while (end > 0 && (s[end - 1] == ' ' || s[end - 1] == '\t')) end--;
  return end;
}

static int yaml_hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

static char* yaml_parse_dq(const char* s, size_t n, size_t* out_pos, int32_t lineno, int32_t* err) {
  YamlBuf b;
  ybuf_init(&b, 32);
  size_t i = 1; /* skip opening '"' */
  while (i < n) {
    char c = s[i++];
    if (c == '"') {
      *out_pos = i;
      return b.data;
    }
    if (c == '\\') {
      if (i >= n) {
        ybuf_free(&b);
        yaml_set_err("line %d: unterminated escape in double-quoted string", lineno);
        *err = 1;
        return NULL;
      }
      char e = s[i++];
      switch (e) {
        case '"': ybuf_putc(&b, '"'); break;
        case '\\': ybuf_putc(&b, '\\'); break;
        case '/': ybuf_putc(&b, '/'); break;
        case 'n': ybuf_putc(&b, '\n'); break;
        case 'r': ybuf_putc(&b, '\r'); break;
        case 't': ybuf_putc(&b, '\t'); break;
        case 'b': ybuf_putc(&b, '\b'); break;
        case 'f': ybuf_putc(&b, '\f'); break;
        case '0': ybuf_putc(&b, '\0'); break;
        case 'a': ybuf_putc(&b, '\a'); break;
        case 'v': ybuf_putc(&b, '\v'); break;
        case 'e': ybuf_putc(&b, '\x1B'); break;
        case ' ': ybuf_putc(&b, ' '); break;
        case 'x':
        case 'u':
        case 'U': {
          int digits = (e == 'x') ? 2 : (e == 'u' ? 4 : 8);
          if (i + (size_t)digits > n) {
            ybuf_free(&b);
            yaml_set_err("line %d: truncated \\%c escape", lineno, e);
            *err = 1;
            return NULL;
          }
          uint32_t cp = 0;
          for (int d = 0; d < digits; ++d) {
            int hv = yaml_hex_val(s[i++]);
            if (hv < 0) {
              ybuf_free(&b);
              yaml_set_err("line %d: invalid hex in \\%c escape", lineno, e);
              *err = 1;
              return NULL;
            }
            cp = (cp << 4) | (uint32_t)hv;
          }
          ybuf_put_utf8(&b, cp);
          break;
        }
        default:
          ybuf_putc(&b, e);
          break;
      }
    } else {
      ybuf_putc(&b, c);
    }
  }
  ybuf_free(&b);
  yaml_set_err("line %d: unterminated double-quoted string", lineno);
  *err = 1;
  return NULL;
}

static char* yaml_parse_sq(const char* s, size_t n, size_t* out_pos, int32_t lineno, int32_t* err) {
  YamlBuf b;
  ybuf_init(&b, 32);
  size_t i = 1; /* skip opening '\'' */
  while (i < n) {
    char c = s[i++];
    if (c == '\'') {
      if (i < n && s[i] == '\'') {
        ybuf_putc(&b, '\'');
        i++;
      } else {
        *out_pos = i;
        return b.data;
      }
    } else {
      ybuf_putc(&b, c);
    }
  }
  ybuf_free(&b);
  yaml_set_err("line %d: unterminated single-quoted string", lineno);
  *err = 1;
  return NULL;
}

/* YAML 1.2 Core Schema plain scalar resolution */
static MylangYamlVal* yaml_parse_plain_scalar(const char* s, size_t n) {
  while (n > 0 && (*s == ' ' || *s == '\t')) { s++; n--; }
  while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
  if (n == 0) return (MylangYamlVal*)mylang_yaml_null();

  /* Null: ~, null, Null, NULL */
  if ((n == 1 && s[0] == '~') ||
      (n == 4 && (memcmp(s, "null", 4) == 0 || memcmp(s, "Null", 4) == 0 || memcmp(s, "NULL", 4) == 0))) {
    return (MylangYamlVal*)mylang_yaml_null();
  }
  /* Bool: true/True/TRUE, false/False/FALSE */
  if (n == 4 && (memcmp(s, "true", 4) == 0 || memcmp(s, "True", 4) == 0 || memcmp(s, "TRUE", 4) == 0)) {
    return (MylangYamlVal*)mylang_yaml_bool(1);
  }
  if (n == 5 && (memcmp(s, "false", 5) == 0 || memcmp(s, "False", 5) == 0 || memcmp(s, "FALSE", 5) == 0)) {
    return (MylangYamlVal*)mylang_yaml_bool(0);
  }
  /* Special floats: .inf, +.inf, -.inf, .nan */
  if (n == 4 && (memcmp(s, ".inf", 4) == 0 || memcmp(s, ".Inf", 4) == 0 || memcmp(s, ".INF", 4) == 0)) {
    return (MylangYamlVal*)mylang_yaml_float(INFINITY);
  }
  if (n == 5 && s[0] == '+' && (memcmp(s + 1, ".inf", 4) == 0 || memcmp(s + 1, ".Inf", 4) == 0 || memcmp(s + 1, ".INF", 4) == 0)) {
    return (MylangYamlVal*)mylang_yaml_float(INFINITY);
  }
  if (n == 5 && s[0] == '-' && (memcmp(s + 1, ".inf", 4) == 0 || memcmp(s + 1, ".Inf", 4) == 0 || memcmp(s + 1, ".INF", 4) == 0)) {
    return (MylangYamlVal*)mylang_yaml_float(-INFINITY);
  }
  if (n == 4 && (memcmp(s, ".nan", 4) == 0 || memcmp(s, ".NaN", 4) == 0 || memcmp(s, ".NAN", 4) == 0)) {
    return (MylangYamlVal*)mylang_yaml_float(NAN);
  }

  /* Strip underscores for numeric check */
  char clean[128];
  size_t cn = 0;
  int has_bad_us = 0;
  if (n < sizeof(clean)) {
    for (size_t i = 0; i < n; ++i) {
      if (s[i] == '_') {
        if (i == 0 || i + 1 == n) { has_bad_us = 1; break; }
        continue;
      }
      clean[cn++] = s[i];
    }
    clean[cn] = '\0';
  }
  if (!has_bad_us && cn > 0 && n < sizeof(clean)) {
    /* Hex 0x... */
    if (cn > 2 && clean[0] == '0' && (clean[1] == 'x' || clean[1] == 'X')) {
      int ok = 1;
      for (size_t i = 2; i < cn; ++i) {
        if (yaml_hex_val(clean[i]) < 0) { ok = 0; break; }
      }
      if (ok) {
        errno = 0;
        unsigned long long uv = strtoull(clean + 2, NULL, 16);
        if (errno == 0) return (MylangYamlVal*)mylang_yaml_int((int64_t)uv);
      }
    }
    /* Octal 0o... */
    if (cn > 2 && clean[0] == '0' && (clean[1] == 'o' || clean[1] == 'O')) {
      int ok = 1;
      for (size_t i = 2; i < cn; ++i) {
        if (clean[i] < '0' || clean[i] > '7') { ok = 0; break; }
      }
      if (ok) {
        errno = 0;
        unsigned long long uv = strtoull(clean + 2, NULL, 8);
        if (errno == 0) return (MylangYamlVal*)mylang_yaml_int((int64_t)uv);
      }
    }
    /* Decimal int: [-+]?[0-9]+ */
    size_t idx = (clean[0] == '+' || clean[0] == '-') ? 1 : 0;
    if (idx < cn) {
      int all_digits = 1;
      for (size_t i = idx; i < cn; ++i) {
        if (clean[i] < '0' || clean[i] > '9') { all_digits = 0; break; }
      }
      if (all_digits) {
        errno = 0;
        char* endp = NULL;
        long long iv = strtoll(clean, &endp, 10);
        if (errno == 0 && endp && *endp == '\0') {
          return (MylangYamlVal*)mylang_yaml_int((int64_t)iv);
        }
      }
      /* Float: [-+]?([0-9]+\.[0-9]*|\.[0-9]+)([eE][-+]?[0-9]+)? or [0-9]+[eE][-+]?[0-9]+ */
      int has_dot = 0, has_exp = 0, has_digit = 0;
      for (size_t i = idx; i < cn; ++i) {
        char c = clean[i];
        if (c >= '0' && c <= '9') has_digit = 1;
        else if (c == '.') has_dot = 1;
        else if (c == 'e' || c == 'E') has_exp = 1;
      }
      if (has_digit && (has_dot || has_exp)) {
        errno = 0;
        char* endp = NULL;
        double dv = strtod(clean, &endp);
        if (errno == 0 && endp && *endp == '\0') {
          return (MylangYamlVal*)mylang_yaml_float(dv);
        }
      }
    }
  }

  char* copy = yaml_strdup_n(s, n);
  MylangYamlVal* v = yaml_new(MYLANG_YAML_STRING);
  v->str_v = copy;
  return v;
}

/* ---- Flow collection parser ([...] and {...}) ---- */

typedef struct {
  const char* s;
  size_t len;
  size_t pos;
  int32_t lineno;
  YamlParser* yp;
} YamlFlow;

static void yf_skip_ws(YamlFlow* f) {
  while (f->pos < f->len) {
    char c = f->s[f->pos];
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      f->pos++;
    } else if (c == '#') {
      while (f->pos < f->len && f->s[f->pos] != '\n') f->pos++;
    } else {
      break;
    }
  }
}

static MylangYamlVal* yf_parse_val(YamlFlow* f);

static MylangYamlVal* yf_parse_array(YamlFlow* f) {
  f->pos++; /* '[' */
  MylangYamlVal* arr = (MylangYamlVal*)mylang_yaml_array();
  yf_skip_ws(f);
  if (f->pos < f->len && f->s[f->pos] == ']') {
    f->pos++;
    return arr;
  }
  while (f->pos < f->len) {
    yf_skip_ws(f);
    if (f->pos < f->len && f->s[f->pos] == ']') {
      f->pos++;
      return arr;
    }
    MylangYamlVal* elem = yf_parse_val(f);
    if (!elem) { mylang_yaml_free(arr); return NULL; }
    mylang_yaml_array_push(arr, elem);
    yf_skip_ws(f);
    if (f->pos < f->len && f->s[f->pos] == ',') {
      f->pos++;
      continue;
    }
    if (f->pos < f->len && f->s[f->pos] == ']') {
      f->pos++;
      return arr;
    }
    yaml_set_err("line %d: expected ',' or ']' in flow sequence", f->lineno);
    f->yp->error = 1;
    mylang_yaml_free(arr);
    return NULL;
  }
  yaml_set_err("line %d: unterminated flow sequence '['", f->lineno);
  f->yp->error = 1;
  mylang_yaml_free(arr);
  return NULL;
}

static MylangYamlVal* yf_parse_map(YamlFlow* f) {
  f->pos++; /* '{' */
  MylangYamlVal* m = (MylangYamlVal*)mylang_yaml_map();
  yf_skip_ws(f);
  if (f->pos < f->len && f->s[f->pos] == '}') {
    f->pos++;
    return m;
  }
  while (f->pos < f->len) {
    yf_skip_ws(f);
    if (f->pos < f->len && f->s[f->pos] == '}') {
      f->pos++;
      return m;
    }
    char* key = NULL;
    if (f->s[f->pos] == '"') {
      size_t adv = 0;
      key = yaml_parse_dq(f->s + f->pos, f->len - f->pos, &adv, f->lineno, &f->yp->error);
      if (!key) { mylang_yaml_free(m); return NULL; }
      f->pos += adv;
    } else if (f->s[f->pos] == '\'') {
      size_t adv = 0;
      key = yaml_parse_sq(f->s + f->pos, f->len - f->pos, &adv, f->lineno, &f->yp->error);
      if (!key) { mylang_yaml_free(m); return NULL; }
      f->pos += adv;
    } else {
      size_t start = f->pos;
      while (f->pos < f->len && f->s[f->pos] != ':' && f->s[f->pos] != ',' && f->s[f->pos] != '}' && f->s[f->pos] != '\n') {
        f->pos++;
      }
      size_t kn = f->pos - start;
      while (kn > 0 && (f->s[start + kn - 1] == ' ' || f->s[start + kn - 1] == '\t')) kn--;
      key = yaml_strdup_n(f->s + start, kn);
    }
    yf_skip_ws(f);
    if (f->pos >= f->len || f->s[f->pos] != ':') {
      mylang_free(key);
      yaml_set_err("line %d: expected ':' in flow mapping", f->lineno);
      f->yp->error = 1;
      mylang_yaml_free(m);
      return NULL;
    }
    f->pos++; /* ':' */
    yf_skip_ws(f);
    MylangYamlVal* val = NULL;
    if (f->pos < f->len && (f->s[f->pos] == ',' || f->s[f->pos] == '}')) {
      val = (MylangYamlVal*)mylang_yaml_null();
    } else {
      val = yf_parse_val(f);
      if (!val) { mylang_free(key); mylang_yaml_free(m); return NULL; }
    }
    mylang_yaml_map_set(m, key, val);
    mylang_free(key);
    yf_skip_ws(f);
    if (f->pos < f->len && f->s[f->pos] == ',') {
      f->pos++;
      continue;
    }
    if (f->pos < f->len && f->s[f->pos] == '}') {
      f->pos++;
      return m;
    }
    yaml_set_err("line %d: expected ',' or '}' in flow mapping", f->lineno);
    f->yp->error = 1;
    mylang_yaml_free(m);
    return NULL;
  }
  yaml_set_err("line %d: unterminated flow mapping '{'", f->lineno);
  f->yp->error = 1;
  mylang_yaml_free(m);
  return NULL;
}

static MylangYamlVal* yf_parse_val(YamlFlow* f) {
  yf_skip_ws(f);
  if (f->pos >= f->len) return (MylangYamlVal*)mylang_yaml_null();

  char* anchor_name = NULL;
  if (f->s[f->pos] == '&') {
    f->pos++;
    size_t astart = f->pos;
    while (f->pos < f->len && f->s[f->pos] != ' ' && f->s[f->pos] != '\t' &&
           f->s[f->pos] != ',' && f->s[f->pos] != ']' && f->s[f->pos] != '}' && f->s[f->pos] != '\n') {
      f->pos++;
    }
    anchor_name = yaml_strdup_n(f->s + astart, f->pos - astart);
    yf_skip_ws(f);
  }

  MylangYamlVal* out = NULL;
  if (f->pos >= f->len) {
    out = (MylangYamlVal*)mylang_yaml_null();
  } else if (f->s[f->pos] == '*') {
    f->pos++;
    size_t astart = f->pos;
    while (f->pos < f->len && f->s[f->pos] != ' ' && f->s[f->pos] != '\t' &&
           f->s[f->pos] != ',' && f->s[f->pos] != ']' && f->s[f->pos] != '}' && f->s[f->pos] != '\n') {
      f->pos++;
    }
    char* alias = yaml_strdup_n(f->s + astart, f->pos - astart);
    out = yp_anchor_get(f->yp, alias);
    if (!out) {
      yaml_set_err("line %d: unknown alias '*%s'", f->lineno, alias);
      f->yp->error = 1;
    }
    mylang_free(alias);
  } else if (f->s[f->pos] == '[') {
    out = yf_parse_array(f);
  } else if (f->s[f->pos] == '{') {
    out = yf_parse_map(f);
  } else if (f->s[f->pos] == '"') {
    size_t adv = 0;
    char* str = yaml_parse_dq(f->s + f->pos, f->len - f->pos, &adv, f->lineno, &f->yp->error);
    if (str) {
      f->pos += adv;
      out = yaml_new(MYLANG_YAML_STRING);
      out->str_v = str;
    }
  } else if (f->s[f->pos] == '\'') {
    size_t adv = 0;
    char* str = yaml_parse_sq(f->s + f->pos, f->len - f->pos, &adv, f->lineno, &f->yp->error);
    if (str) {
      f->pos += adv;
      out = yaml_new(MYLANG_YAML_STRING);
      out->str_v = str;
    }
  } else {
    size_t start = f->pos;
    while (f->pos < f->len) {
      char c = f->s[f->pos];
      if (c == ',' || c == ']' || c == '}' || c == '\n') break;
      if (c == '#' && f->pos > start && (f->s[f->pos - 1] == ' ' || f->s[f->pos - 1] == '\t')) break;
      f->pos++;
    }
    out = yaml_parse_plain_scalar(f->s + start, f->pos - start);
  }

  if (anchor_name) {
    if (out) yp_anchor_set(f->yp, anchor_name, out);
    mylang_free(anchor_name);
  }
  return out;
}

/* Collect a flow collection that may span multiple lines. */
static MylangYamlVal* yp_parse_flow_multiline(YamlParser* p, const char* first_slice, size_t first_len, int32_t lineno) {
  YamlBuf buf;
  ybuf_init(&buf, first_len + 64);
  ybuf_putn(&buf, first_slice, first_len);
  p->cur++;

  int depth = 0;
  int in_sq = 0, in_dq = 0;
  size_t scan = 0;
  for (;;) {
    while (scan < buf.len) {
      char c = buf.data[scan++];
      if (in_dq) {
        if (c == '\\' && scan < buf.len) { scan++; continue; }
        if (c == '"') in_dq = 0;
      } else if (in_sq) {
        if (c == '\'' && scan < buf.len && buf.data[scan] == '\'') { scan++; continue; }
        if (c == '\'') in_sq = 0;
      } else {
        if (c == '"') in_dq = 1;
        else if (c == '\'') in_sq = 1;
        else if (c == '#') {
          while (scan < buf.len && buf.data[scan] != '\n') scan++;
        } else if (c == '[' || c == '{') depth++;
        else if (c == ']' || c == '}') depth--;
      }
    }
    if (depth <= 0) break;
    if (p->cur >= p->line_count) break;
    ybuf_putc(&buf, '\n');
    ybuf_putn(&buf, p->lines[p->cur].text, p->lines[p->cur].len);
    p->cur++;
  }

  YamlFlow flow;
  flow.s = buf.data;
  flow.len = buf.len;
  flow.pos = 0;
  flow.lineno = lineno;
  flow.yp = p;
  MylangYamlVal* val = yf_parse_val(&flow);
  ybuf_free(&buf);
  return val;
}

/* ---- Block scalar (| and >) ---- */

static MylangYamlVal* yp_parse_block_scalar(YamlParser* p, const char* hdr, size_t hdr_len, int32_t parent_indent, int32_t lineno) {
  int folded = (hdr[0] == '>');
  int chomp = 0; /* 0=clip, -1=strip, +1=keep */
  int explicit_indent = 0;
  for (size_t i = 1; i < hdr_len; ++i) {
    char c = hdr[i];
    if (c == '-') chomp = -1;
    else if (c == '+') chomp = 1;
    else if (c >= '1' && c <= '9') explicit_indent = c - '0';
    else if (c == ' ' || c == '\t') continue;
    else if (c == '#') break;
    else {
      yaml_set_err("line %d: invalid block scalar header", lineno);
      p->error = 1;
      return NULL;
    }
  }
  p->cur++;

  int32_t content_indent = explicit_indent > 0 ? parent_indent + explicit_indent : -1;
  int32_t start_line = p->cur;
  if (content_indent < 0) {
    for (int32_t k = start_line; k < p->line_count; ++k) {
      const YamlLine* ln = &p->lines[k];
      size_t sp = 0;
      while (sp < ln->len && ln->text[sp] == ' ') sp++;
      if (sp < ln->len) {
        if ((int32_t)sp > parent_indent) content_indent = (int32_t)sp;
        break;
      }
    }
  }
  if (content_indent < 0) content_indent = parent_indent + 1;

  YamlBuf out;
  ybuf_init(&out, 64);
  int32_t trailing_blanks = 0;
  int has_content = 0;
  int prev_more_indented = 0;

  while (p->cur < p->line_count) {
    const YamlLine* ln = &p->lines[p->cur];
    size_t sp = 0;
    while (sp < ln->len && ln->text[sp] == ' ') sp++;
    int is_blank = (sp == ln->len);
    if (!is_blank && (int32_t)sp < content_indent) break;
    if (yaml_is_doc_start(ln) || yaml_is_doc_end(ln)) break;

    if (is_blank) {
      trailing_blanks++;
      p->cur++;
      continue;
    }

    const char* text = ln->text + content_indent;
    size_t tlen = ln->len - (size_t)content_indent;
    int more_indented = (tlen > 0 && (text[0] == ' ' || text[0] == '\t'));

    if (has_content) {
      if (trailing_blanks > 0) {
        if (folded) {
          for (int32_t b = 0; b < trailing_blanks; ++b) ybuf_putc(&out, '\n');
          if (prev_more_indented || more_indented) ybuf_putc(&out, '\n');
        } else {
          for (int32_t b = 0; b <= trailing_blanks; ++b) ybuf_putc(&out, '\n');
        }
      } else {
        if (folded && !prev_more_indented && !more_indented) {
          ybuf_putc(&out, ' ');
        } else {
          ybuf_putc(&out, '\n');
        }
      }
    } else if (trailing_blanks > 0) {
      for (int32_t b = 0; b < trailing_blanks; ++b) ybuf_putc(&out, '\n');
    }

    ybuf_putn(&out, text, tlen);
    has_content = 1;
    trailing_blanks = 0;
    prev_more_indented = more_indented;
    p->cur++;
  }

  if (chomp == 0) {
    if (has_content) ybuf_putc(&out, '\n');
  } else if (chomp > 0) {
    if (has_content) ybuf_putc(&out, '\n');
    for (int32_t b = 0; b < trailing_blanks; ++b) ybuf_putc(&out, '\n');
  }

  MylangYamlVal* v = yaml_new(MYLANG_YAML_STRING);
  v->str_v = out.data;
  return v;
}

/* Check if a line slice has a block mapping key: value (returns index of ':' or -1). */
static int32_t yaml_find_map_colon(const char* s, size_t n) {
  int in_sq = 0, in_dq = 0;
  int flow_depth = 0;
  for (size_t i = 0; i < n; ++i) {
    char c = s[i];
    if (in_dq) {
      if (c == '\\' && i + 1 < n) { i++; continue; }
      if (c == '"') in_dq = 0;
    } else if (in_sq) {
      if (c == '\'' && i + 1 < n && s[i + 1] == '\'') { i++; continue; }
      if (c == '\'') in_sq = 0;
    } else {
      if (c == '"') in_dq = 1;
      else if (c == '\'') in_sq = 1;
      else if (c == '[' || c == '{') flow_depth++;
      else if (c == ']' || c == '}') { if (flow_depth > 0) flow_depth--; }
      else if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) break;
      else if (c == ':' && flow_depth == 0) {
        if (i + 1 == n || s[i + 1] == ' ' || s[i + 1] == '\t') {
          return (int32_t)i;
        }
      }
    }
  }
  return -1;
}

static char* yaml_parse_key_slice(const char* s, size_t n, int32_t lineno, int32_t* err) {
  while (n > 0 && (*s == ' ' || *s == '\t')) { s++; n--; }
  while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
  if (n == 0) return yaml_strdup("");
  if (s[0] == '"') {
    size_t adv = 0;
    return yaml_parse_dq(s, n, &adv, lineno, err);
  }
  if (s[0] == '\'') {
    size_t adv = 0;
    return yaml_parse_sq(s, n, &adv, lineno, err);
  }
  return yaml_strdup_n(s, n);
}

static MylangYamlVal* yp_parse_block(YamlParser* p, int32_t min_indent);
static MylangYamlVal* yp_parse_inline_or_nested(YamlParser* p, const char* rest, size_t rest_len, int32_t parent_indent, int32_t lineno);

static void yaml_apply_merge(MylangYamlVal* dst, MylangYamlVal* src) {
  if (!dst || dst->kind != MYLANG_YAML_MAP || !src) return;
  if (src->kind == MYLANG_YAML_MAP) {
    for (int32_t i = 0; i < src->map_len; ++i) {
      if (!mylang_yaml_has(dst, src->entries[i].key)) {
        mylang_yaml_map_set(dst, src->entries[i].key, mylang_yaml_clone(src->entries[i].val));
      }
    }
  } else if (src->kind == MYLANG_YAML_ARRAY) {
    for (int32_t i = 0; i < src->arr_len; ++i) {
      yaml_apply_merge(dst, src->items[i]);
    }
  }
}

static MylangYamlVal* yp_parse_inline_or_nested(YamlParser* p, const char* rest, size_t rest_len, int32_t parent_indent, int32_t lineno) {
  while (rest_len > 0 && (*rest == ' ' || *rest == '\t')) { rest++; rest_len--; }
  size_t clean_len = yaml_strip_comment(rest, rest_len);

  /* Optional leading &anchor */
  char* anchor_name = NULL;
  if (clean_len > 0 && rest[0] == '&') {
    size_t k = 1;
    while (k < clean_len && rest[k] != ' ' && rest[k] != '\t') k++;
    anchor_name = yaml_strdup_n(rest + 1, k - 1);
    rest += k;
    clean_len -= k;
    while (clean_len > 0 && (*rest == ' ' || *rest == '\t')) { rest++; clean_len--; }
  }

  MylangYamlVal* val = NULL;
  if (clean_len == 0) {
    p->cur++;
    yp_skip_blank(p);
    if (p->cur < p->line_count && !yaml_is_doc_start(&p->lines[p->cur]) && !yaml_is_doc_end(&p->lines[p->cur])) {
      int32_t next_ind = p->lines[p->cur].indent;
      const char* nt = p->lines[p->cur].text + next_ind;
      size_t nlen = p->lines[p->cur].len - (size_t)next_ind;
      int is_seq_at_same = (next_ind == parent_indent && nlen >= 1 && nt[0] == '-' && (nlen == 1 || nt[1] == ' ' || nt[1] == '\t'));
      if (next_ind > parent_indent || is_seq_at_same) {
        val = yp_parse_block(p, next_ind);
      } else {
        val = (MylangYamlVal*)mylang_yaml_null();
      }
    } else {
      val = (MylangYamlVal*)mylang_yaml_null();
    }
  } else if (rest[0] == '|' || rest[0] == '>') {
    val = yp_parse_block_scalar(p, rest, clean_len, parent_indent, lineno);
  } else if (rest[0] == '[' || rest[0] == '{') {
    val = yp_parse_flow_multiline(p, rest, clean_len, lineno);
  } else if (rest[0] == '*') {
    char* alias = yaml_strdup_n(rest + 1, clean_len - 1);
    val = yp_anchor_get(p, alias);
    if (!val) {
      yaml_set_err("line %d: unknown alias '*%s'", lineno, alias);
      p->error = 1;
    }
    mylang_free(alias);
    p->cur++;
  } else if (rest[0] == '"') {
    size_t adv = 0;
    char* s = yaml_parse_dq(rest, clean_len, &adv, lineno, &p->error);
    if (s) {
      val = yaml_new(MYLANG_YAML_STRING);
      val->str_v = s;
    }
    p->cur++;
  } else if (rest[0] == '\'') {
    size_t adv = 0;
    char* s = yaml_parse_sq(rest, clean_len, &adv, lineno, &p->error);
    if (s) {
      val = yaml_new(MYLANG_YAML_STRING);
      val->str_v = s;
    }
    p->cur++;
  } else {
    val = yaml_parse_plain_scalar(rest, clean_len);
    p->cur++;
  }

  if (anchor_name) {
    if (val) yp_anchor_set(p, anchor_name, val);
    mylang_free(anchor_name);
  }
  return val;
}

static MylangYamlVal* yp_parse_sequence(YamlParser* p, int32_t seq_indent) {
  MylangYamlVal* arr = (MylangYamlVal*)mylang_yaml_array();
  while (p->cur < p->line_count) {
    yp_skip_blank(p);
    if (p->cur >= p->line_count) break;
    const YamlLine* ln = &p->lines[p->cur];
    if (yaml_is_doc_start(ln) || yaml_is_doc_end(ln)) break;
    if (ln->indent != seq_indent) break;
    const char* t = ln->text + seq_indent;
    size_t n = ln->len - (size_t)seq_indent;
    if (!(n >= 1 && t[0] == '-' && (n == 1 || t[1] == ' ' || t[1] == '\t'))) break;

    /* Advance past '-' and spaces */
    size_t after = 1;
    while (after < n && t[after] == ' ') after++;
    int32_t item_indent = seq_indent + (int32_t)after;
    const char* rest = t + after;
    size_t rest_len = n - after;
    size_t clean_len = yaml_strip_comment(rest, rest_len);

    MylangYamlVal* item = NULL;
    if (clean_len == 0) {
      p->cur++;
      yp_skip_blank(p);
      if (p->cur < p->line_count && p->lines[p->cur].indent > seq_indent &&
          !yaml_is_doc_start(&p->lines[p->cur]) && !yaml_is_doc_end(&p->lines[p->cur])) {
        item = yp_parse_block(p, p->lines[p->cur].indent);
      } else {
        item = (MylangYamlVal*)mylang_yaml_null();
      }
    } else if (rest[0] != '[' && rest[0] != '{' && rest[0] != '|' && rest[0] != '>' &&
               yaml_find_map_colon(rest, clean_len) >= 0) {
      /* Compact mapping inside sequence item: "- key: val" + following lines at item_indent */
      int32_t colon = yaml_find_map_colon(rest, clean_len);
      MylangYamlVal* m = (MylangYamlVal*)mylang_yaml_map();
      char* k = yaml_parse_key_slice(rest, (size_t)colon, ln->lineno, &p->error);
      if (!k) { mylang_yaml_free(m); mylang_yaml_free(arr); return NULL; }
      const char* vrest = rest + colon + 1;
      size_t vlen = clean_len - (size_t)(colon + 1);
      MylangYamlVal* v = yp_parse_inline_or_nested(p, vrest, vlen, item_indent, ln->lineno);
      if (!v || p->error) { mylang_free(k); mylang_yaml_free(v); mylang_yaml_free(m); mylang_yaml_free(arr); return NULL; }
      if (strcmp(k, "<<") == 0) {
        yaml_apply_merge(m, v);
        mylang_yaml_free(v);
      } else {
        mylang_yaml_map_set(m, k, v);
      }
      mylang_free(k);

      /* Read any remaining sibling keys at item_indent */
      while (p->cur < p->line_count) {
        yp_skip_blank(p);
        if (p->cur >= p->line_count) break;
        const YamlLine* sln = &p->lines[p->cur];
        if (yaml_is_doc_start(sln) || yaml_is_doc_end(sln)) break;
        if (sln->indent != item_indent) break;
        const char* st = sln->text + item_indent;
        size_t sn = sln->len - (size_t)item_indent;
        size_t scl = yaml_strip_comment(st, sn);
        int32_t scol = yaml_find_map_colon(st, scl);
        if (scol < 0) break;
        char* sk = yaml_parse_key_slice(st, (size_t)scol, sln->lineno, &p->error);
        if (!sk) { mylang_yaml_free(m); mylang_yaml_free(arr); return NULL; }
        MylangYamlVal* sv = yp_parse_inline_or_nested(p, st + scol + 1, scl - (size_t)(scol + 1), item_indent, sln->lineno);
        if (!sv || p->error) { mylang_free(sk); mylang_yaml_free(sv); mylang_yaml_free(m); mylang_yaml_free(arr); return NULL; }
        if (strcmp(sk, "<<") == 0) {
          yaml_apply_merge(m, sv);
          mylang_yaml_free(sv);
        } else {
          mylang_yaml_map_set(m, sk, sv);
        }
        mylang_free(sk);
      }
      item = m;
    } else {
      item = yp_parse_inline_or_nested(p, rest, rest_len, seq_indent, ln->lineno);
    }

    if (!item || p->error) {
      mylang_yaml_free(item);
      mylang_yaml_free(arr);
      return NULL;
    }
    mylang_yaml_array_push(arr, item);
  }
  return arr;
}

static MylangYamlVal* yp_parse_mapping(YamlParser* p, int32_t map_indent) {
  MylangYamlVal* m = (MylangYamlVal*)mylang_yaml_map();
  while (p->cur < p->line_count) {
    yp_skip_blank(p);
    if (p->cur >= p->line_count) break;
    const YamlLine* ln = &p->lines[p->cur];
    if (yaml_is_doc_start(ln) || yaml_is_doc_end(ln)) break;
    if (ln->indent != map_indent) break;

    const char* t = ln->text + map_indent;
    size_t n = ln->len - (size_t)map_indent;
    size_t cl = yaml_strip_comment(t, n);
    int32_t colon = yaml_find_map_colon(t, cl);
    if (colon < 0) {
      yaml_set_err("line %d: expected ':' in mapping", ln->lineno);
      p->error = 1;
      mylang_yaml_free(m);
      return NULL;
    }
    char* key = yaml_parse_key_slice(t, (size_t)colon, ln->lineno, &p->error);
    if (!key) { mylang_yaml_free(m); return NULL; }
    MylangYamlVal* val = yp_parse_inline_or_nested(p, t + colon + 1, cl - (size_t)(colon + 1), map_indent, ln->lineno);
    if (!val || p->error) {
      mylang_free(key);
      mylang_yaml_free(val);
      mylang_yaml_free(m);
      return NULL;
    }
    if (strcmp(key, "<<") == 0) {
      yaml_apply_merge(m, val);
      mylang_yaml_free(val);
    } else {
      mylang_yaml_map_set(m, key, val);
    }
    mylang_free(key);
  }
  return m;
}

static MylangYamlVal* yp_parse_block(YamlParser* p, int32_t min_indent) {
  yp_skip_blank(p);
  if (p->cur >= p->line_count) return (MylangYamlVal*)mylang_yaml_null();
  const YamlLine* ln = &p->lines[p->cur];
  if (yaml_is_doc_start(ln) || yaml_is_doc_end(ln)) return (MylangYamlVal*)mylang_yaml_null();
  if (ln->indent < min_indent) return (MylangYamlVal*)mylang_yaml_null();

  int32_t ind = ln->indent;
  const char* t = ln->text + ind;
  size_t n = ln->len - (size_t)ind;
  size_t cl = yaml_strip_comment(t, n);

  if (n >= 1 && t[0] == '-' && (n == 1 || t[1] == ' ' || t[1] == '\t')) {
    return yp_parse_sequence(p, ind);
  }
  if (cl > 0 && (t[0] == '[' || t[0] == '{')) {
    return yp_parse_flow_multiline(p, t, cl, ln->lineno);
  }
  if (yaml_find_map_colon(t, cl) >= 0) {
    return yp_parse_mapping(p, ind);
  }
  return yp_parse_inline_or_nested(p, t, n, ind > 0 ? ind - 1 : -1, ln->lineno);
}

void* mylang_yaml_parse(const char* text) {
  g_yaml_err[0] = '\0';
  if (!text) return mylang_yaml_null();
  YamlParser p;
  yp_init(&p, text);
  yp_skip_blank(&p);
  if (p.cur < p.line_count && yaml_is_doc_start(&p.lines[p.cur])) {
    p.cur++;
    yp_skip_blank(&p);
  }
  MylangYamlVal* root = yp_parse_block(&p, 0);
  if (p.error) {
    mylang_yaml_free(root);
    yp_free(&p);
    return NULL;
  }
  yp_free(&p);
  return root ? (void*)root : mylang_yaml_null();
}

void* mylang_yaml_parse_all(const char* text) {
  g_yaml_err[0] = '\0';
  MylangYamlVal* docs = (MylangYamlVal*)mylang_yaml_array();
  if (!text) return docs;
  YamlParser p;
  yp_init(&p, text);
  while (p.cur < p.line_count) {
    yp_skip_blank(&p);
    if (p.cur >= p.line_count) break;
    if (yaml_is_doc_end(&p.lines[p.cur])) {
      p.cur++;
      continue;
    }
    if (yaml_is_doc_start(&p.lines[p.cur])) {
      p.cur++;
      yp_clear_anchors(&p);
      yp_skip_blank(&p);
      if (p.cur >= p.line_count || yaml_is_doc_start(&p.lines[p.cur]) || yaml_is_doc_end(&p.lines[p.cur])) {
        mylang_yaml_array_push(docs, mylang_yaml_null());
        continue;
      }
    }
    MylangYamlVal* doc = yp_parse_block(&p, 0);
    if (p.error) {
      mylang_yaml_free(doc);
      mylang_yaml_free(docs);
      yp_free(&p);
      return NULL;
    }
    mylang_yaml_array_push(docs, doc ? doc : (MylangYamlVal*)mylang_yaml_null());
  }
  yp_free(&p);
  return docs;
}

/* ---- Serializer ---- */

static void yaml_emit_indent(YamlBuf* b, int32_t indent) {
  for (int32_t i = 0; i < indent; ++i) ybuf_putc(b, ' ');
}

static int yaml_str_needs_quotes(const char* s) {
  if (!s || !s[0]) return 1;
  size_t n = strlen(s);
  if (s[0] == ' ' || s[0] == '\t' || s[n - 1] == ' ' || s[n - 1] == '\t') return 1;
  char c0 = s[0];
  if (c0 == '-' || c0 == '?' || c0 == ':' || c0 == ',' || c0 == '[' || c0 == ']' ||
      c0 == '{' || c0 == '}' || c0 == '#' || c0 == '&' || c0 == '*' || c0 == '!' ||
      c0 == '|' || c0 == '>' || c0 == '\'' || c0 == '"' || c0 == '%' || c0 == '@' || c0 == '`') {
    return 1;
  }
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x20 || c == 0x7F) return 1;
    if (c == ':' && (i + 1 == n || s[i + 1] == ' ' || s[i + 1] == '\t')) return 1;
    if (c == '#' && i > 0 && (s[i - 1] == ' ' || s[i - 1] == '\t')) return 1;
  }
  /* Would it parse as null, bool, int, or float? */
  MylangYamlVal* probe = yaml_parse_plain_scalar(s, n);
  int is_non_str = (probe->kind != MYLANG_YAML_STRING);
  mylang_yaml_free(probe);
  return is_non_str;
}

static void yaml_emit_dq(YamlBuf* b, const char* s) {
  ybuf_putc(b, '"');
  for (const char* p = s; *p; ++p) {
    unsigned char c = (unsigned char)*p;
    switch (c) {
      case '"': ybuf_puts(b, "\\\""); break;
      case '\\': ybuf_puts(b, "\\\\"); break;
      case '\n': ybuf_puts(b, "\\n"); break;
      case '\r': ybuf_puts(b, "\\r"); break;
      case '\t': ybuf_puts(b, "\\t"); break;
      case '\b': ybuf_puts(b, "\\b"); break;
      case '\f': ybuf_puts(b, "\\f"); break;
      default:
        if (c < 0x20) {
          char esc[8];
          snprintf(esc, sizeof(esc), "\\x%02x", c);
          ybuf_puts(b, esc);
        } else {
          ybuf_putc(b, (char)c);
        }
        break;
    }
  }
  ybuf_putc(b, '"');
}

static void yaml_emit_val(YamlBuf* b, MylangYamlVal* v, int32_t indent, int inline_first);

static void yaml_emit_key(YamlBuf* b, const char* k) {
  if (yaml_str_needs_quotes(k)) yaml_emit_dq(b, k);
  else ybuf_puts(b, k);
}

static void yaml_emit_scalar(YamlBuf* b, MylangYamlVal* v, int32_t indent) {
  switch (v->kind) {
    case MYLANG_YAML_NULL:
      ybuf_puts(b, "null");
      break;
    case MYLANG_YAML_BOOL:
      ybuf_puts(b, v->bool_v ? "true" : "false");
      break;
    case MYLANG_YAML_INT: {
      char num[32];
      snprintf(num, sizeof(num), "%lld", (long long)v->int_v);
      ybuf_puts(b, num);
      break;
    }
    case MYLANG_YAML_FLOAT: {
      if (isnan(v->float_v)) ybuf_puts(b, ".nan");
      else if (isinf(v->float_v)) ybuf_puts(b, v->float_v < 0 ? "-.inf" : ".inf");
      else {
        char num[64];
        snprintf(num, sizeof(num), "%.15g", v->float_v);
        if (!strchr(num, '.') && !strchr(num, 'e') && !strchr(num, 'E')) {
          size_t nl = strlen(num);
          if (nl + 2 < sizeof(num)) { num[nl] = '.'; num[nl + 1] = '0'; num[nl + 2] = '\0'; }
        }
        ybuf_puts(b, num);
      }
      break;
    }
    case MYLANG_YAML_STRING: {
      const char* s = v->str_v ? v->str_v : "";
      if (strchr(s, '\n') != NULL && strchr(s, '\r') == NULL) {
        size_t sl = strlen(s);
        int trailing_nl = (sl > 0 && s[sl - 1] == '\n');
        ybuf_puts(b, trailing_nl ? "|\n" : "|-\n");
        const char* p = s;
        while (*p) {
          const char* nl = strchr(p, '\n');
          size_t line_len = nl ? (size_t)(nl - p) : strlen(p);
          if (line_len > 0) {
            yaml_emit_indent(b, indent + 2);
            ybuf_putn(b, p, line_len);
          }
          if (!nl) break;
          p = nl + 1;
          if (*p) ybuf_putc(b, '\n');
        }
      } else if (yaml_str_needs_quotes(s)) {
        yaml_emit_dq(b, s);
      } else {
        ybuf_puts(b, s);
      }
      break;
    }
    default:
      ybuf_puts(b, "null");
      break;
  }
}

static void yaml_emit_val(YamlBuf* b, MylangYamlVal* v, int32_t indent, int inline_first) {
  if (!v) { ybuf_puts(b, "null"); return; }
  if (v->kind == MYLANG_YAML_ARRAY) {
    if (v->arr_len == 0) { ybuf_puts(b, "[]"); return; }
    for (int32_t i = 0; i < v->arr_len; ++i) {
      if (i > 0 || !inline_first) {
        if (i > 0) ybuf_putc(b, '\n');
        yaml_emit_indent(b, indent);
      }
      MylangYamlVal* item = v->items[i];
      if (item->kind == MYLANG_YAML_MAP && item->map_len > 0) {
        ybuf_puts(b, "- ");
        yaml_emit_val(b, item, indent + 2, 1);
      } else if (item->kind == MYLANG_YAML_ARRAY && item->arr_len > 0) {
        ybuf_puts(b, "-\n");
        yaml_emit_val(b, item, indent + 2, 0);
      } else {
        ybuf_puts(b, "- ");
        yaml_emit_scalar(b, item, indent + 2);
      }
    }
    return;
  }
  if (v->kind == MYLANG_YAML_MAP) {
    if (v->map_len == 0) { ybuf_puts(b, "{}"); return; }
    for (int32_t i = 0; i < v->map_len; ++i) {
      if (i > 0 || !inline_first) {
        if (i > 0) ybuf_putc(b, '\n');
        yaml_emit_indent(b, indent);
      }
      yaml_emit_key(b, v->entries[i].key);
      MylangYamlVal* val = v->entries[i].val;
      if ((val->kind == MYLANG_YAML_MAP && val->map_len > 0) ||
          (val->kind == MYLANG_YAML_ARRAY && val->arr_len > 0)) {
        ybuf_puts(b, ":\n");
        yaml_emit_val(b, val, indent + 2, 0);
      } else {
        ybuf_puts(b, ": ");
        yaml_emit_scalar(b, val, indent);
      }
    }
    return;
  }
  yaml_emit_scalar(b, v, indent);
}

char* mylang_yaml_stringify(void* vp) {
  YamlBuf b;
  ybuf_init(&b, 128);
  yaml_emit_val(&b, (MylangYamlVal*)vp, 0, 1);
  ybuf_putc(&b, '\n');
  return b.data;
}

/* ---- JSON Interop ---- */

void* mylang_yaml_to_json(void* vp) {
  MylangYamlVal* v = (MylangYamlVal*)vp;
  if (!v) return mylang_json_null();
  switch (v->kind) {
    case MYLANG_YAML_NULL: return mylang_json_null();
    case MYLANG_YAML_BOOL: return mylang_json_bool(v->bool_v);
    case MYLANG_YAML_INT:
      if (v->int_v >= INT32_MIN && v->int_v <= INT32_MAX) {
        return mylang_json_int((int32_t)v->int_v);
      }
      return mylang_json_float((double)v->int_v);
    case MYLANG_YAML_FLOAT: return mylang_json_float(v->float_v);
    case MYLANG_YAML_STRING: return mylang_json_str(v->str_v ? v->str_v : "");
    case MYLANG_YAML_ARRAY: {
      void* arr = mylang_json_array();
      for (int32_t i = 0; i < v->arr_len; ++i) {
        mylang_json_array_push(arr, mylang_yaml_to_json(v->items[i]));
      }
      return arr;
    }
    case MYLANG_YAML_MAP: {
      void* obj = mylang_json_object();
      for (int32_t i = 0; i < v->map_len; ++i) {
        mylang_json_object_set(obj, v->entries[i].key, mylang_yaml_to_json(v->entries[i].val));
      }
      return obj;
    }
    default: return mylang_json_null();
  }
}

void* mylang_yaml_from_json(void* jp) {
  if (!jp) return mylang_yaml_null();
  int32_t k = mylang_json_kind(jp);
  switch (k) {
    case 0: return mylang_yaml_null();
    case 1: return mylang_yaml_bool(mylang_json_as_bool(jp));
    case 2: {
      double d = mylang_json_as_float(jp);
      double tr = (double)(int64_t)d;
      if (isfinite(d) && d == tr && d >= -9007199254740992.0 && d <= 9007199254740992.0) {
        return mylang_yaml_int((int64_t)d);
      }
      return mylang_yaml_float(d);
    }
    case 3: return mylang_yaml_str(mylang_json_as_str(jp));
    case 4: {
      void* arr = mylang_yaml_array();
      int32_t n = mylang_json_len(jp);
      for (int32_t i = 0; i < n; ++i) {
        mylang_yaml_array_push(arr, mylang_yaml_from_json(mylang_json_at(jp, i)));
      }
      return arr;
    }
    case 5: {
      void* m = mylang_yaml_map();
      int32_t n = mylang_json_len(jp);
      for (int32_t i = 0; i < n; ++i) {
        const char* key = mylang_json_key_at(jp, i);
        mylang_yaml_map_set(m, key, mylang_yaml_from_json(mylang_json_get(jp, key)));
      }
      return m;
    }
    default: return mylang_yaml_null();
  }
}

/* ---- File Helpers ---- */

static char* yaml_read_file_text(const char* path) {
  if (!path || !path[0]) {
    yaml_set_err("empty file path");
    return NULL;
  }
  FILE* f = fopen(path, "rb");
  if (!f) {
    yaml_set_err("cannot open '%s'", path);
    return NULL;
  }
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); yaml_set_err("seek failed"); return NULL; }
  long sz = ftell(f);
  if (sz < 0) { fclose(f); yaml_set_err("tell failed"); return NULL; }
  rewind(f);
  char* buf = (char*)mylang_alloc((size_t)sz + 1);
  if (!buf) { fclose(f); exit(1); }
  size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
  fclose(f);
  buf[got] = '\0';
  return buf;
}

void* mylang_yaml_parse_file(const char* path) {
  g_yaml_err[0] = '\0';
  char* text = yaml_read_file_text(path);
  if (!text) return NULL;
  void* v = mylang_yaml_parse(text);
  mylang_free(text);
  return v;
}

void* mylang_yaml_parse_all_file(const char* path) {
  g_yaml_err[0] = '\0';
  char* text = yaml_read_file_text(path);
  if (!text) return NULL;
  void* v = mylang_yaml_parse_all(text);
  mylang_free(text);
  return v;
}

int32_t mylang_yaml_save_file(const char* path, void* vp) {
  g_yaml_err[0] = '\0';
  if (!path || !path[0]) {
    yaml_set_err("empty file path");
    return 0;
  }
  char* text = mylang_yaml_stringify(vp);
  if (!text) return 0;
  FILE* f = fopen(path, "wb");
  if (!f) {
    mylang_free(text);
    yaml_set_err("cannot write '%s'", path);
    return 0;
  }
  size_t n = strlen(text);
  size_t w = n > 0 ? fwrite(text, 1, n, f) : 0;
  fclose(f);
  mylang_free(text);
  return w == n ? 1 : 0;
}
