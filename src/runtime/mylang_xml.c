/* Strict XML 1.0 parser, DOM, path queries, escaping, and serializer (included by mylang_rt.c). */

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
  MYLANG_XML_NONE = 0,
  MYLANG_XML_ELEMENT = 1,
  MYLANG_XML_TEXT = 2,
  MYLANG_XML_CDATA = 3,
  MYLANG_XML_COMMENT = 4,
  MYLANG_XML_PI = 5
};

typedef struct MylangXmlNode MylangXmlNode;

typedef struct {
  char* name;
  char* val;
} MylangXmlAttr;

struct MylangXmlNode {
  int32_t kind;
  char* name;   /* tag name for ELEMENT, target for PI */
  char* text;   /* content for TEXT / CDATA / COMMENT / PI */
  MylangXmlAttr* attrs;
  int32_t attr_len;
  int32_t attr_cap;
  MylangXmlNode** children;
  int32_t child_len;
  int32_t child_cap;
};

static char g_xml_err[256] = {0};

static void xml_set_err(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_xml_err, sizeof(g_xml_err), fmt, ap);
  va_end(ap);
}

const char* mylang_xml_last_error(void) { return g_xml_err; }

static char* xml_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* xml_strdup(const char* s) {
  if (!s) return xml_strdup_n("", 0);
  return xml_strdup_n(s, strlen(s));
}

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} XmlBuf;

static void xbuf_init(XmlBuf* b, size_t cap) {
  b->cap = cap < 32 ? 32 : cap;
  b->len = 0;
  b->data = (char*)mylang_alloc(b->cap);
  if (!b->data) exit(1);
  b->data[0] = '\0';
}

static void xbuf_reserve(XmlBuf* b, size_t extra) {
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

static void xbuf_putc(XmlBuf* b, char c) {
  xbuf_reserve(b, 1);
  b->data[b->len++] = c;
  b->data[b->len] = '\0';
}

static void xbuf_putn(XmlBuf* b, const char* s, size_t n) {
  if (n == 0) return;
  xbuf_reserve(b, n);
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void xbuf_puts(XmlBuf* b, const char* s) {
  if (!s) return;
  xbuf_putn(b, s, strlen(s));
}

static void xbuf_put_utf8(XmlBuf* b, uint32_t cp) {
  if (cp < 0x80) {
    xbuf_putc(b, (char)cp);
  } else if (cp < 0x800) {
    xbuf_putc(b, (char)(0xC0 | (cp >> 6)));
    xbuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    xbuf_putc(b, (char)(0xE0 | (cp >> 12)));
    xbuf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    xbuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    xbuf_putc(b, (char)(0xF0 | (cp >> 18)));
    xbuf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
    xbuf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    xbuf_putc(b, (char)(0x80 | (cp & 0x3F)));
  }
}

static MylangXmlNode* xml_new_node(int32_t kind) {
  MylangXmlNode* n = (MylangXmlNode*)mylang_alloc(sizeof(MylangXmlNode));
  if (!n) exit(1);
  memset(n, 0, sizeof(MylangXmlNode));
  n->kind = kind;
  return n;
}

void mylang_xml_free(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return;
  if (n->name) mylang_free(n->name);
  if (n->text) mylang_free(n->text);
  if (n->attrs) {
    for (int32_t i = 0; i < n->attr_len; ++i) {
      mylang_free(n->attrs[i].name);
      mylang_free(n->attrs[i].val);
    }
    mylang_free(n->attrs);
  }
  if (n->children) {
    for (int32_t i = 0; i < n->child_len; ++i) {
      mylang_xml_free(n->children[i]);
    }
    mylang_free(n->children);
  }
  mylang_free(n);
}

void* mylang_xml_element(const char* tag) {
  MylangXmlNode* n = xml_new_node(MYLANG_XML_ELEMENT);
  n->name = xml_strdup(tag ? tag : "");
  return n;
}

void* mylang_xml_text_node(const char* text) {
  MylangXmlNode* n = xml_new_node(MYLANG_XML_TEXT);
  n->text = xml_strdup(text ? text : "");
  return n;
}

void* mylang_xml_cdata_node(const char* text) {
  MylangXmlNode* n = xml_new_node(MYLANG_XML_CDATA);
  n->text = xml_strdup(text ? text : "");
  return n;
}

void* mylang_xml_comment_node(const char* text) {
  MylangXmlNode* n = xml_new_node(MYLANG_XML_COMMENT);
  n->text = xml_strdup(text ? text : "");
  return n;
}

void* mylang_xml_pi_node(const char* target, const char* data) {
  MylangXmlNode* n = xml_new_node(MYLANG_XML_PI);
  n->name = xml_strdup(target ? target : "");
  n->text = xml_strdup(data ? data : "");
  return n;
}

void mylang_xml_set_attr(void* np, const char* name, const char* val) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || n->kind != MYLANG_XML_ELEMENT || !name) return;
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (strcmp(n->attrs[i].name, name) == 0) {
      mylang_free(n->attrs[i].val);
      n->attrs[i].val = xml_strdup(val ? val : "");
      return;
    }
  }
  if (n->attr_len >= n->attr_cap) {
    int32_t ncap = n->attr_cap ? n->attr_cap * 2 : 4;
    MylangXmlAttr* na = (MylangXmlAttr*)mylang_alloc((size_t)ncap * sizeof(MylangXmlAttr));
    if (!na) exit(1);
    if (n->attrs) {
      memcpy(na, n->attrs, (size_t)n->attr_len * sizeof(MylangXmlAttr));
      mylang_free(n->attrs);
    }
    n->attrs = na;
    n->attr_cap = ncap;
  }
  n->attrs[n->attr_len].name = xml_strdup(name);
  n->attrs[n->attr_len].val = xml_strdup(val ? val : "");
  n->attr_len++;
}

int32_t mylang_xml_remove_attr(void* np, const char* name) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || n->kind != MYLANG_XML_ELEMENT || !name) return 0;
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (strcmp(n->attrs[i].name, name) == 0) {
      mylang_free(n->attrs[i].name);
      mylang_free(n->attrs[i].val);
      for (int32_t j = i + 1; j < n->attr_len; ++j) n->attrs[j - 1] = n->attrs[j];
      n->attr_len--;
      return 1;
    }
  }
  return 0;
}

void mylang_xml_add_child(void* parentp, void* childp) {
  MylangXmlNode* p = (MylangXmlNode*)parentp;
  MylangXmlNode* c = (MylangXmlNode*)childp;
  if (!p || p->kind != MYLANG_XML_ELEMENT || !c) return;
  if (p->child_len >= p->child_cap) {
    int32_t ncap = p->child_cap ? p->child_cap * 2 : 8;
    MylangXmlNode** nc = (MylangXmlNode**)mylang_alloc((size_t)ncap * sizeof(MylangXmlNode*));
    if (!nc) exit(1);
    if (p->children) {
      memcpy(nc, p->children, (size_t)p->child_len * sizeof(MylangXmlNode*));
      mylang_free(p->children);
    }
    p->children = nc;
    p->child_cap = ncap;
  }
  p->children[p->child_len++] = c;
}

int32_t mylang_xml_remove_child(void* parentp, int32_t idx) {
  MylangXmlNode* p = (MylangXmlNode*)parentp;
  if (!p || idx < 0 || idx >= p->child_len) return 0;
  mylang_xml_free(p->children[idx]);
  for (int32_t j = idx + 1; j < p->child_len; ++j) p->children[j - 1] = p->children[j];
  p->child_len--;
  return 1;
}

void mylang_xml_clear_children(void* parentp) {
  MylangXmlNode* p = (MylangXmlNode*)parentp;
  if (!p) return;
  for (int32_t i = 0; i < p->child_len; ++i) mylang_xml_free(p->children[i]);
  p->child_len = 0;
}

void mylang_xml_set_text(void* np, const char* text) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return;
  if (n->kind == MYLANG_XML_ELEMENT) {
    mylang_xml_clear_children(n);
    if (text && text[0]) mylang_xml_add_child(n, mylang_xml_text_node(text));
  } else {
    if (n->text) mylang_free(n->text);
    n->text = xml_strdup(text ? text : "");
  }
}

void* mylang_xml_clone(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return NULL;
  MylangXmlNode* out = xml_new_node(n->kind);
  if (n->name) out->name = xml_strdup(n->name);
  if (n->text) out->text = xml_strdup(n->text);
  for (int32_t i = 0; i < n->attr_len; ++i) {
    mylang_xml_set_attr(out, n->attrs[i].name, n->attrs[i].val);
  }
  for (int32_t i = 0; i < n->child_len; ++i) {
    mylang_xml_add_child(out, mylang_xml_clone(n->children[i]));
  }
  return out;
}

int32_t mylang_xml_equals(void* ap, void* bp) {
  MylangXmlNode* a = (MylangXmlNode*)ap;
  MylangXmlNode* b = (MylangXmlNode*)bp;
  if (a == b) return 1;
  if (!a || !b || a->kind != b->kind) return 0;
  if (strcmp(a->name ? a->name : "", b->name ? b->name : "") != 0) return 0;
  if (strcmp(a->text ? a->text : "", b->text ? b->text : "") != 0) return 0;
  if (a->attr_len != b->attr_len || a->child_len != b->child_len) return 0;
  for (int32_t i = 0; i < a->attr_len; ++i) {
    int found = 0;
    for (int32_t j = 0; j < b->attr_len; ++j) {
      if (strcmp(a->attrs[i].name, b->attrs[j].name) == 0) {
        if (strcmp(a->attrs[i].val, b->attrs[j].val) != 0) return 0;
        found = 1;
        break;
      }
    }
    if (!found) return 0;
  }
  for (int32_t i = 0; i < a->child_len; ++i) {
    if (!mylang_xml_equals(a->children[i], b->children[i])) return 0;
  }
  return 1;
}

/* ---- Inspection & Queries ---- */

int32_t mylang_xml_kind(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  return n ? n->kind : MYLANG_XML_NONE;
}

const char* mylang_xml_tag(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  return (n && n->name) ? n->name : "";
}

char* mylang_xml_local_name(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !n->name) return xml_strdup("");
  const char* colon = strchr(n->name, ':');
  return xml_strdup(colon ? colon + 1 : n->name);
}

char* mylang_xml_prefix(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !n->name) return xml_strdup("");
  const char* colon = strchr(n->name, ':');
  if (!colon) return xml_strdup("");
  return xml_strdup_n(n->name, (size_t)(colon - n->name));
}

int32_t mylang_xml_attr_count(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  return n ? n->attr_len : 0;
}

const char* mylang_xml_attr_name_at(void* np, int32_t idx) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || idx < 0 || idx >= n->attr_len) return "";
  return n->attrs[idx].name;
}

const char* mylang_xml_attr_val_at(void* np, int32_t idx) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || idx < 0 || idx >= n->attr_len) return "";
  return n->attrs[idx].val;
}

int32_t mylang_xml_has_attr(void* np, const char* name) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !name) return 0;
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (strcmp(n->attrs[i].name, name) == 0) return 1;
  }
  return 0;
}

const char* mylang_xml_attr(void* np, const char* name) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !name) return "";
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (strcmp(n->attrs[i].name, name) == 0) return n->attrs[i].val;
  }
  return "";
}

int32_t mylang_xml_child_count(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  return n ? n->child_len : 0;
}

void* mylang_xml_child_at(void* np, int32_t idx) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || idx < 0 || idx >= n->child_len) return NULL;
  return n->children[idx];
}

int32_t mylang_xml_elem_count(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return 0;
  int32_t count = 0;
  for (int32_t i = 0; i < n->child_len; ++i) {
    if (n->children[i]->kind == MYLANG_XML_ELEMENT) count++;
  }
  return count;
}

void* mylang_xml_elem_at(void* np, int32_t idx) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || idx < 0) return NULL;
  int32_t cur = 0;
  for (int32_t i = 0; i < n->child_len; ++i) {
    if (n->children[i]->kind == MYLANG_XML_ELEMENT) {
      if (cur == idx) return n->children[i];
      cur++;
    }
  }
  return NULL;
}

static void xml_collect_text(MylangXmlNode* n, XmlBuf* b, int recursive) {
  if (!n) return;
  if (n->kind == MYLANG_XML_TEXT || n->kind == MYLANG_XML_CDATA) {
    xbuf_puts(b, n->text);
    return;
  }
  if (n->kind == MYLANG_XML_COMMENT || n->kind == MYLANG_XML_PI) {
    if (!recursive) xbuf_puts(b, n->text);
    return;
  }
  for (int32_t i = 0; i < n->child_len; ++i) {
    MylangXmlNode* c = n->children[i];
    if (c->kind == MYLANG_XML_TEXT || c->kind == MYLANG_XML_CDATA) {
      xbuf_puts(b, c->text);
    } else if (recursive && c->kind == MYLANG_XML_ELEMENT) {
      xml_collect_text(c, b, 1);
    }
  }
}

char* mylang_xml_text(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return xml_strdup("");
  if (n->kind == MYLANG_XML_TEXT || n->kind == MYLANG_XML_CDATA ||
      n->kind == MYLANG_XML_COMMENT || n->kind == MYLANG_XML_PI) {
    return xml_strdup(n->text ? n->text : "");
  }
  XmlBuf b;
  xbuf_init(&b, 32);
  xml_collect_text(n, &b, 1);
  return b.data;
}

char* mylang_xml_own_text(void* np) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n) return xml_strdup("");
  if (n->kind != MYLANG_XML_ELEMENT) return xml_strdup(n->text ? n->text : "");
  XmlBuf b;
  xbuf_init(&b, 32);
  xml_collect_text(n, &b, 0);
  return b.data;
}

static int xml_tag_matches(const char* node_tag, const char* query, size_t qlen) {
  if (!node_tag) return 0;
  size_t nlen = strlen(node_tag);
  if (nlen == qlen && memcmp(node_tag, query, qlen) == 0) return 1;
  /* Also match local name when query has no ':' */
  if (memchr(query, ':', qlen) == NULL) {
    const char* colon = strchr(node_tag, ':');
    if (colon) {
      const char* loc = colon + 1;
      if (strlen(loc) == qlen && memcmp(loc, query, qlen) == 0) return 1;
    }
  }
  return 0;
}

void* mylang_xml_find(void* np, const char* tag) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !tag || !tag[0]) return NULL;
  size_t qlen = strlen(tag);
  for (int32_t i = 0; i < n->child_len; ++i) {
    MylangXmlNode* c = n->children[i];
    if (c->kind == MYLANG_XML_ELEMENT && xml_tag_matches(c->name, tag, qlen)) {
      return c;
    }
  }
  return NULL;
}

int32_t mylang_xml_find_count(void* np, const char* tag) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !tag || !tag[0]) return 0;
  size_t qlen = strlen(tag);
  int32_t count = 0;
  for (int32_t i = 0; i < n->child_len; ++i) {
    MylangXmlNode* c = n->children[i];
    if (c->kind == MYLANG_XML_ELEMENT && xml_tag_matches(c->name, tag, qlen)) count++;
  }
  return count;
}

void* mylang_xml_find_at(void* np, const char* tag, int32_t idx) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !tag || !tag[0] || idx < 0) return NULL;
  size_t qlen = strlen(tag);
  int32_t cur = 0;
  for (int32_t i = 0; i < n->child_len; ++i) {
    MylangXmlNode* c = n->children[i];
    if (c->kind == MYLANG_XML_ELEMENT && xml_tag_matches(c->name, tag, qlen)) {
      if (cur == idx) return c;
      cur++;
    }
  }
  return NULL;
}

void* mylang_xml_find_descendant(void* np, const char* tag) {
  MylangXmlNode* n = (MylangXmlNode*)np;
  if (!n || !tag || !tag[0]) return NULL;
  size_t qlen = strlen(tag);
  for (int32_t i = 0; i < n->child_len; ++i) {
    MylangXmlNode* c = n->children[i];
    if (c->kind == MYLANG_XML_ELEMENT) {
      if (xml_tag_matches(c->name, tag, qlen)) return c;
      void* sub = mylang_xml_find_descendant(c, tag);
      if (sub) return sub;
    }
  }
  return NULL;
}

void* mylang_xml_find_path(void* np, const char* path) {
  MylangXmlNode* cur = (MylangXmlNode*)np;
  if (!cur || !path || !path[0]) return cur;
  const char* p = path;
  if (*p == '/') p++;
  while (*p && cur) {
    const char* slash = strchr(p, '/');
    size_t seg_len = slash ? (size_t)(slash - p) : strlen(p);
    int32_t want_idx = 0;
    const char* lb = (const char*)memchr(p, '[', seg_len);
    size_t tag_len = seg_len;
    if (lb) {
      tag_len = (size_t)(lb - p);
      const char* num = lb + 1;
      const char* rb = (const char*)memchr(num, ']', seg_len - tag_len - 1);
      if (!rb || rb == num) return NULL;
      int32_t v = 0;
      for (const char* q = num; q < rb; ++q) {
        if (*q < '0' || *q > '9') return NULL;
        v = v * 10 + (*q - '0');
      }
      want_idx = v;
    }
    MylangXmlNode* next = NULL;
    int32_t seen = 0;
    for (int32_t i = 0; i < cur->child_len; ++i) {
      MylangXmlNode* c = cur->children[i];
      if (c->kind == MYLANG_XML_ELEMENT && xml_tag_matches(c->name, p, tag_len)) {
        if (seen == want_idx) { next = c; break; }
        seen++;
      }
    }
    cur = next;
    if (!slash) break;
    p = slash + 1;
  }
  return cur;
}

/* ---- Entity Escape / Unescape ---- */

char* mylang_xml_escape(const char* s) {
  XmlBuf b;
  xbuf_init(&b, s ? strlen(s) + 16 : 16);
  if (!s) return b.data;
  for (const char* p = s; *p; ++p) {
    switch (*p) {
      case '&': xbuf_puts(&b, "&amp;"); break;
      case '<': xbuf_puts(&b, "&lt;"); break;
      case '>': xbuf_puts(&b, "&gt;"); break;
      case '"': xbuf_puts(&b, "&quot;"); break;
      case '\'': xbuf_puts(&b, "&apos;"); break;
      default: xbuf_putc(&b, *p); break;
    }
  }
  return b.data;
}

static void xml_unescape_into(const char* s, size_t n, XmlBuf* b, int32_t lineno, int32_t* err) {
  size_t i = 0;
  while (i < n) {
    if (s[i] != '&') {
      xbuf_putc(b, s[i++]);
      continue;
    }
    size_t semi = i + 1;
    while (semi < n && s[semi] != ';' && semi - i < 16) semi++;
    if (semi >= n || s[semi] != ';') {
      if (err) {
        xml_set_err("line %d: unterminated entity reference", lineno);
        *err = 1;
        return;
      }
      xbuf_putc(b, s[i++]);
      continue;
    }
    const char* ent = s + i + 1;
    size_t elen = semi - (i + 1);
    if (elen == 2 && memcmp(ent, "lt", 2) == 0) xbuf_putc(b, '<');
    else if (elen == 2 && memcmp(ent, "gt", 2) == 0) xbuf_putc(b, '>');
    else if (elen == 3 && memcmp(ent, "amp", 3) == 0) xbuf_putc(b, '&');
    else if (elen == 4 && memcmp(ent, "quot", 4) == 0) xbuf_putc(b, '"');
    else if (elen == 4 && memcmp(ent, "apos", 4) == 0) xbuf_putc(b, '\'');
    else if (elen >= 2 && ent[0] == '#') {
      uint32_t cp = 0;
      int ok = 1;
      if (ent[1] == 'x' || ent[1] == 'X') {
        if (elen < 3) ok = 0;
        for (size_t k = 2; k < elen && ok; ++k) {
          char c = ent[k];
          if (c >= '0' && c <= '9') cp = (cp << 4) | (uint32_t)(c - '0');
          else if (c >= 'a' && c <= 'f') cp = (cp << 4) | (uint32_t)(10 + c - 'a');
          else if (c >= 'A' && c <= 'F') cp = (cp << 4) | (uint32_t)(10 + c - 'A');
          else ok = 0;
        }
      } else {
        for (size_t k = 1; k < elen && ok; ++k) {
          if (ent[k] >= '0' && ent[k] <= '9') cp = cp * 10 + (uint32_t)(ent[k] - '0');
          else ok = 0;
        }
      }
      if (!ok || cp == 0 || cp > 0x10FFFF) {
        if (err) {
          xml_set_err("line %d: invalid character reference", lineno);
          *err = 1;
          return;
        }
        xbuf_putn(b, s + i, semi - i + 1);
      } else {
        xbuf_put_utf8(b, cp);
      }
    } else {
      if (err) {
        xml_set_err("line %d: unknown entity '&%.*s;'", lineno, (int)elen, ent);
        *err = 1;
        return;
      }
      xbuf_putn(b, s + i, semi - i + 1);
    }
    i = semi + 1;
  }
}

char* mylang_xml_unescape(const char* s) {
  XmlBuf b;
  xbuf_init(&b, s ? strlen(s) + 8 : 8);
  if (!s) return b.data;
  xml_unescape_into(s, strlen(s), &b, 1, NULL);
  return b.data;
}

/* ---- Strict XML 1.0 Parser ---- */

typedef struct {
  const char* s;
  size_t len;
  size_t pos;
  int32_t line;
  int32_t error;
} XmlParser;

static int xml_is_ws(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int xml_is_name_start(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || c >= 0x80;
}

static int xml_is_name_char(unsigned char c) {
  return xml_is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

static void xp_advance(XmlParser* p, size_t n) {
  for (size_t i = 0; i < n && p->pos < p->len; ++i) {
    if (p->s[p->pos] == '\n') p->line++;
    p->pos++;
  }
}

static void xp_skip_ws(XmlParser* p) {
  while (p->pos < p->len && xml_is_ws(p->s[p->pos])) {
    if (p->s[p->pos] == '\n') p->line++;
    p->pos++;
  }
}

static int xp_starts_with(const XmlParser* p, const char* lit) {
  size_t n = strlen(lit);
  return p->pos + n <= p->len && memcmp(p->s + p->pos, lit, n) == 0;
}

static char* xp_parse_name(XmlParser* p) {
  if (p->pos >= p->len || !xml_is_name_start((unsigned char)p->s[p->pos])) {
    xml_set_err("line %d: expected XML name", p->line);
    p->error = 1;
    return NULL;
  }
  size_t start = p->pos;
  while (p->pos < p->len && xml_is_name_char((unsigned char)p->s[p->pos])) p->pos++;
  return xml_strdup_n(p->s + start, p->pos - start);
}

static MylangXmlNode* xp_parse_comment(XmlParser* p) {
  xp_advance(p, 4); /* <!-- */
  size_t start = p->pos;
  while (p->pos < p->len && !xp_starts_with(p, "-->")) {
    if (p->s[p->pos] == '\n') p->line++;
    p->pos++;
  }
  if (!xp_starts_with(p, "-->")) {
    xml_set_err("line %d: unterminated XML comment", p->line);
    p->error = 1;
    return NULL;
  }
  char* txt = xml_strdup_n(p->s + start, p->pos - start);
  xp_advance(p, 3);
  MylangXmlNode* n = xml_new_node(MYLANG_XML_COMMENT);
  n->text = txt;
  return n;
}

static MylangXmlNode* xp_parse_cdata(XmlParser* p) {
  xp_advance(p, 9); /* <![CDATA[ */
  size_t start = p->pos;
  while (p->pos < p->len && !xp_starts_with(p, "]]>")) {
    if (p->s[p->pos] == '\n') p->line++;
    p->pos++;
  }
  if (!xp_starts_with(p, "]]>")) {
    xml_set_err("line %d: unterminated CDATA section", p->line);
    p->error = 1;
    return NULL;
  }
  char* txt = xml_strdup_n(p->s + start, p->pos - start);
  xp_advance(p, 3);
  MylangXmlNode* n = xml_new_node(MYLANG_XML_CDATA);
  n->text = txt;
  return n;
}

static MylangXmlNode* xp_parse_pi(XmlParser* p) {
  xp_advance(p, 2); /* <? */
  char* target = xp_parse_name(p);
  if (!target) return NULL;
  xp_skip_ws(p);
  size_t start = p->pos;
  while (p->pos < p->len && !xp_starts_with(p, "?>")) {
    if (p->s[p->pos] == '\n') p->line++;
    p->pos++;
  }
  if (!xp_starts_with(p, "?>")) {
    mylang_free(target);
    xml_set_err("line %d: unterminated processing instruction", p->line);
    p->error = 1;
    return NULL;
  }
  size_t dlen = p->pos - start;
  while (dlen > 0 && xml_is_ws(p->s[start + dlen - 1])) dlen--;
  char* data = xml_strdup_n(p->s + start, dlen);
  xp_advance(p, 2);
  MylangXmlNode* n = xml_new_node(MYLANG_XML_PI);
  n->name = target;
  n->text = data;
  return n;
}

static int xp_skip_doctype(XmlParser* p) {
  xp_advance(p, 9); /* <!DOCTYPE */
  int depth = 1;
  int in_bracket = 0;
  char quote = 0;
  while (p->pos < p->len && depth > 0) {
    char c = p->s[p->pos];
    if (c == '\n') p->line++;
    if (quote) {
      if (c == quote) quote = 0;
    } else {
      if (c == '"' || c == '\'') quote = c;
      else if (c == '[') in_bracket = 1;
      else if (c == ']') in_bracket = 0;
      else if (!in_bracket && c == '<') depth++;
      else if (!in_bracket && c == '>') depth--;
    }
    p->pos++;
  }
  if (depth != 0) {
    xml_set_err("line %d: unterminated DOCTYPE", p->line);
    p->error = 1;
    return 0;
  }
  return 1;
}

static MylangXmlNode* xp_parse_element(XmlParser* p) {
  int32_t start_line = p->line;
  xp_advance(p, 1); /* '<' */
  char* tag = xp_parse_name(p);
  if (!tag) return NULL;

  MylangXmlNode* elem = xml_new_node(MYLANG_XML_ELEMENT);
  elem->name = tag;

  /* Parse attributes */
  for (;;) {
    int had_ws = (p->pos < p->len && xml_is_ws(p->s[p->pos]));
    xp_skip_ws(p);
    if (p->pos >= p->len) {
      xml_set_err("line %d: unexpected EOF in <%s>", start_line, elem->name);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    if (xp_starts_with(p, "/>")) {
      xp_advance(p, 2);
      return elem;
    }
    if (p->s[p->pos] == '>') {
      xp_advance(p, 1);
      break;
    }
    if (!had_ws) {
      xml_set_err("line %d: expected whitespace before attribute in <%s>", p->line, elem->name);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    char* aname = xp_parse_name(p);
    if (!aname) { mylang_xml_free(elem); return NULL; }
    xp_skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '=') {
      mylang_free(aname);
      xml_set_err("line %d: expected '=' after attribute in <%s>", p->line, elem->name);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    xp_advance(p, 1);
    xp_skip_ws(p);
    if (p->pos >= p->len || (p->s[p->pos] != '"' && p->s[p->pos] != '\'')) {
      mylang_free(aname);
      xml_set_err("line %d: expected quoted attribute value in <%s>", p->line, elem->name);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    char q = p->s[p->pos];
    xp_advance(p, 1);
    size_t vstart = p->pos;
    int32_t vline = p->line;
    while (p->pos < p->len && p->s[p->pos] != q) {
      if (p->s[p->pos] == '<') {
        mylang_free(aname);
        xml_set_err("line %d: unescaped '<' in attribute value", p->line);
        p->error = 1;
        mylang_xml_free(elem);
        return NULL;
      }
      if (p->s[p->pos] == '\n') p->line++;
      p->pos++;
    }
    if (p->pos >= p->len) {
      mylang_free(aname);
      xml_set_err("line %d: unterminated attribute value", vline);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    XmlBuf vb;
    xbuf_init(&vb, p->pos - vstart + 8);
    xml_unescape_into(p->s + vstart, p->pos - vstart, &vb, vline, &p->error);
    xp_advance(p, 1); /* closing quote */
    if (p->error) {
      mylang_free(vb.data);
      mylang_free(aname);
      mylang_xml_free(elem);
      return NULL;
    }
    mylang_xml_set_attr(elem, aname, vb.data);
    mylang_free(vb.data);
    mylang_free(aname);
  }

  /* Parse children until </tag> */
  for (;;) {
    if (p->pos >= p->len) {
      xml_set_err("line %d: unclosed element <%s>", start_line, elem->name);
      p->error = 1;
      mylang_xml_free(elem);
      return NULL;
    }
    if (p->s[p->pos] == '<') {
      if (xp_starts_with(p, "</")) {
        xp_advance(p, 2);
        char* end_tag = xp_parse_name(p);
        if (!end_tag) { mylang_xml_free(elem); return NULL; }
        xp_skip_ws(p);
        if (p->pos >= p->len || p->s[p->pos] != '>') {
          mylang_free(end_tag);
          xml_set_err("line %d: expected '>' in closing tag", p->line);
          p->error = 1;
          mylang_xml_free(elem);
          return NULL;
        }
        xp_advance(p, 1);
        if (strcmp(end_tag, elem->name) != 0) {
          xml_set_err("line %d: mismatched closing tag </%s>, expected </%s>", p->line, end_tag, elem->name);
          mylang_free(end_tag);
          p->error = 1;
          mylang_xml_free(elem);
          return NULL;
        }
        mylang_free(end_tag);
        return elem;
      } else if (xp_starts_with(p, "<!--")) {
        MylangXmlNode* c = xp_parse_comment(p);
        if (!c) { mylang_xml_free(elem); return NULL; }
        mylang_xml_add_child(elem, c);
      } else if (xp_starts_with(p, "<![CDATA[")) {
        MylangXmlNode* c = xp_parse_cdata(p);
        if (!c) { mylang_xml_free(elem); return NULL; }
        mylang_xml_add_child(elem, c);
      } else if (xp_starts_with(p, "<?")) {
        MylangXmlNode* c = xp_parse_pi(p);
        if (!c) { mylang_xml_free(elem); return NULL; }
        mylang_xml_add_child(elem, c);
      } else {
        MylangXmlNode* c = xp_parse_element(p);
        if (!c) { mylang_xml_free(elem); return NULL; }
        mylang_xml_add_child(elem, c);
      }
    } else {
      size_t tstart = p->pos;
      int32_t tline = p->line;
      while (p->pos < p->len && p->s[p->pos] != '<') {
        if (p->s[p->pos] == '\n') p->line++;
        p->pos++;
      }
      /* Normalize CRLF to LF and skip pure whitespace between elements if nothing else? Keep whitespace only if meaningful?
         Standard XML preserves significant text; skip indentation-only whitespace nodes only if purely spaces/newlines?
         Actually, trimming whitespace-only nodes between sibling elements makes DOM child_count predictable & pretty-printing clean! */
      int all_ws = 1;
      for (size_t k = tstart; k < p->pos; ++k) {
        if (!xml_is_ws(p->s[k])) { all_ws = 0; break; }
      }
      if (!all_ws) {
        XmlBuf tb;
        xbuf_init(&tb, p->pos - tstart + 8);
        xml_unescape_into(p->s + tstart, p->pos - tstart, &tb, tline, &p->error);
        if (p->error) {
          mylang_free(tb.data);
          mylang_xml_free(elem);
          return NULL;
        }
        MylangXmlNode* tn = xml_new_node(MYLANG_XML_TEXT);
        tn->text = tb.data;
        mylang_xml_add_child(elem, tn);
      }
    }
  }
}

void* mylang_xml_parse(const char* text) {
  g_xml_err[0] = '\0';
  if (!text || !text[0]) {
    xml_set_err("empty XML document");
    return NULL;
  }
  size_t slen = strlen(text);
  if (slen >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
    text += 3;
    slen -= 3;
  }
  XmlParser p;
  p.s = text;
  p.len = slen;
  p.pos = 0;
  p.line = 1;
  p.error = 0;

  /* Prolog: skip whitespace, <?...?>, <!--...-->, <!DOCTYPE...> */
  for (;;) {
    xp_skip_ws(&p);
    if (p.pos >= p.len) {
      xml_set_err("line %d: no root element found", p.line);
      return NULL;
    }
    if (xp_starts_with(&p, "<?")) {
      MylangXmlNode* pi = xp_parse_pi(&p);
      if (!pi) return NULL;
      mylang_xml_free(pi);
    } else if (xp_starts_with(&p, "<!--")) {
      MylangXmlNode* cm = xp_parse_comment(&p);
      if (!cm) return NULL;
      mylang_xml_free(cm);
    } else if (xp_starts_with(&p, "<!DOCTYPE")) {
      if (!xp_skip_doctype(&p)) return NULL;
    } else {
      break;
    }
  }

  if (p.s[p.pos] != '<' || xp_starts_with(&p, "</")) {
    xml_set_err("line %d: expected root element '<...>'", p.line);
    return NULL;
  }
  MylangXmlNode* root = xp_parse_element(&p);
  if (!root) return NULL;

  /* Epilog: allow trailing whitespace, comments, PIs */
  for (;;) {
    xp_skip_ws(&p);
    if (p.pos >= p.len) break;
    if (xp_starts_with(&p, "<!--")) {
      MylangXmlNode* cm = xp_parse_comment(&p);
      if (!cm) { mylang_xml_free(root); return NULL; }
      mylang_xml_free(cm);
    } else if (xp_starts_with(&p, "<?")) {
      MylangXmlNode* pi = xp_parse_pi(&p);
      if (!pi) { mylang_xml_free(root); return NULL; }
      mylang_xml_free(pi);
    } else {
      xml_set_err("line %d: unexpected trailing content after root element", p.line);
      mylang_xml_free(root);
      return NULL;
    }
  }
  return root;
}

/* ---- Serializer ---- */

static void xml_emit_text_esc(XmlBuf* b, const char* s, int is_attr) {
  if (!s) return;
  for (const char* p = s; *p; ++p) {
    switch (*p) {
      case '&': xbuf_puts(b, "&amp;"); break;
      case '<': xbuf_puts(b, "&lt;"); break;
      case '>': xbuf_puts(b, "&gt;"); break;
      case '"':
        if (is_attr) xbuf_puts(b, "&quot;");
        else xbuf_putc(b, '"');
        break;
      case '\n':
        if (is_attr) xbuf_puts(b, "&#10;");
        else xbuf_putc(b, '\n');
        break;
      case '\r':
        if (is_attr) xbuf_puts(b, "&#13;");
        else xbuf_putc(b, '\r');
        break;
      case '\t':
        if (is_attr) xbuf_puts(b, "&#9;");
        else xbuf_putc(b, '\t');
        break;
      default:
        xbuf_putc(b, *p);
        break;
    }
  }
}

static void xml_emit_indent(XmlBuf* b, int32_t count) {
  for (int32_t i = 0; i < count; ++i) xbuf_putc(b, ' ');
}

static void xml_emit_node(XmlBuf* b, MylangXmlNode* n, int32_t depth, int32_t indent) {
  if (!n) return;
  int pretty = (indent > 0);
  if (n->kind == MYLANG_XML_TEXT) {
    xml_emit_text_esc(b, n->text, 0);
    return;
  }
  if (n->kind == MYLANG_XML_CDATA) {
    if (pretty) xml_emit_indent(b, depth * indent);
    xbuf_puts(b, "<![CDATA[");
    xbuf_puts(b, n->text);
    xbuf_puts(b, "]]>");
    return;
  }
  if (n->kind == MYLANG_XML_COMMENT) {
    if (pretty) xml_emit_indent(b, depth * indent);
    xbuf_puts(b, "<!--");
    xbuf_puts(b, n->text);
    xbuf_puts(b, "-->");
    return;
  }
  if (n->kind == MYLANG_XML_PI) {
    if (pretty) xml_emit_indent(b, depth * indent);
    xbuf_puts(b, "<?");
    xbuf_puts(b, n->name);
    if (n->text && n->text[0]) {
      xbuf_putc(b, ' ');
      xbuf_puts(b, n->text);
    }
    xbuf_puts(b, "?>");
    return;
  }
  if (n->kind != MYLANG_XML_ELEMENT) return;

  if (pretty) xml_emit_indent(b, depth * indent);
  xbuf_putc(b, '<');
  xbuf_puts(b, n->name);
  for (int32_t i = 0; i < n->attr_len; ++i) {
    xbuf_putc(b, ' ');
    xbuf_puts(b, n->attrs[i].name);
    xbuf_puts(b, "=\"");
    xml_emit_text_esc(b, n->attrs[i].val, 1);
    xbuf_putc(b, '"');
  }
  if (n->child_len == 0) {
    xbuf_puts(b, "/>");
    return;
  }
  xbuf_putc(b, '>');

  int inline_children = 1;
  if (pretty) {
    for (int32_t i = 0; i < n->child_len; ++i) {
      if (n->children[i]->kind != MYLANG_XML_TEXT && n->children[i]->kind != MYLANG_XML_CDATA) {
        inline_children = 0;
        break;
      }
    }
  }

  if (!pretty || inline_children) {
    for (int32_t i = 0; i < n->child_len; ++i) {
      xml_emit_node(b, n->children[i], 0, 0);
    }
  } else {
    xbuf_putc(b, '\n');
    for (int32_t i = 0; i < n->child_len; ++i) {
      MylangXmlNode* c = n->children[i];
      if (c->kind == MYLANG_XML_TEXT) {
        xml_emit_indent(b, (depth + 1) * indent);
        xml_emit_text_esc(b, c->text, 0);
      } else {
        xml_emit_node(b, c, depth + 1, indent);
      }
      xbuf_putc(b, '\n');
    }
    xml_emit_indent(b, depth * indent);
  }
  xbuf_puts(b, "</");
  xbuf_puts(b, n->name);
  xbuf_putc(b, '>');
}

char* mylang_xml_stringify(void* np) {
  XmlBuf b;
  xbuf_init(&b, 128);
  xml_emit_node(&b, (MylangXmlNode*)np, 0, 0);
  return b.data;
}

char* mylang_xml_stringify_pretty(void* np, int32_t indent, int32_t with_decl) {
  XmlBuf b;
  xbuf_init(&b, 128);
  if (with_decl) {
    xbuf_puts(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
  }
  xml_emit_node(&b, (MylangXmlNode*)np, 0, indent < 0 ? 0 : indent);
  if (indent > 0 || with_decl) xbuf_putc(&b, '\n');
  return b.data;
}

/* ---- File Helpers ---- */

void* mylang_xml_parse_file(const char* path) {
  g_xml_err[0] = '\0';
  if (!path || !path[0]) {
    xml_set_err("empty file path");
    return NULL;
  }
  FILE* f = fopen(path, "rb");
  if (!f) {
    xml_set_err("cannot open '%s'", path);
    return NULL;
  }
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); xml_set_err("seek failed"); return NULL; }
  long sz = ftell(f);
  if (sz < 0) { fclose(f); xml_set_err("tell failed"); return NULL; }
  rewind(f);
  char* buf = (char*)mylang_alloc((size_t)sz + 1);
  if (!buf) { fclose(f); exit(1); }
  size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
  fclose(f);
  buf[got] = '\0';
  void* root = mylang_xml_parse(buf);
  mylang_free(buf);
  return root;
}

int32_t mylang_xml_save_file(const char* path, void* np, int32_t indent, int32_t with_decl) {
  g_xml_err[0] = '\0';
  if (!path || !path[0]) {
    xml_set_err("empty file path");
    return 0;
  }
  char* text = (indent > 0 || with_decl) ? mylang_xml_stringify_pretty(np, indent, with_decl)
                                         : mylang_xml_stringify(np);
  if (!text) return 0;
  FILE* f = fopen(path, "wb");
  if (!f) {
    mylang_free(text);
    xml_set_err("cannot write '%s'", path);
    return 0;
  }
  size_t n = strlen(text);
  size_t w = n > 0 ? fwrite(text, 1, n, f) : 0;
  fclose(f);
  mylang_free(text);
  return w == n ? 1 : 0;
}
