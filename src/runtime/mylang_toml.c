/* TOML v1.0 parser, DOM, and serializer for mylang (included by mylang_rt.c). */

#include <ctype.h>
#include <math.h>

typedef enum {
  MYLANG_TOML_NONE = 0,
  MYLANG_TOML_BOOL = 1,
  MYLANG_TOML_INT = 2,
  MYLANG_TOML_FLOAT = 3,
  MYLANG_TOML_STR = 4,
  MYLANG_TOML_ARRAY = 5,
  MYLANG_TOML_TABLE = 6,
  MYLANG_TOML_DATETIME = 7
} MylangTomlKind;

typedef struct MylangTomlVal MylangTomlVal;

typedef struct {
  char* key;
  MylangTomlVal* val;
} MylangTomlKV;

struct MylangTomlVal {
  MylangTomlKind kind;
  int32_t bool_v;
  int64_t int_v;
  double float_v;
  char* str_v;
  MylangTomlVal** items;
  int32_t arr_len;
  int32_t arr_cap;
  MylangTomlKV* entries;
  int32_t tbl_len;
  int32_t tbl_cap;
};

#if defined(_MSC_VER)
static __declspec(thread) char g_toml_err[256] = "";
#else
static _Thread_local char g_toml_err[256] = "";
#endif

static void toml_set_err(int line, const char* msg) {
  if (line > 0)
    snprintf(g_toml_err, sizeof(g_toml_err), "toml: line %d: %s", line,
             msg ? msg : "error");
  else
    snprintf(g_toml_err, sizeof(g_toml_err), "toml: %s", msg ? msg : "error");
}

const char* mylang_toml_last_error(void) { return g_toml_err; }

static MylangTomlVal* toml_new(MylangTomlKind k) {
  MylangTomlVal* v = (MylangTomlVal*)mylang_calloc(1, sizeof(MylangTomlVal));
  if (!v) exit(1);
  v->kind = k;
  return v;
}

static char* toml_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

void mylang_toml_free(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v) return;
  if (v->kind == MYLANG_TOML_STR || v->kind == MYLANG_TOML_DATETIME) {
    mylang_free(v->str_v);
  } else if (v->kind == MYLANG_TOML_ARRAY) {
    for (int32_t i = 0; i < v->arr_len; ++i) mylang_toml_free(v->items[i]);
    mylang_free(v->items);
  } else if (v->kind == MYLANG_TOML_TABLE) {
    for (int32_t i = 0; i < v->tbl_len; ++i) {
      mylang_free(v->entries[i].key);
      mylang_toml_free(v->entries[i].val);
    }
    mylang_free(v->entries);
  }
  mylang_free(v);
}

void* mylang_toml_bool(int32_t b) {
  MylangTomlVal* v = toml_new(MYLANG_TOML_BOOL);
  v->bool_v = b ? 1 : 0;
  return v;
}

void* mylang_toml_int(int64_t n) {
  MylangTomlVal* v = toml_new(MYLANG_TOML_INT);
  v->int_v = n;
  return v;
}

void* mylang_toml_float(double f) {
  MylangTomlVal* v = toml_new(MYLANG_TOML_FLOAT);
  v->float_v = f;
  return v;
}

void* mylang_toml_str(const char* s) {
  if (!s) s = "";
  MylangTomlVal* v = toml_new(MYLANG_TOML_STR);
  v->str_v = toml_strdup_n(s, strlen(s));
  return v;
}

void* mylang_toml_datetime(const char* s) {
  if (!s) s = "";
  MylangTomlVal* v = toml_new(MYLANG_TOML_DATETIME);
  v->str_v = toml_strdup_n(s, strlen(s));
  return v;
}

void* mylang_toml_array(void) { return toml_new(MYLANG_TOML_ARRAY); }
void* mylang_toml_table(void) { return toml_new(MYLANG_TOML_TABLE); }

void mylang_toml_array_push(void* arrp, void* valp) {
  MylangTomlVal* a = (MylangTomlVal*)arrp;
  MylangTomlVal* v = (MylangTomlVal*)valp;
  if (!a || a->kind != MYLANG_TOML_ARRAY || !v) return;
  if (a->arr_len >= a->arr_cap) {
    int32_t ncap = a->arr_cap == 0 ? 4 : (a->arr_cap * 1618 + 999) / 1000;
    if (ncap <= a->arr_cap) ncap = a->arr_cap + 4;
    MylangTomlVal** ni = (MylangTomlVal**)mylang_realloc(
        a->items, (size_t)ncap * sizeof(MylangTomlVal*));
    if (!ni) exit(1);
    a->items = ni;
    a->arr_cap = ncap;
  }
  a->items[a->arr_len++] = v;
}

void mylang_toml_table_set(void* tblp, const char* key, void* valp) {
  MylangTomlVal* t = (MylangTomlVal*)tblp;
  MylangTomlVal* v = (MylangTomlVal*)valp;
  if (!t || t->kind != MYLANG_TOML_TABLE || !key || !v) return;
  for (int32_t i = 0; i < t->tbl_len; ++i) {
    if (strcmp(t->entries[i].key, key) == 0) {
      mylang_toml_free(t->entries[i].val);
      t->entries[i].val = v;
      return;
    }
  }
  if (t->tbl_len >= t->tbl_cap) {
    int32_t ncap = t->tbl_cap == 0 ? 4 : (t->tbl_cap * 1618 + 999) / 1000;
    if (ncap <= t->tbl_cap) ncap = t->tbl_cap + 4;
    MylangTomlKV* ne = (MylangTomlKV*)mylang_realloc(
        t->entries, (size_t)ncap * sizeof(MylangTomlKV));
    if (!ne) exit(1);
    t->entries = ne;
    t->tbl_cap = ncap;
  }
  t->entries[t->tbl_len].key = toml_strdup_n(key, strlen(key));
  t->entries[t->tbl_len].val = v;
  t->tbl_len++;
}

int32_t mylang_toml_table_remove(void* tblp, const char* key) {
  MylangTomlVal* t = (MylangTomlVal*)tblp;
  if (!t || t->kind != MYLANG_TOML_TABLE || !key) return 0;
  for (int32_t i = 0; i < t->tbl_len; ++i) {
    if (strcmp(t->entries[i].key, key) == 0) {
      mylang_free(t->entries[i].key);
      mylang_toml_free(t->entries[i].val);
      for (int32_t j = i + 1; j < t->tbl_len; ++j) {
        t->entries[j - 1] = t->entries[j];
      }
      t->tbl_len--;
      return 1;
    }
  }
  return 0;
}

int32_t mylang_toml_array_set(void* arrp, int32_t idx, void* valp) {
  MylangTomlVal* a = (MylangTomlVal*)arrp;
  MylangTomlVal* v = (MylangTomlVal*)valp;
  if (!a || a->kind != MYLANG_TOML_ARRAY || !v) return 0;
  if (idx < 0) idx += a->arr_len;
  if (idx < 0 || idx >= a->arr_len) return 0;
  if (a->items[idx] != v) {
    mylang_toml_free(a->items[idx]);
    a->items[idx] = v;
  }
  return 1;
}

int32_t mylang_toml_array_remove(void* arrp, int32_t idx) {
  MylangTomlVal* a = (MylangTomlVal*)arrp;
  if (!a || a->kind != MYLANG_TOML_ARRAY) return 0;
  if (idx < 0) idx += a->arr_len;
  if (idx < 0 || idx >= a->arr_len) return 0;
  mylang_toml_free(a->items[idx]);
  for (int32_t j = idx + 1; j < a->arr_len; ++j) {
    a->items[j - 1] = a->items[j];
  }
  a->arr_len--;
  return 1;
}

void mylang_toml_clear(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v) return;
  if (v->kind == MYLANG_TOML_ARRAY) {
    for (int32_t i = 0; i < v->arr_len; ++i) mylang_toml_free(v->items[i]);
    v->arr_len = 0;
  } else if (v->kind == MYLANG_TOML_TABLE) {
    for (int32_t i = 0; i < v->tbl_len; ++i) {
      mylang_free(v->entries[i].key);
      mylang_toml_free(v->entries[i].val);
    }
    v->tbl_len = 0;
  }
}

void* mylang_toml_clone(void* vp) {
  const MylangTomlVal* v = (const MylangTomlVal*)vp;
  if (!v) return NULL;
  switch (v->kind) {
    case MYLANG_TOML_BOOL:
      return mylang_toml_bool(v->bool_v);
    case MYLANG_TOML_INT:
      return mylang_toml_int(v->int_v);
    case MYLANG_TOML_FLOAT:
      return mylang_toml_float(v->float_v);
    case MYLANG_TOML_STR:
      return mylang_toml_str(v->str_v ? v->str_v : "");
    case MYLANG_TOML_DATETIME:
      return mylang_toml_datetime(v->str_v ? v->str_v : "");
    case MYLANG_TOML_ARRAY: {
      void* out = mylang_toml_array();
      for (int32_t i = 0; i < v->arr_len; ++i) {
        mylang_toml_array_push(out, mylang_toml_clone(v->items[i]));
      }
      return out;
    }
    case MYLANG_TOML_TABLE: {
      void* out = mylang_toml_table();
      for (int32_t i = 0; i < v->tbl_len; ++i) {
        mylang_toml_table_set(out, v->entries[i].key,
                              mylang_toml_clone(v->entries[i].val));
      }
      return out;
    }
    default:
      return NULL;
  }
}

void mylang_toml_table_merge(void* dstp, void* srcp) {
  MylangTomlVal* dst = (MylangTomlVal*)dstp;
  const MylangTomlVal* src = (const MylangTomlVal*)srcp;
  if (!dst || !src || dst == src) return;
  if (dst->kind != MYLANG_TOML_TABLE || src->kind != MYLANG_TOML_TABLE) return;
  for (int32_t i = 0; i < src->tbl_len; ++i) {
    mylang_toml_table_set(dst, src->entries[i].key,
                          mylang_toml_clone(src->entries[i].val));
  }
}

int32_t mylang_toml_kind(void* vp) {
  if (!vp) return MYLANG_TOML_NONE;
  return (int32_t)((MylangTomlVal*)vp)->kind;
}

int32_t mylang_toml_as_bool(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v || v->kind != MYLANG_TOML_BOOL) return 0;
  return v->bool_v;
}

int64_t mylang_toml_as_i64(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v) return 0;
  if (v->kind == MYLANG_TOML_INT) return v->int_v;
  if (v->kind == MYLANG_TOML_FLOAT) return (int64_t)v->float_v;
  return 0;
}

int32_t mylang_toml_as_int(void* vp) {
  return (int32_t)mylang_toml_as_i64(vp);
}

double mylang_toml_as_float(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v) return 0.0;
  if (v->kind == MYLANG_TOML_FLOAT) return v->float_v;
  if (v->kind == MYLANG_TOML_INT) return (double)v->int_v;
  return 0.0;
}

const char* mylang_toml_as_str(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v || (v->kind != MYLANG_TOML_STR && v->kind != MYLANG_TOML_DATETIME) ||
      !v->str_v)
    return "";
  return v->str_v;
}

int32_t mylang_toml_len(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v) return 0;
  if (v->kind == MYLANG_TOML_ARRAY) return v->arr_len;
  if (v->kind == MYLANG_TOML_TABLE) return v->tbl_len;
  return 0;
}

void* mylang_toml_at(void* vp, int32_t idx) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v || v->kind != MYLANG_TOML_ARRAY) return NULL;
  if (idx < 0) idx += v->arr_len;
  if (idx < 0 || idx >= v->arr_len) return NULL;
  return v->items[idx];
}

void* mylang_toml_get(void* vp, const char* key) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v || v->kind != MYLANG_TOML_TABLE || !key) return NULL;
  for (int32_t i = 0; i < v->tbl_len; ++i) {
    if (strcmp(v->entries[i].key, key) == 0) return v->entries[i].val;
  }
  return NULL;
}

int32_t mylang_toml_has(void* vp, const char* key) {
  return mylang_toml_get(vp, key) != NULL ? 1 : 0;
}

const char* mylang_toml_key_at(void* vp, int32_t idx) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  if (!v || v->kind != MYLANG_TOML_TABLE) return "";
  if (idx < 0) idx += v->tbl_len;
  if (idx < 0 || idx >= v->tbl_len) return "";
  return v->entries[idx].key;
}

int32_t mylang_toml_equals(void* ap, void* bp) {
  const MylangTomlVal* a = (const MylangTomlVal*)ap;
  const MylangTomlVal* b = (const MylangTomlVal*)bp;
  if (a == b) return 1;
  if (!a || !b) return 0;
  if (a->kind != b->kind) return 0;
  switch (a->kind) {
    case MYLANG_TOML_NONE:
      return 1;
    case MYLANG_TOML_BOOL:
      return a->bool_v == b->bool_v ? 1 : 0;
    case MYLANG_TOML_INT:
      return a->int_v == b->int_v ? 1 : 0;
    case MYLANG_TOML_FLOAT:
      return a->float_v == b->float_v ? 1 : 0;
    case MYLANG_TOML_STR:
    case MYLANG_TOML_DATETIME: {
      const char* sa = a->str_v ? a->str_v : "";
      const char* sb = b->str_v ? b->str_v : "";
      return strcmp(sa, sb) == 0 ? 1 : 0;
    }
    case MYLANG_TOML_ARRAY:
      if (a->arr_len != b->arr_len) return 0;
      for (int32_t i = 0; i < a->arr_len; ++i) {
        if (!mylang_toml_equals(a->items[i], b->items[i])) return 0;
      }
      return 1;
    case MYLANG_TOML_TABLE:
      if (a->tbl_len != b->tbl_len) return 0;
      for (int32_t i = 0; i < a->tbl_len; ++i) {
        void* bv = mylang_toml_get((void*)b, a->entries[i].key);
        if (!bv || !mylang_toml_equals(a->entries[i].val, bv)) return 0;
      }
      return 1;
    default:
      return 0;
  }
}

void* mylang_toml_get_path(void* vp, const char* path) {
  MylangTomlVal* cur = (MylangTomlVal*)vp;
  if (!cur || !path || !path[0]) return cur;
  const char* p = path;
  while (*p && cur) {
    const char* dot = strchr(p, '.');
    size_t klen = dot ? (size_t)(dot - p) : strlen(p);
    if (cur->kind == MYLANG_TOML_TABLE) {
      MylangTomlVal* next = NULL;
      for (int32_t i = 0; i < cur->tbl_len; ++i) {
        if (strlen(cur->entries[i].key) == klen &&
            memcmp(cur->entries[i].key, p, klen) == 0) {
          next = cur->entries[i].val;
          break;
        }
      }
      cur = next;
    } else if (cur->kind == MYLANG_TOML_ARRAY) {
      if (klen == 0 || klen > 16) return NULL;
      char buf[20];
      memcpy(buf, p, klen);
      buf[klen] = '\0';
      char* endp = NULL;
      long idx = strtol(buf, &endp, 10);
      if (!endp || *endp != '\0') return NULL;
      cur = (MylangTomlVal*)mylang_toml_at(cur, (int32_t)idx);
    } else {
      return NULL;
    }
    if (!dot) break;
    p = dot + 1;
  }
  return cur;
}

/* ---- TOML Parser ---- */

typedef struct {
  const char* s;
  size_t pos;
  size_t len;
  int line;
  int err;
  int depth;
} TomlParser;

static char tp_peek(const TomlParser* p) {
  return p->pos < p->len ? p->s[p->pos] : '\0';
}

static char tp_peek_at(const TomlParser* p, size_t off) {
  return (p->pos + off < p->len) ? p->s[p->pos + off] : '\0';
}

static char tp_adv(TomlParser* p) {
  if (p->pos >= p->len) return '\0';
  char c = p->s[p->pos++];
  if (c == '\n') p->line++;
  return c;
}

static void tp_skip_ws(TomlParser* p) {
  while (p->pos < p->len && (p->s[p->pos] == ' ' || p->s[p->pos] == '\t'))
    p->pos++;
}

static void tp_skip_ws_nl_comments(TomlParser* p) {
  for (;;) {
    while (p->pos < p->len) {
      char c = p->s[p->pos];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        tp_adv(p);
      } else if (c == '#') {
        while (p->pos < p->len && p->s[p->pos] != '\n') p->pos++;
      } else {
        break;
      }
    }
    break;
  }
}

static int tp_skip_eol(TomlParser* p) {
  tp_skip_ws(p);
  if (tp_peek(p) == '#') {
    while (p->pos < p->len && p->s[p->pos] != '\n') p->pos++;
  }
  if (p->pos >= p->len) return 1;
  if (p->s[p->pos] == '\r') p->pos++;
  if (p->pos < p->len && p->s[p->pos] == '\n') {
    tp_adv(p);
    return 1;
  }
  return 0;
}

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} TomlBuf;

static void tb_push(TomlBuf* b, char c) {
  if (b->len + 2 > b->cap) {
    size_t ncap = b->cap == 0 ? 32 : (b->cap * 1618 + 999) / 1000;
    if (ncap <= b->cap) ncap = b->cap + 16;
    char* nd = (char*)mylang_realloc(b->data, ncap);
    if (!nd) exit(1);
    b->data = nd;
    b->cap = ncap;
  }
  b->data[b->len++] = c;
  b->data[b->len] = '\0';
}

static void tb_append(TomlBuf* b, const char* s, size_t n) {
  for (size_t i = 0; i < n; ++i) tb_push(b, s[i]);
}

static void tb_append_cstr(TomlBuf* b, const char* s) {
  tb_append(b, s, strlen(s));
}

static void tb_append_utf8(TomlBuf* b, uint32_t cp) {
  if (cp < 0x80) {
    tb_push(b, (char)cp);
  } else if (cp < 0x800) {
    tb_push(b, (char)(0xC0 | (cp >> 6)));
    tb_push(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    tb_push(b, (char)(0xE0 | (cp >> 12)));
    tb_push(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    tb_push(b, (char)(0x80 | (cp & 0x3F)));
  } else {
    tb_push(b, (char)(0xF0 | (cp >> 18)));
    tb_push(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
    tb_push(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    tb_push(b, (char)(0x80 | (cp & 0x3F)));
  }
}

static int tp_hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static int tp_parse_escape(TomlParser* p, TomlBuf* b) {
  char esc = tp_adv(p);
  switch (esc) {
    case 'b': tb_push(b, '\b'); return 1;
    case 't': tb_push(b, '\t'); return 1;
    case 'n': tb_push(b, '\n'); return 1;
    case 'f': tb_push(b, '\f'); return 1;
    case 'r': tb_push(b, '\r'); return 1;
    case '"': tb_push(b, '"'); return 1;
    case '\\': tb_push(b, '\\'); return 1;
    case 'u':
    case 'U': {
      int ndig = (esc == 'u') ? 4 : 8;
      uint32_t cp = 0;
      for (int i = 0; i < ndig; ++i) {
        int hv = tp_hex_val(tp_adv(p));
        if (hv < 0) {
          toml_set_err(p->line, "invalid unicode escape");
          p->err = 1;
          return 0;
        }
        cp = (cp << 4) | (uint32_t)hv;
      }
      tb_append_utf8(b, cp);
      return 1;
    }
    default:
      toml_set_err(p->line, "invalid escape sequence");
      p->err = 1;
      return 0;
  }
}

static char* tp_parse_string(TomlParser* p) {
  char q = tp_peek(p);
  int multiline = (tp_peek_at(p, 1) == q && tp_peek_at(p, 2) == q);
  if (multiline) {
    tp_adv(p);
    tp_adv(p);
    tp_adv(p);
    if (tp_peek(p) == '\r' && tp_peek_at(p, 1) == '\n') {
      tp_adv(p);
      tp_adv(p);
    } else if (tp_peek(p) == '\n') {
      tp_adv(p);
    }
  } else {
    tp_adv(p);
  }
  TomlBuf b = {NULL, 0, 0};
  tb_push(&b, '\0');
  b.len = 0;
  while (p->pos < p->len) {
    char c = tp_peek(p);
    if (multiline) {
      if (c == q && tp_peek_at(p, 1) == q && tp_peek_at(p, 2) == q) {
        tp_adv(p);
        tp_adv(p);
        tp_adv(p);
        return b.data;
      }
    } else {
      if (c == q) {
        tp_adv(p);
        return b.data;
      }
      if (c == '\n' || c == '\r') {
        mylang_free(b.data);
        toml_set_err(p->line, "unterminated string literal");
        p->err = 1;
        return NULL;
      }
    }
    if (q == '"' && c == '\\') {
      tp_adv(p);
      if (multiline &&
          (tp_peek(p) == '\n' ||
           (tp_peek(p) == '\r' && tp_peek_at(p, 1) == '\n'))) {
        while (p->pos < p->len &&
               (p->s[p->pos] == ' ' || p->s[p->pos] == '\t' ||
                p->s[p->pos] == '\r' || p->s[p->pos] == '\n'))
          tp_adv(p);
        continue;
      }
      if (!tp_parse_escape(p, &b)) {
        mylang_free(b.data);
        return NULL;
      }
    } else {
      tb_push(&b, tp_adv(p));
    }
  }
  mylang_free(b.data);
  toml_set_err(p->line, "unterminated string literal");
  p->err = 1;
  return NULL;
}

static int is_bare_key_char(char c) {
  return isalnum((unsigned char)c) || c == '_' || c == '-';
}

static char* tp_parse_single_key(TomlParser* p) {
  tp_skip_ws(p);
  char c = tp_peek(p);
  if (c == '"' || c == '\'') return tp_parse_string(p);
  size_t start = p->pos;
  while (p->pos < p->len && is_bare_key_char(p->s[p->pos])) p->pos++;
  if (p->pos == start) {
    toml_set_err(p->line, "expected key");
    p->err = 1;
    return NULL;
  }
  return toml_strdup_n(p->s + start, p->pos - start);
}

typedef struct {
  char** parts;
  int count;
  int cap;
} KeyPath;

static void kp_free(KeyPath* kp) {
  for (int i = 0; i < kp->count; ++i) mylang_free(kp->parts[i]);
  mylang_free(kp->parts);
  kp->parts = NULL;
  kp->count = kp->cap = 0;
}

static int tp_parse_key_path(TomlParser* p, KeyPath* kp) {
  kp->parts = NULL;
  kp->count = kp->cap = 0;
  for (;;) {
    char* k = tp_parse_single_key(p);
    if (!k) {
      kp_free(kp);
      return 0;
    }
    if (kp->count >= kp->cap) {
      int ncap = kp->cap == 0 ? 4 : kp->cap * 2;
      char** np = (char**)mylang_realloc(kp->parts, (size_t)ncap * sizeof(char*));
      if (!np) exit(1);
      kp->parts = np;
      kp->cap = ncap;
    }
    kp->parts[kp->count++] = k;
    tp_skip_ws(p);
    if (tp_peek(p) == '.') {
      tp_adv(p);
      continue;
    }
    break;
  }
  return 1;
}

static MylangTomlVal* tp_parse_value(TomlParser* p);

static MylangTomlVal* tp_ensure_table_path(MylangTomlVal* cur, const KeyPath* kp,
                                           int up_to, int line) {
  for (int i = 0; i < up_to; ++i) {
    MylangTomlVal* next = (MylangTomlVal*)mylang_toml_get(cur, kp->parts[i]);
    if (!next) {
      next = (MylangTomlVal*)mylang_toml_table();
      mylang_toml_table_set(cur, kp->parts[i], next);
    } else if (next->kind == MYLANG_TOML_ARRAY && next->arr_len > 0 &&
               next->items[next->arr_len - 1]->kind == MYLANG_TOML_TABLE) {
      next = next->items[next->arr_len - 1];
    } else if (next->kind != MYLANG_TOML_TABLE) {
      toml_set_err(line, "key conflicts with non-table value");
      return NULL;
    }
    cur = next;
  }
  return cur;
}

static MylangTomlVal* tp_parse_array(TomlParser* p) {
  tp_adv(p);  // '['
  if (++p->depth > 256) {
    toml_set_err(p->line, "maximum nesting depth exceeded");
    p->err = 1;
    return NULL;
  }
  MylangTomlVal* arr = (MylangTomlVal*)mylang_toml_array();
  for (;;) {
    tp_skip_ws_nl_comments(p);
    if (tp_peek(p) == ']') {
      tp_adv(p);
      p->depth--;
      return arr;
    }
    MylangTomlVal* elem = tp_parse_value(p);
    if (!elem) {
      mylang_toml_free(arr);
      return NULL;
    }
    mylang_toml_array_push(arr, elem);
    tp_skip_ws_nl_comments(p);
    if (tp_peek(p) == ',') {
      tp_adv(p);
      continue;
    }
    if (tp_peek(p) == ']') {
      tp_adv(p);
      p->depth--;
      return arr;
    }
    mylang_toml_free(arr);
    toml_set_err(p->line, "expected ',' or ']' in array");
    p->err = 1;
    return NULL;
  }
}

static MylangTomlVal* tp_parse_inline_table(TomlParser* p) {
  tp_adv(p);  // '{'
  if (++p->depth > 256) {
    toml_set_err(p->line, "maximum nesting depth exceeded");
    p->err = 1;
    return NULL;
  }
  MylangTomlVal* tbl = (MylangTomlVal*)mylang_toml_table();
  tp_skip_ws(p);
  if (tp_peek(p) == '}') {
    tp_adv(p);
    p->depth--;
    return tbl;
  }
  for (;;) {
    KeyPath kp;
    if (!tp_parse_key_path(p, &kp)) {
      mylang_toml_free(tbl);
      return NULL;
    }
    tp_skip_ws(p);
    if (tp_peek(p) != '=') {
      kp_free(&kp);
      mylang_toml_free(tbl);
      toml_set_err(p->line, "expected '=' in inline table");
      p->err = 1;
      return NULL;
    }
    tp_adv(p);
    MylangTomlVal* val = tp_parse_value(p);
    if (!val) {
      kp_free(&kp);
      mylang_toml_free(tbl);
      return NULL;
    }
    MylangTomlVal* dst = tp_ensure_table_path(tbl, &kp, kp.count - 1, p->line);
    if (!dst) {
      kp_free(&kp);
      mylang_toml_free(val);
      mylang_toml_free(tbl);
      p->err = 1;
      return NULL;
    }
    mylang_toml_table_set(dst, kp.parts[kp.count - 1], val);
    kp_free(&kp);
    tp_skip_ws(p);
    if (tp_peek(p) == ',') {
      tp_adv(p);
      tp_skip_ws(p);
      if (tp_peek(p) == '}') {
        tp_adv(p);
        p->depth--;
        return tbl;
      }
      continue;
    }
    if (tp_peek(p) == '}') {
      tp_adv(p);
      p->depth--;
      return tbl;
    }
    mylang_toml_free(tbl);
    toml_set_err(p->line, "expected ',' or '}' in inline table");
    p->err = 1;
    return NULL;
  }
}

static int tp_is_digits(const char* s, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (s[i] < '0' || s[i] > '9') return 0;
  }
  return n > 0;
}

static int tp_is_iso_time(const char* s, size_t n, size_t* out_consumed) {
  /* HH:MM:SS(.frac)? */
  if (n < 8) return 0;
  if (!tp_is_digits(s, 2) || s[2] != ':' || !tp_is_digits(s + 3, 2) ||
      s[5] != ':' || !tp_is_digits(s + 6, 2))
    return 0;
  size_t pos = 8;
  if (pos < n && s[pos] == '.') {
    pos++;
    size_t fstart = pos;
    while (pos < n && s[pos] >= '0' && s[pos] <= '9') pos++;
    if (pos == fstart) return 0;
  }
  if (out_consumed) *out_consumed = pos;
  return 1;
}

static int tp_is_iso_datetime(const char* s, size_t n) {
  /* Local time: HH:MM:SS(.frac)? */
  size_t tpos = 0;
  if (tp_is_iso_time(s, n, &tpos) && tpos == n) return 1;
  /* Date: YYYY-MM-DD */
  if (n < 10) return 0;
  if (!tp_is_digits(s, 4) || s[4] != '-' || !tp_is_digits(s + 5, 2) ||
      s[7] != '-' || !tp_is_digits(s + 8, 2))
    return 0;
  if (n == 10) return 1;
  /* DateTime: YYYY-MM-DD[Tt ]HH:MM:SS(.frac)?([Zz]|[+-]HH:MM)? */
  if (s[10] != 'T' && s[10] != 't' && s[10] != ' ') return 0;
  if (!tp_is_iso_time(s + 11, n - 11, &tpos)) return 0;
  size_t pos = 11 + tpos;
  if (pos == n) return 1;
  if (pos + 1 == n && (s[pos] == 'Z' || s[pos] == 'z')) return 1;
  if (pos + 6 == n && (s[pos] == '+' || s[pos] == '-') &&
      tp_is_digits(s + pos + 1, 2) && s[pos + 3] == ':' &&
      tp_is_digits(s + pos + 4, 2))
    return 1;
  return 0;
}

static MylangTomlVal* tp_parse_scalar(TomlParser* p) {
  size_t start = p->pos;
  while (p->pos < p->len) {
    char c = p->s[p->pos];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#' ||
        c == ',' || c == ']' || c == '}')
      break;
    p->pos++;
  }
  size_t n = p->pos - start;
  if (n == 0) {
    toml_set_err(p->line, "expected value");
    p->err = 1;
    return NULL;
  }
  const char* tok = p->s + start;
  if (n == 4 && memcmp(tok, "true", 4) == 0) return (MylangTomlVal*)mylang_toml_bool(1);
  if (n == 5 && memcmp(tok, "false", 5) == 0) return (MylangTomlVal*)mylang_toml_bool(0);
  if ((n == 3 && memcmp(tok, "inf", 3) == 0) ||
      (n == 4 && memcmp(tok, "+inf", 4) == 0))
    return (MylangTomlVal*)mylang_toml_float(INFINITY);
  if (n == 4 && memcmp(tok, "-inf", 4) == 0)
    return (MylangTomlVal*)mylang_toml_float(-INFINITY);
  if ((n == 3 && memcmp(tok, "nan", 3) == 0) ||
      (n == 4 && (memcmp(tok, "+nan", 4) == 0 || memcmp(tok, "-nan", 4) == 0)))
    return (MylangTomlVal*)mylang_toml_float(NAN);

  /* Handle TOML space-separated datetime (e.g., 2026-12-14 09:30:00Z) */
  if (n == 10 && p->pos + 9 <= p->len && p->s[p->pos] == ' ' &&
      tp_is_iso_datetime(tok, 10) &&
      tp_is_digits(p->s + p->pos + 1, 2) && p->s[p->pos + 3] == ':') {
    p->pos++;
    while (p->pos < p->len) {
      char c = p->s[p->pos];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#' ||
          c == ',' || c == ']' || c == '}')
        break;
      p->pos++;
    }
    n = p->pos - start;
  }
  if (tp_is_iso_datetime(tok, n)) {
    MylangTomlVal* v = toml_new(MYLANG_TOML_DATETIME);
    v->str_v = toml_strdup_n(tok, n);
    return v;
  }
  /* Strip underscores into clean buffer */
  char clean[128];
  size_t clen = 0;
  for (size_t i = 0; i < n && clen + 1 < sizeof(clean); ++i) {
    if (tok[i] != '_') clean[clen++] = tok[i];
  }
  clean[clen] = '\0';

  if (clen > 2 && clean[0] == '0' &&
      (clean[1] == 'x' || clean[1] == 'X' || clean[1] == 'o' ||
       clean[1] == 'O' || clean[1] == 'b' || clean[1] == 'B')) {
    int base = (clean[1] == 'x' || clean[1] == 'X') ? 16
               : (clean[1] == 'o' || clean[1] == 'O') ? 8
                                                      : 2;
    char* endp = NULL;
    errno = 0;
    long long v = strtoll(clean + 2, &endp, base);
    if (errno == 0 && endp && *endp == '\0' && endp != clean + 2)
      return (MylangTomlVal*)mylang_toml_int((int64_t)v);
  }

  int has_float_ch = 0;
  for (size_t i = 0; i < clen; ++i) {
    if (clean[i] == '.' || clean[i] == 'e' || clean[i] == 'E') {
      has_float_ch = 1;
      break;
    }
  }
  if (!has_float_ch) {
    char* endp = NULL;
    errno = 0;
    long long v = strtoll(clean, &endp, 10);
    if (errno == 0 && endp && *endp == '\0' && endp != clean)
      return (MylangTomlVal*)mylang_toml_int((int64_t)v);
  }
  {
    char* endp = NULL;
    errno = 0;
    double d = strtod(clean, &endp);
    if (errno == 0 && endp && *endp == '\0' && endp != clean)
      return (MylangTomlVal*)mylang_toml_float(d);
  }
  toml_set_err(p->line, "invalid scalar value");
  p->err = 1;
  return NULL;
}

static MylangTomlVal* tp_parse_value(TomlParser* p) {
  tp_skip_ws(p);
  char c = tp_peek(p);
  if (c == '"' || c == '\'') {
    char* s = tp_parse_string(p);
    if (!s) return NULL;
    MylangTomlVal* v = toml_new(MYLANG_TOML_STR);
    v->str_v = s;
    return v;
  }
  if (c == '[') return tp_parse_array(p);
  if (c == '{') return tp_parse_inline_table(p);
  return tp_parse_scalar(p);
}

void* mylang_toml_parse(const char* text) {
  g_toml_err[0] = '\0';
  if (!text) text = "";
  size_t tlen = strlen(text);
  if (tlen >= 3 && (unsigned char)text[0] == 0xEF &&
      (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
    text += 3;
    tlen -= 3;
  }
  TomlParser p = {text, 0, tlen, 1, 0, 0};
  MylangTomlVal* root = (MylangTomlVal*)mylang_toml_table();
  MylangTomlVal* cur = root;

  for (;;) {
    tp_skip_ws_nl_comments(&p);
    if (p.pos >= p.len) break;
    char c = tp_peek(&p);

    if (c == '[') {
      int is_arr_tbl = (tp_peek_at(&p, 1) == '[');
      tp_adv(&p);
      if (is_arr_tbl) tp_adv(&p);
      KeyPath kp;
      if (!tp_parse_key_path(&p, &kp)) {
        mylang_toml_free(root);
        return NULL;
      }
      tp_skip_ws(&p);
      if (is_arr_tbl) {
        if (tp_peek(&p) != ']' || tp_peek_at(&p, 1) != ']') {
          kp_free(&kp);
          mylang_toml_free(root);
          toml_set_err(p.line, "expected ']]' after array-of-tables header");
          return NULL;
        }
        tp_adv(&p);
        tp_adv(&p);
      } else {
        if (tp_peek(&p) != ']') {
          kp_free(&kp);
          mylang_toml_free(root);
          toml_set_err(p.line, "expected ']' after table header");
          return NULL;
        }
        tp_adv(&p);
      }
      if (!tp_skip_eol(&p)) {
        kp_free(&kp);
        mylang_toml_free(root);
        toml_set_err(p.line, "unexpected trailing characters after table header");
        return NULL;
      }
      MylangTomlVal* parent =
          tp_ensure_table_path(root, &kp, kp.count - 1, p.line);
      if (!parent) {
        kp_free(&kp);
        mylang_toml_free(root);
        return NULL;
      }
      const char* last = kp.parts[kp.count - 1];
      if (is_arr_tbl) {
        MylangTomlVal* arr = (MylangTomlVal*)mylang_toml_get(parent, last);
        if (!arr) {
          arr = (MylangTomlVal*)mylang_toml_array();
          mylang_toml_table_set(parent, last, arr);
        } else if (arr->kind != MYLANG_TOML_ARRAY) {
          kp_free(&kp);
          mylang_toml_free(root);
          toml_set_err(p.line, "array-of-tables conflicts with non-array key");
          return NULL;
        }
        MylangTomlVal* item = (MylangTomlVal*)mylang_toml_table();
        mylang_toml_array_push(arr, item);
        cur = item;
      } else {
        MylangTomlVal* tbl = (MylangTomlVal*)mylang_toml_get(parent, last);
        if (!tbl) {
          tbl = (MylangTomlVal*)mylang_toml_table();
          mylang_toml_table_set(parent, last, tbl);
        } else if (tbl->kind != MYLANG_TOML_TABLE) {
          kp_free(&kp);
          mylang_toml_free(root);
          toml_set_err(p.line, "table header conflicts with non-table key");
          return NULL;
        }
        cur = tbl;
      }
      kp_free(&kp);
      continue;
    }

    KeyPath kp;
    if (!tp_parse_key_path(&p, &kp)) {
      mylang_toml_free(root);
      return NULL;
    }
    tp_skip_ws(&p);
    if (tp_peek(&p) != '=') {
      kp_free(&kp);
      mylang_toml_free(root);
      toml_set_err(p.line, "expected '=' after key");
      return NULL;
    }
    tp_adv(&p);
    MylangTomlVal* val = tp_parse_value(&p);
    if (!val) {
      kp_free(&kp);
      mylang_toml_free(root);
      return NULL;
    }
    if (!tp_skip_eol(&p)) {
      kp_free(&kp);
      mylang_toml_free(val);
      mylang_toml_free(root);
      toml_set_err(p.line, "unexpected trailing characters after value");
      return NULL;
    }
    MylangTomlVal* dst = tp_ensure_table_path(cur, &kp, kp.count - 1, p.line);
    if (!dst) {
      kp_free(&kp);
      mylang_toml_free(val);
      mylang_toml_free(root);
      return NULL;
    }
    mylang_toml_table_set(dst, kp.parts[kp.count - 1], val);
    kp_free(&kp);
  }
  return root;
}

/* ---- TOML Serializer ---- */

static int toml_is_bare_key(const char* k) {
  if (!k || !k[0]) return 0;
  for (const char* p = k; *p; ++p) {
    if (!is_bare_key_char(*p)) return 0;
  }
  return 1;
}

static void toml_emit_str(TomlBuf* b, const char* s) {
  tb_push(b, '"');
  for (const char* p = s ? s : ""; *p; ++p) {
    unsigned char ch = (unsigned char)*p;
    if (ch == '"') tb_append_cstr(b, "\\\"");
    else if (ch == '\\') tb_append_cstr(b, "\\\\");
    else if (ch == '\b') tb_append_cstr(b, "\\b");
    else if (ch == '\f') tb_append_cstr(b, "\\f");
    else if (ch == '\n') tb_append_cstr(b, "\\n");
    else if (ch == '\r') tb_append_cstr(b, "\\r");
    else if (ch == '\t') tb_append_cstr(b, "\\t");
    else if (ch < 0x20) {
      char ubuf[8];
      snprintf(ubuf, sizeof(ubuf), "\\u%04x", (unsigned)ch);
      tb_append_cstr(b, ubuf);
    } else tb_push(b, (char)ch);
  }
  tb_push(b, '"');
}

static void toml_emit_key(TomlBuf* b, const char* k) {
  if (toml_is_bare_key(k))
    tb_append_cstr(b, k);
  else
    toml_emit_str(b, k);
}

static void toml_emit_inline_val(TomlBuf* b, const MylangTomlVal* v);

static void toml_emit_inline_val(TomlBuf* b, const MylangTomlVal* v) {
  if (!v) return;
  char num[64];
  switch (v->kind) {
    case MYLANG_TOML_BOOL:
      tb_append_cstr(b, v->bool_v ? "true" : "false");
      break;
    case MYLANG_TOML_INT:
      snprintf(num, sizeof(num), "%lld", (long long)v->int_v);
      tb_append_cstr(b, num);
      break;
    case MYLANG_TOML_FLOAT:
      if (isnan(v->float_v)) {
        tb_append_cstr(b, "nan");
      } else if (isinf(v->float_v)) {
        tb_append_cstr(b, signbit(v->float_v) ? "-inf" : "inf");
      } else {
        snprintf(num, sizeof(num), "%.15g", v->float_v);
        tb_append_cstr(b, num);
        if (!strchr(num, '.') && !strchr(num, 'e') && !strchr(num, 'E'))
          tb_append_cstr(b, ".0");
      }
      break;
    case MYLANG_TOML_STR:
      toml_emit_str(b, v->str_v);
      break;
    case MYLANG_TOML_DATETIME:
      tb_append_cstr(b, v->str_v ? v->str_v : "");
      break;
    case MYLANG_TOML_ARRAY:
      tb_push(b, '[');
      for (int32_t i = 0; i < v->arr_len; ++i) {
        if (i > 0) tb_append_cstr(b, ", ");
        toml_emit_inline_val(b, v->items[i]);
      }
      tb_push(b, ']');
      break;
    case MYLANG_TOML_TABLE:
      tb_append_cstr(b, "{ ");
      for (int32_t i = 0; i < v->tbl_len; ++i) {
        if (i > 0) tb_append_cstr(b, ", ");
        toml_emit_key(b, v->entries[i].key);
        tb_append_cstr(b, " = ");
        toml_emit_inline_val(b, v->entries[i].val);
      }
      tb_append_cstr(b, " }");
      break;
    default:
      break;
  }
}

static int toml_is_array_of_tables(const MylangTomlVal* v) {
  if (!v || v->kind != MYLANG_TOML_ARRAY || v->arr_len == 0) return 0;
  for (int32_t i = 0; i < v->arr_len; ++i) {
    if (v->items[i]->kind != MYLANG_TOML_TABLE) return 0;
  }
  return 1;
}

static void toml_emit_table(TomlBuf* b, const MylangTomlVal* t,
                            const char* prefix) {
  /* Emit scalar/array entries first */
  for (int32_t i = 0; i < t->tbl_len; ++i) {
    const MylangTomlVal* v = t->entries[i].val;
    if (v->kind == MYLANG_TOML_TABLE || toml_is_array_of_tables(v)) continue;
    toml_emit_key(b, t->entries[i].key);
    tb_append_cstr(b, " = ");
    toml_emit_inline_val(b, v);
    tb_push(b, '\n');
  }
  /* Emit subtables and arrays of tables */
  for (int32_t i = 0; i < t->tbl_len; ++i) {
    const MylangTomlVal* v = t->entries[i].val;
    if (v->kind != MYLANG_TOML_TABLE && !toml_is_array_of_tables(v)) continue;
    TomlBuf subp = {NULL, 0, 0};
    if (prefix && prefix[0]) {
      tb_append_cstr(&subp, prefix);
      tb_push(&subp, '.');
    }
    toml_emit_key(&subp, t->entries[i].key);
    if (v->kind == MYLANG_TOML_TABLE) {
      if (b->len > 0) tb_push(b, '\n');
      tb_push(b, '[');
      tb_append_cstr(b, subp.data);
      tb_append_cstr(b, "]\n");
      toml_emit_table(b, v, subp.data);
    } else {
      for (int32_t j = 0; j < v->arr_len; ++j) {
        if (b->len > 0) tb_push(b, '\n');
        tb_append_cstr(b, "[[");
        tb_append_cstr(b, subp.data);
        tb_append_cstr(b, "]]\n");
        toml_emit_table(b, v->items[j], subp.data);
      }
    }
    mylang_free(subp.data);
  }
}

char* mylang_toml_stringify(void* vp) {
  MylangTomlVal* v = (MylangTomlVal*)vp;
  TomlBuf b = {NULL, 0, 0};
  tb_push(&b, '\0');
  b.len = 0;
  if (!v) return b.data;
  if (v->kind == MYLANG_TOML_TABLE)
    toml_emit_table(&b, v, "");
  else
    toml_emit_inline_val(&b, v);
  return b.data;
}

void* mylang_toml_parse_file(const char* path) {
  if (!path) {
    snprintf(g_toml_err, sizeof(g_toml_err), "null path");
    return NULL;
  }
  char* text = (char*)mylang_fs_read_text(path);
  if (!text) {
    snprintf(g_toml_err, sizeof(g_toml_err), "cannot read '%s': %s", path,
             mylang_fs_last_error());
    return NULL;
  }
  void* v = mylang_toml_parse(text);
  free(text);
  return v;
}

int32_t mylang_toml_save_file(const char* path, void* vp) {
  g_toml_err[0] = '\0';
  if (!path || !path[0]) {
    snprintf(g_toml_err, sizeof(g_toml_err), "empty file path");
    return 0;
  }
  char* text = mylang_toml_stringify(vp);
  if (!text) return 0;
  FILE* fp = fopen(path, "wb");
  if (!fp) {
    mylang_free(text);
    snprintf(g_toml_err, sizeof(g_toml_err), "cannot open '%s' for writing",
             path);
    return 0;
  }
  size_t n = strlen(text);
  size_t nw = n > 0 ? fwrite(text, 1, n, fp) : 0;
  int ok = (nw == n) && (fclose(fp) == 0);
  mylang_free(text);
  if (!ok) {
    snprintf(g_toml_err, sizeof(g_toml_err), "cannot write '%s'", path);
    return 0;
  }
  return 1;
}
