/* ---- RFC 8259 JSON parser, DOM, and serializer (included by mylang_rt.c) ---- */

#include <math.h>

enum {
  MYLANG_JSON_NULL = 0,
  MYLANG_JSON_BOOL = 1,
  MYLANG_JSON_NUMBER = 2,
  MYLANG_JSON_STRING = 3,
  MYLANG_JSON_ARRAY = 4,
  MYLANG_JSON_OBJECT = 5
};

typedef struct MylangJson MylangJson;

typedef struct {
  char* key;
  MylangJson* val;
} MylangJsonPair;

struct MylangJson {
  int32_t kind;
  int32_t bool_val;
  double num_val;
  char* str_val;
  int32_t len;
  int32_t cap;
  MylangJson** elems;     /* MYLANG_JSON_ARRAY */
  MylangJsonPair* pairs;  /* MYLANG_JSON_OBJECT */
};

static char g_mylang_json_err[256] = "";

const char* mylang_json_last_error(void) { return g_mylang_json_err; }

static char* mylang_json_strdup(const char* s, size_t n) {
  char* out = (char*)malloc(n + 1);
  if (!out) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  if (n > 0 && s) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static MylangJson* mylang_json_alloc(int32_t kind) {
  MylangJson* v = (MylangJson*)calloc(1, sizeof(MylangJson));
  if (!v) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  v->kind = kind;
  return v;
}

void mylang_json_free(void* vp) {
  MylangJson* v = (MylangJson*)vp;
  if (!v) return;
  if (v->kind == MYLANG_JSON_STRING) {
    free(v->str_val);
  } else if (v->kind == MYLANG_JSON_ARRAY) {
    for (int32_t i = 0; i < v->len; ++i) mylang_json_free(v->elems[i]);
    free(v->elems);
  } else if (v->kind == MYLANG_JSON_OBJECT) {
    for (int32_t i = 0; i < v->len; ++i) {
      free(v->pairs[i].key);
      mylang_json_free(v->pairs[i].val);
    }
    free(v->pairs);
  }
  free(v);
}

void* mylang_json_null(void) { return mylang_json_alloc(MYLANG_JSON_NULL); }

void* mylang_json_bool(int32_t b) {
  MylangJson* v = mylang_json_alloc(MYLANG_JSON_BOOL);
  v->bool_val = b ? 1 : 0;
  return v;
}

void* mylang_json_int(int32_t n) {
  MylangJson* v = mylang_json_alloc(MYLANG_JSON_NUMBER);
  v->num_val = (double)n;
  return v;
}

void* mylang_json_float(double f) {
  MylangJson* v = mylang_json_alloc(MYLANG_JSON_NUMBER);
  v->num_val = f;
  return v;
}

void* mylang_json_str(const char* s) {
  MylangJson* v = mylang_json_alloc(MYLANG_JSON_STRING);
  size_t n = s ? strlen(s) : 0;
  v->str_val = mylang_json_strdup(s ? s : "", n);
  return v;
}

void* mylang_json_array(void) { return mylang_json_alloc(MYLANG_JSON_ARRAY); }

void* mylang_json_object(void) { return mylang_json_alloc(MYLANG_JSON_OBJECT); }

void mylang_json_array_push(void* arrp, void* valp) {
  MylangJson* a = (MylangJson*)arrp;
  if (!a || a->kind != MYLANG_JSON_ARRAY || !valp) return;
  if (a->len + 1 > a->cap) {
    int32_t ncap = mylang_grow_cap(a->cap, a->len + 1);
    MylangJson** next =
        (MylangJson**)realloc(a->elems, (size_t)ncap * sizeof(MylangJson*));
    if (!next) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    a->elems = next;
    a->cap = ncap;
  }
  a->elems[a->len++] = (MylangJson*)valp;
}

void mylang_json_object_set(void* objp, const char* key, void* valp) {
  MylangJson* o = (MylangJson*)objp;
  if (!o || o->kind != MYLANG_JSON_OBJECT || !key || !valp) return;
  for (int32_t i = 0; i < o->len; ++i) {
    if (strcmp(o->pairs[i].key, key) == 0) {
      mylang_json_free(o->pairs[i].val);
      o->pairs[i].val = (MylangJson*)valp;
      return;
    }
  }
  if (o->len + 1 > o->cap) {
    int32_t ncap = mylang_grow_cap(o->cap, o->len + 1);
    MylangJsonPair* next = (MylangJsonPair*)realloc(
        o->pairs, (size_t)ncap * sizeof(MylangJsonPair));
    if (!next) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    o->pairs = next;
    o->cap = ncap;
  }
  o->pairs[o->len].key = mylang_json_strdup(key, strlen(key));
  o->pairs[o->len].val = (MylangJson*)valp;
  o->len++;
}

int32_t mylang_json_kind(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  return v ? v->kind : MYLANG_JSON_NULL;
}

int32_t mylang_json_as_bool(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  return (v && v->kind == MYLANG_JSON_BOOL) ? v->bool_val : 0;
}

int32_t mylang_json_as_int(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  return (v && v->kind == MYLANG_JSON_NUMBER) ? (int32_t)v->num_val : 0;
}

double mylang_json_as_float(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  return (v && v->kind == MYLANG_JSON_NUMBER) ? v->num_val : 0.0;
}

const char* mylang_json_as_str(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  return (v && v->kind == MYLANG_JSON_STRING && v->str_val) ? v->str_val : "";
}

int32_t mylang_json_len(void* vp) {
  const MylangJson* v = (const MylangJson*)vp;
  if (!v) return 0;
  if (v->kind == MYLANG_JSON_ARRAY || v->kind == MYLANG_JSON_OBJECT)
    return v->len;
  return 0;
}

void* mylang_json_at(void* vp, int32_t idx) {
  const MylangJson* v = (const MylangJson*)vp;
  if (!v || v->kind != MYLANG_JSON_ARRAY) return NULL;
  if (idx < 0) idx += v->len;
  if (idx < 0 || idx >= v->len) return NULL;
  return v->elems[idx];
}

void* mylang_json_get(void* vp, const char* key) {
  const MylangJson* v = (const MylangJson*)vp;
  if (!v || v->kind != MYLANG_JSON_OBJECT || !key) return NULL;
  for (int32_t i = 0; i < v->len; ++i) {
    if (strcmp(v->pairs[i].key, key) == 0) return v->pairs[i].val;
  }
  return NULL;
}

int32_t mylang_json_has(void* vp, const char* key) {
  return mylang_json_get(vp, key) != NULL ? 1 : 0;
}

const char* mylang_json_key_at(void* vp, int32_t idx) {
  const MylangJson* v = (const MylangJson*)vp;
  if (!v || v->kind != MYLANG_JSON_OBJECT) return "";
  if (idx < 0) idx += v->len;
  if (idx < 0 || idx >= v->len) return "";
  return v->pairs[idx].key;
}

/* ---- Dynamic string buffer for parser & serializer ---- */

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} MylangStrBuf;

static void sb_reserve(MylangStrBuf* sb, size_t extra) {
  size_t need = sb->len + extra + 1;
  if (need <= sb->cap) return;
  size_t ncap = sb->cap < 32 ? 32 : (sb->cap * 1618 + 999) / 1000;
  while (ncap < need) ncap = (ncap * 1618 + 999) / 1000;
  char* next = (char*)realloc(sb->data, ncap);
  if (!next) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  sb->data = next;
  sb->cap = ncap;
}

static void sb_push(MylangStrBuf* sb, char c) {
  sb_reserve(sb, 1);
  sb->data[sb->len++] = c;
  sb->data[sb->len] = '\0';
}

static void sb_append(MylangStrBuf* sb, const char* s, size_t n) {
  sb_reserve(sb, n);
  if (n > 0) memcpy(sb->data + sb->len, s, n);
  sb->len += n;
  sb->data[sb->len] = '\0';
}

static void sb_puts(MylangStrBuf* sb, const char* s) {
  sb_append(sb, s, strlen(s));
}

static void sb_push_utf8(MylangStrBuf* sb, uint32_t cp) {
  if (cp <= 0x7F) {
    sb_push(sb, (char)cp);
  } else if (cp <= 0x7FF) {
    sb_push(sb, (char)(0xC0 | (cp >> 6)));
    sb_push(sb, (char)(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    sb_push(sb, (char)(0xE0 | (cp >> 12)));
    sb_push(sb, (char)(0x80 | ((cp >> 6) & 0x3F)));
    sb_push(sb, (char)(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    sb_push(sb, (char)(0xF0 | (cp >> 18)));
    sb_push(sb, (char)(0x80 | ((cp >> 12) & 0x3F)));
    sb_push(sb, (char)(0x80 | ((cp >> 6) & 0x3F)));
    sb_push(sb, (char)(0x80 | (cp & 0x3F)));
  }
}

/* ---- Parser ---- */

typedef struct {
  const char* src;
  size_t pos;
  int line;
  int col;
  int depth;
} MylangJsonParser;

static void jp_err(const MylangJsonParser* p, const char* msg) {
  if (g_mylang_json_err[0] == '\0') {
    snprintf(g_mylang_json_err, sizeof(g_mylang_json_err),
             "line %d, col %d: %s", p->line, p->col, msg);
  }
}

static char jp_peek(const MylangJsonParser* p) { return p->src[p->pos]; }

static char jp_adv(MylangJsonParser* p) {
  char c = p->src[p->pos];
  if (c == '\0') return '\0';
  p->pos++;
  if (c == '\n') {
    p->line++;
    p->col = 1;
  } else {
    p->col++;
  }
  return c;
}

static void jp_skip_ws(MylangJsonParser* p) {
  for (;;) {
    char c = jp_peek(p);
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      jp_adv(p);
    else
      break;
  }
}

static int jp_hex4(MylangJsonParser* p, uint32_t* out) {
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i) {
    char c = jp_adv(p);
    v <<= 4;
    if (c >= '0' && c <= '9')
      v |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f')
      v |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F')
      v |= (uint32_t)(c - 'A' + 10);
    else {
      jp_err(p, "invalid \\uXXXX hex escape");
      return 0;
    }
  }
  *out = v;
  return 1;
}

static char* jp_parse_string_raw(MylangJsonParser* p) {
  if (jp_adv(p) != '"') {
    jp_err(p, "expected '\"'");
    return NULL;
  }
  MylangStrBuf sb = {NULL, 0, 0};
  sb_reserve(&sb, 16);
  sb.data[0] = '\0';
  for (;;) {
    char c = jp_peek(p);
    if (c == '\0') {
      jp_err(p, "unterminated string");
      free(sb.data);
      return NULL;
    }
    if ((unsigned char)c < 0x20) {
      jp_err(p, "unescaped control character in string");
      free(sb.data);
      return NULL;
    }
    if (c == '"') {
      jp_adv(p);
      return sb.data;
    }
    if (c == '\\') {
      jp_adv(p);
      char e = jp_adv(p);
      switch (e) {
        case '"': sb_push(&sb, '"'); break;
        case '\\': sb_push(&sb, '\\'); break;
        case '/': sb_push(&sb, '/'); break;
        case 'b': sb_push(&sb, '\b'); break;
        case 'f': sb_push(&sb, '\f'); break;
        case 'n': sb_push(&sb, '\n'); break;
        case 'r': sb_push(&sb, '\r'); break;
        case 't': sb_push(&sb, '\t'); break;
        case 'u': {
          uint32_t cp = 0;
          if (!jp_hex4(p, &cp)) {
            free(sb.data);
            return NULL;
          }
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (jp_peek(p) == '\\' && p->src[p->pos + 1] == 'u') {
              jp_adv(p);
              jp_adv(p);
              uint32_t lo = 0;
              if (!jp_hex4(p, &lo) || lo < 0xDC00 || lo > 0xDFFF) {
                jp_err(p, "invalid UTF-16 surrogate pair");
                free(sb.data);
                return NULL;
              }
              cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
            }
          }
          sb_push_utf8(&sb, cp);
          break;
        }
        default:
          jp_err(p, "invalid escape sequence");
          free(sb.data);
          return NULL;
      }
    } else {
      sb_push(&sb, jp_adv(p));
    }
  }
}

static MylangJson* jp_parse_value(MylangJsonParser* p);

static MylangJson* jp_parse_number(MylangJsonParser* p) {
  size_t start = p->pos;
  if (jp_peek(p) == '-') jp_adv(p);
  if (jp_peek(p) == '0') {
    jp_adv(p);
  } else if (jp_peek(p) >= '1' && jp_peek(p) <= '9') {
    while (jp_peek(p) >= '0' && jp_peek(p) <= '9') jp_adv(p);
  } else {
    jp_err(p, "invalid number");
    return NULL;
  }
  if (jp_peek(p) == '.') {
    jp_adv(p);
    if (!(jp_peek(p) >= '0' && jp_peek(p) <= '9')) {
      jp_err(p, "expected digit after '.'");
      return NULL;
    }
    while (jp_peek(p) >= '0' && jp_peek(p) <= '9') jp_adv(p);
  }
  if (jp_peek(p) == 'e' || jp_peek(p) == 'E') {
    jp_adv(p);
    if (jp_peek(p) == '+' || jp_peek(p) == '-') jp_adv(p);
    if (!(jp_peek(p) >= '0' && jp_peek(p) <= '9')) {
      jp_err(p, "expected digit in exponent");
      return NULL;
    }
    while (jp_peek(p) >= '0' && jp_peek(p) <= '9') jp_adv(p);
  }
  char* endp = NULL;
  double num = strtod(p->src + start, &endp);
  if (endp != p->src + p->pos) {
    jp_err(p, "failed to parse number");
    return NULL;
  }
  return (MylangJson*)mylang_json_float(num);
}

static MylangJson* jp_parse_array(MylangJsonParser* p) {
  jp_adv(p); /* '[' */
  if (++p->depth > 256) {
    jp_err(p, "maximum nesting depth exceeded");
    return NULL;
  }
  MylangJson* arr = (MylangJson*)mylang_json_array();
  jp_skip_ws(p);
  if (jp_peek(p) == ']') {
    jp_adv(p);
    p->depth--;
    return arr;
  }
  for (;;) {
    jp_skip_ws(p);
    MylangJson* el = jp_parse_value(p);
    if (!el) {
      mylang_json_free(arr);
      return NULL;
    }
    mylang_json_array_push(arr, el);
    jp_skip_ws(p);
    if (jp_peek(p) == ',') {
      jp_adv(p);
      continue;
    }
    if (jp_peek(p) == ']') {
      jp_adv(p);
      p->depth--;
      return arr;
    }
    jp_err(p, "expected ',' or ']' in array");
    mylang_json_free(arr);
    return NULL;
  }
}

static MylangJson* jp_parse_object(MylangJsonParser* p) {
  jp_adv(p); /* '{' */
  if (++p->depth > 256) {
    jp_err(p, "maximum nesting depth exceeded");
    return NULL;
  }
  MylangJson* obj = (MylangJson*)mylang_json_object();
  jp_skip_ws(p);
  if (jp_peek(p) == '}') {
    jp_adv(p);
    p->depth--;
    return obj;
  }
  for (;;) {
    jp_skip_ws(p);
    if (jp_peek(p) != '"') {
      jp_err(p, "expected string key in object");
      mylang_json_free(obj);
      return NULL;
    }
    char* key = jp_parse_string_raw(p);
    if (!key) {
      mylang_json_free(obj);
      return NULL;
    }
    jp_skip_ws(p);
    if (jp_peek(p) != ':') {
      jp_err(p, "expected ':' after object key");
      free(key);
      mylang_json_free(obj);
      return NULL;
    }
    jp_adv(p);
    jp_skip_ws(p);
    MylangJson* val = jp_parse_value(p);
    if (!val) {
      free(key);
      mylang_json_free(obj);
      return NULL;
    }
    mylang_json_object_set(obj, key, val);
    free(key);
    jp_skip_ws(p);
    if (jp_peek(p) == ',') {
      jp_adv(p);
      continue;
    }
    if (jp_peek(p) == '}') {
      jp_adv(p);
      p->depth--;
      return obj;
    }
    jp_err(p, "expected ',' or '}' in object");
    mylang_json_free(obj);
    return NULL;
  }
}

static int jp_match_lit(MylangJsonParser* p, const char* lit) {
  size_t n = strlen(lit);
  if (strncmp(p->src + p->pos, lit, n) != 0) return 0;
  for (size_t i = 0; i < n; ++i) jp_adv(p);
  return 1;
}

static MylangJson* jp_parse_value(MylangJsonParser* p) {
  jp_skip_ws(p);
  char c = jp_peek(p);
  if (c == '"') {
    char* s = jp_parse_string_raw(p);
    if (!s) return NULL;
    MylangJson* v = mylang_json_alloc(MYLANG_JSON_STRING);
    v->str_val = s;
    return v;
  }
  if (c == '[') return jp_parse_array(p);
  if (c == '{') return jp_parse_object(p);
  if (c == '-' || (c >= '0' && c <= '9')) return jp_parse_number(p);
  if (jp_match_lit(p, "true")) return (MylangJson*)mylang_json_bool(1);
  if (jp_match_lit(p, "false")) return (MylangJson*)mylang_json_bool(0);
  if (jp_match_lit(p, "null")) return (MylangJson*)mylang_json_null();
  jp_err(p, "unexpected token");
  return NULL;
}

void* mylang_json_parse(const char* text) {
  g_mylang_json_err[0] = '\0';
  if (!text) {
    snprintf(g_mylang_json_err, sizeof(g_mylang_json_err), "null input");
    return NULL;
  }
  MylangJsonParser p = {text, 0, 1, 1, 0};
  MylangJson* v = jp_parse_value(&p);
  if (!v) return NULL;
  jp_skip_ws(&p);
  if (jp_peek(&p) != '\0') {
    jp_err(&p, "unexpected trailing characters");
    mylang_json_free(v);
    return NULL;
  }
  return v;
}

/* ---- Serializer ---- */

static void sb_append_escaped_str(MylangStrBuf* sb, const char* s) {
  sb_push(sb, '"');
  if (s) {
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
      unsigned char c = *p;
      if (c == '"')
        sb_puts(sb, "\\\"");
      else if (c == '\\')
        sb_puts(sb, "\\\\");
      else if (c == '\b')
        sb_puts(sb, "\\b");
      else if (c == '\f')
        sb_puts(sb, "\\f");
      else if (c == '\n')
        sb_puts(sb, "\\n");
      else if (c == '\r')
        sb_puts(sb, "\\r");
      else if (c == '\t')
        sb_puts(sb, "\\t");
      else if (c < 0x20) {
        char buf[8];
        snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)c);
        sb_puts(sb, buf);
      } else {
        sb_push(sb, (char)c);
      }
    }
  }
  sb_push(sb, '"');
}

static void sb_indent(MylangStrBuf* sb, int spaces) {
  for (int i = 0; i < spaces; ++i) sb_push(sb, ' ');
}

static void json_write_rec(MylangStrBuf* sb, const MylangJson* v, int indent,
                           int depth) {
  if (!v || v->kind == MYLANG_JSON_NULL) {
    sb_puts(sb, "null");
    return;
  }
  if (v->kind == MYLANG_JSON_BOOL) {
    sb_puts(sb, v->bool_val ? "true" : "false");
    return;
  }
  if (v->kind == MYLANG_JSON_NUMBER) {
    char buf[64];
    if (isfinite(v->num_val) && floor(v->num_val) == v->num_val &&
        fabs(v->num_val) < 9007199254740992.0) {
      snprintf(buf, sizeof(buf), "%.0f", v->num_val);
    } else {
      snprintf(buf, sizeof(buf), "%.15g", v->num_val);
    }
    sb_puts(sb, buf);
    return;
  }
  if (v->kind == MYLANG_JSON_STRING) {
    sb_append_escaped_str(sb, v->str_val);
    return;
  }
  if (v->kind == MYLANG_JSON_ARRAY) {
    if (v->len == 0) {
      sb_puts(sb, "[]");
      return;
    }
    sb_push(sb, '[');
    for (int32_t i = 0; i < v->len; ++i) {
      if (i > 0) sb_push(sb, ',');
      if (indent > 0) {
        sb_push(sb, '\n');
        sb_indent(sb, (depth + 1) * indent);
      }
      json_write_rec(sb, v->elems[i], indent, depth + 1);
    }
    if (indent > 0) {
      sb_push(sb, '\n');
      sb_indent(sb, depth * indent);
    }
    sb_push(sb, ']');
    return;
  }
  if (v->kind == MYLANG_JSON_OBJECT) {
    if (v->len == 0) {
      sb_puts(sb, "{}");
      return;
    }
    sb_push(sb, '{');
    for (int32_t i = 0; i < v->len; ++i) {
      if (i > 0) sb_push(sb, ',');
      if (indent > 0) {
        sb_push(sb, '\n');
        sb_indent(sb, (depth + 1) * indent);
      }
      sb_append_escaped_str(sb, v->pairs[i].key);
      sb_puts(sb, indent > 0 ? ": " : ":");
      json_write_rec(sb, v->pairs[i].val, indent, depth + 1);
    }
    if (indent > 0) {
      sb_push(sb, '\n');
      sb_indent(sb, depth * indent);
    }
    sb_push(sb, '}');
  }
}

char* mylang_json_stringify_pretty(void* vp, int32_t indent) {
  MylangStrBuf sb = {NULL, 0, 0};
  sb_reserve(&sb, 32);
  sb.data[0] = '\0';
  json_write_rec(&sb, (const MylangJson*)vp, indent > 0 ? indent : 0, 0);
  return sb.data;
}

char* mylang_json_stringify(void* vp) {
  return mylang_json_stringify_pretty(vp, 0);
}
