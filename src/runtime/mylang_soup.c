/* BeautifulSoup4-inspired HTML/XML DOM parser, CSS selector engine,
 * tree navigator, mutator, and serializer for mylang (included by mylang_rt.c). */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void* mylang_regex_compile(const char* pattern);
extern int32_t mylang_regex_is_match(void* rp, const char* text);
extern void mylang_regex_free(void* rp);

static char g_soup_err[256] = {0};

const char* mylang_soup_last_error(void) { return g_soup_err; }

enum {
  SOUP_NODE_DOCUMENT = 0,
  SOUP_NODE_ELEMENT = 1,
  SOUP_NODE_TEXT = 2,
  SOUP_NODE_COMMENT = 3
};

typedef struct {
  char* key;
  char* val;
} SoupAttr;

typedef struct SoupNode SoupNode;
typedef struct MylangSoupDoc MylangSoupDoc;

struct SoupNode {
  int32_t kind;
  char* tag;
  char* text;
  SoupAttr* attrs;
  int32_t attr_len;
  int32_t attr_cap;
  MylangSoupDoc* doc;
  SoupNode* parent;
  SoupNode* first_child;
  SoupNode* last_child;
  SoupNode* prev_sibling;
  SoupNode* next_sibling;
};

struct MylangSoupDoc {
  SoupNode* root;
  SoupNode** detached;
  int32_t det_len;
  int32_t det_cap;
  char** str_pool;
  int32_t str_len;
  int32_t str_cap;
  int32_t xml_mode;
};

typedef struct {
  SoupNode** items;
  int32_t len;
  int32_t cap;
} SoupNodeList;

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} SoupBuf;

static int32_t soup_grow_cap(int32_t cur, int32_t init) {
  if (cur <= 0) return init;
  int32_t n = (cur * 1618 + 999) / 1000;
  return n > cur ? n : cur + 4;
}

static void soupb_reserve(SoupBuf* b, size_t need) {
  if (need <= b->cap) return;
  size_t ncap = b->cap == 0 ? 64 : b->cap;
  while (ncap < need) {
    size_t next = (ncap * 1618 + 999) / 1000;
    ncap = next > ncap ? next : ncap + 32;
  }
  char* nd = (char*)mylang_realloc(b->data, ncap);
  if (!nd) exit(1);
  b->data = nd;
  b->cap = ncap;
}

static void soupb_append_n(SoupBuf* b, const char* s, size_t n) {
  if (n == 0) return;
  soupb_reserve(b, b->len + n + 1);
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void soupb_append(SoupBuf* b, const char* s) {
  if (!s) return;
  soupb_append_n(b, s, strlen(s));
}

static void soupb_push(SoupBuf* b, char c) {
  soupb_reserve(b, b->len + 2);
  b->data[b->len++] = c;
  b->data[b->len] = '\0';
}

static char* soupb_finish(SoupBuf* b) {
  if (!b->data) {
    char* empty = (char*)mylang_alloc(1);
    if (!empty) exit(1);
    empty[0] = '\0';
    return empty;
  }
  b->data[b->len] = '\0';
  return b->data;
}

static char* soup_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* soup_strdup_lower_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  for (size_t i = 0; i < n; ++i) {
    out[i] = (char)tolower((unsigned char)s[i]);
  }
  out[n] = '\0';
  return out;
}

static int soup_stricmp(const char* a, const char* b) {
  if (!a) a = "";
  if (!b) b = "";
  while (*a && *b) {
    int ca = tolower((unsigned char)*a);
    int cb = tolower((unsigned char)*b);
    if (ca != cb) return ca - cb;
    ++a;
    ++b;
  }
  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int soup_strnicmp(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    int ca = tolower((unsigned char)a[i]);
    int cb = tolower((unsigned char)b[i]);
    if (ca != cb) return ca - cb;
    if (ca == 0) return 0;
  }
  return 0;
}

static int soup_is_space(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

/* Encode Unicode codepoint to UTF-8 inside SoupBuf. */
static void soupb_push_utf8(SoupBuf* b, uint32_t cp) {
  if (cp == 0 || cp > 0x10FFFFu) return;
  if (cp < 0x80u) {
    soupb_push(b, (char)cp);
  } else if (cp < 0x800u) {
    soupb_push(b, (char)(0xC0u | (cp >> 6)));
    soupb_push(b, (char)(0x80u | (cp & 0x3Fu)));
  } else if (cp < 0x10000u) {
    soupb_push(b, (char)(0xE0u | (cp >> 12)));
    soupb_push(b, (char)(0x80u | ((cp >> 6) & 0x3Fu)));
    soupb_push(b, (char)(0x80u | (cp & 0x3Fu)));
  } else {
    soupb_push(b, (char)(0xF0u | (cp >> 18)));
    soupb_push(b, (char)(0x80u | ((cp >> 12) & 0x3Fu)));
    soupb_push(b, (char)(0x80u | ((cp >> 6) & 0x3Fu)));
    soupb_push(b, (char)(0x80u | (cp & 0x3Fu)));
  }
}

static char* soup_decode_entities(const char* s, size_t n) {
  SoupBuf b = {0};
  size_t i = 0;
  while (i < n) {
    if (s[i] == '&') {
      size_t semi = i + 1;
      while (semi < n && semi - i <= 12 && s[semi] != ';' && s[semi] != '&' &&
             !soup_is_space(s[semi])) {
        ++semi;
      }
      if (semi < n && s[semi] == ';') {
        const char* ent = s + i + 1;
        size_t elen = semi - (i + 1);
        int matched = 1;
        if (elen >= 2 && ent[0] == '#') {
          uint32_t cp = 0;
          if ((ent[1] == 'x' || ent[1] == 'X') && elen > 2) {
            for (size_t k = 2; k < elen; ++k) {
              char ch = ent[k];
              if (ch >= '0' && ch <= '9') cp = cp * 16 + (uint32_t)(ch - '0');
              else if (ch >= 'a' && ch <= 'f') cp = cp * 16 + (uint32_t)(ch - 'a' + 10);
              else if (ch >= 'A' && ch <= 'F') cp = cp * 16 + (uint32_t)(ch - 'A' + 10);
              else { matched = 0; break; }
            }
          } else {
            for (size_t k = 1; k < elen; ++k) {
              char ch = ent[k];
              if (ch >= '0' && ch <= '9') cp = cp * 10 + (uint32_t)(ch - '0');
              else { matched = 0; break; }
            }
          }
          if (matched && cp > 0) soupb_push_utf8(&b, cp);
          else matched = 0;
        } else if (elen == 3 && strncmp(ent, "amp", 3) == 0) {
          soupb_push(&b, '&');
        } else if (elen == 2 && strncmp(ent, "lt", 2) == 0) {
          soupb_push(&b, '<');
        } else if (elen == 2 && strncmp(ent, "gt", 2) == 0) {
          soupb_push(&b, '>');
        } else if (elen == 4 && strncmp(ent, "quot", 4) == 0) {
          soupb_push(&b, '"');
        } else if (elen == 4 && strncmp(ent, "apos", 4) == 0) {
          soupb_push(&b, '\'');
        } else if (elen == 4 && strncmp(ent, "nbsp", 4) == 0) {
          soupb_push(&b, ' ');
        } else if (elen == 4 && strncmp(ent, "copy", 4) == 0) {
          soupb_push_utf8(&b, 0x00A9u);
        } else if (elen == 3 && strncmp(ent, "reg", 3) == 0) {
          soupb_push_utf8(&b, 0x00AEu);
        } else if (elen == 5 && strncmp(ent, "trade", 5) == 0) {
          soupb_push_utf8(&b, 0x2122u);
        } else if (elen == 5 && strncmp(ent, "mdash", 5) == 0) {
          soupb_push_utf8(&b, 0x2014u);
        } else if (elen == 5 && strncmp(ent, "ndash", 5) == 0) {
          soupb_push_utf8(&b, 0x2013u);
        } else if (elen == 6 && strncmp(ent, "hellip", 6) == 0) {
          soupb_push_utf8(&b, 0x2026u);
        } else if (elen == 5 && strncmp(ent, "laquo", 5) == 0) {
          soupb_push_utf8(&b, 0x00ABu);
        } else if (elen == 5 && strncmp(ent, "raquo", 5) == 0) {
          soupb_push_utf8(&b, 0x00BBu);
        } else {
          matched = 0;
        }
        if (matched) {
          i = semi + 1;
          continue;
        }
      }
    }
    soupb_push(&b, s[i++]);
  }
  return soupb_finish(&b);
}

static SoupNode* soup_node_new(MylangSoupDoc* doc, int32_t kind,
                               const char* tag, const char* text) {
  SoupNode* n = (SoupNode*)mylang_calloc(1, sizeof(SoupNode));
  if (!n) exit(1);
  n->kind = kind;
  n->doc = doc;
  if (tag) {
    n->tag = (doc && doc->xml_mode) ? soup_strdup_n(tag, strlen(tag))
                                    : soup_strdup_lower_n(tag, strlen(tag));
  }
  if (text) n->text = soup_strdup_n(text, strlen(text));
  return n;
}

static void soup_node_free_recursive(SoupNode* n) {
  if (!n) return;
  SoupNode* c = n->first_child;
  while (c) {
    SoupNode* next = c->next_sibling;
    soup_node_free_recursive(c);
    c = next;
  }
  mylang_free(n->tag);
  mylang_free(n->text);
  for (int32_t i = 0; i < n->attr_len; ++i) {
    mylang_free(n->attrs[i].key);
    mylang_free(n->attrs[i].val);
  }
  mylang_free(n->attrs);
  mylang_free(n);
}

static void soup_doc_track_detached(MylangSoupDoc* doc, SoupNode* n) {
  if (!doc || !n) return;
  for (int32_t i = 0; i < doc->det_len; ++i) {
    if (doc->detached[i] == n) return;
  }
  if (doc->det_len >= doc->det_cap) {
    int32_t ncap = soup_grow_cap(doc->det_cap, 8);
    SoupNode** nd = (SoupNode**)mylang_realloc(doc->detached, (size_t)ncap * sizeof(SoupNode*));
    if (!nd) exit(1);
    doc->detached = nd;
    doc->det_cap = ncap;
  }
  doc->detached[doc->det_len++] = n;
}

static void soup_doc_untrack_detached(MylangSoupDoc* doc, SoupNode* n) {
  if (!doc || !n) return;
  for (int32_t i = 0; i < doc->det_len; ++i) {
    if (doc->detached[i] == n) {
      doc->detached[i] = doc->detached[--doc->det_len];
      return;
    }
  }
}

static const char* soup_doc_track_str(MylangSoupDoc* doc, char* owned) {
  if (!owned) return "";
  if (!doc) return owned;
  if (doc->str_len >= doc->str_cap) {
    int32_t ncap = soup_grow_cap(doc->str_cap, 16);
    char** np = (char**)mylang_realloc(doc->str_pool, (size_t)ncap * sizeof(char*));
    if (!np) exit(1);
    doc->str_pool = np;
    doc->str_cap = ncap;
  }
  doc->str_pool[doc->str_len++] = owned;
  return owned;
}

static void soup_unlink(SoupNode* n) {
  if (!n || !n->parent) return;
  SoupNode* p = n->parent;
  if (n->prev_sibling) n->prev_sibling->next_sibling = n->next_sibling;
  else p->first_child = n->next_sibling;
  if (n->next_sibling) n->next_sibling->prev_sibling = n->prev_sibling;
  else p->last_child = n->prev_sibling;
  n->parent = NULL;
  n->prev_sibling = NULL;
  n->next_sibling = NULL;
}

static void soup_append_child(SoupNode* parent, SoupNode* child) {
  if (!parent || !child || parent == child) return;
  if (child->parent) soup_unlink(child);
  if (child->doc) soup_doc_untrack_detached(child->doc, child);
  child->doc = parent->doc;
  child->parent = parent;
  child->prev_sibling = parent->last_child;
  child->next_sibling = NULL;
  if (parent->last_child) parent->last_child->next_sibling = child;
  else parent->first_child = child;
  parent->last_child = child;
}

static void soup_node_set_attr_owned(SoupNode* n, char* key_lower, char* val) {
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (strcmp(n->attrs[i].key, key_lower) == 0) {
      mylang_free(key_lower);
      mylang_free(n->attrs[i].val);
      n->attrs[i].val = val;
      return;
    }
  }
  if (n->attr_len >= n->attr_cap) {
    int32_t ncap = soup_grow_cap(n->attr_cap, 4);
    SoupAttr* na = (SoupAttr*)mylang_realloc(n->attrs, (size_t)ncap * sizeof(SoupAttr));
    if (!na) exit(1);
    n->attrs = na;
    n->attr_cap = ncap;
  }
  n->attrs[n->attr_len].key = key_lower;
  n->attrs[n->attr_len].val = val;
  n->attr_len++;
}

static const char* soup_node_get_attr(const SoupNode* n, const char* key) {
  if (!n || !key) return NULL;
  int is_xml = (n->doc && n->doc->xml_mode);
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (is_xml ? (strcmp(n->attrs[i].key, key) == 0)
               : (soup_stricmp(n->attrs[i].key, key) == 0)) {
      return n->attrs[i].val;
    }
  }
  return NULL;
}

static int soup_is_void_tag(const char* tag) {
  static const char* const kVoids[] = {
      "area", "base", "br", "col", "embed", "hr", "img",
      "input", "link", "meta", "param", "source", "track", "wbr", NULL};
  for (int i = 0; kVoids[i]; ++i) {
    if (strcmp(tag, kVoids[i]) == 0) return 1;
  }
  return 0;
}

static int soup_is_raw_text_tag(const char* tag) {
  return strcmp(tag, "script") == 0 || strcmp(tag, "style") == 0 ||
         strcmp(tag, "textarea") == 0 || strcmp(tag, "title") == 0;
}

static int soup_auto_closes_p(const char* tag) {
  static const char* const kBlocks[] = {
      "p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "li",
      "table", "section", "article", "header", "footer", "nav", "main",
      "blockquote", "pre", "hr", "form", "dl", "dt", "dd", "aside", NULL};
  for (int i = 0; kBlocks[i]; ++i) {
    if (strcmp(tag, kBlocks[i]) == 0) return 1;
  }
  return 0;
}

static int soup_should_auto_close(const char* open_tag, const char* new_tag) {
  if (strcmp(open_tag, "p") == 0 && soup_auto_closes_p(new_tag)) return 1;
  if (strcmp(open_tag, "li") == 0 && strcmp(new_tag, "li") == 0) return 1;
  if ((strcmp(open_tag, "dt") == 0 || strcmp(open_tag, "dd") == 0) &&
      (strcmp(new_tag, "dt") == 0 || strcmp(new_tag, "dd") == 0)) return 1;
  if ((strcmp(open_tag, "td") == 0 || strcmp(open_tag, "th") == 0) &&
      (strcmp(new_tag, "td") == 0 || strcmp(new_tag, "th") == 0 ||
       strcmp(new_tag, "tr") == 0)) return 1;
  if (strcmp(open_tag, "tr") == 0 && strcmp(new_tag, "tr") == 0) return 1;
  if (strcmp(open_tag, "option") == 0 && strcmp(new_tag, "option") == 0) return 1;
  return 0;
}

/* Parse HTML or XML string into a MylangSoupDoc. */
static void* soup_parse_internal(const char* html, int32_t xml_mode) {
  g_soup_err[0] = '\0';
  if (!html) html = "";
  MylangSoupDoc* doc = (MylangSoupDoc*)mylang_calloc(1, sizeof(MylangSoupDoc));
  if (!doc) exit(1);
  doc->xml_mode = xml_mode ? 1 : 0;
  doc->root = soup_node_new(doc, SOUP_NODE_DOCUMENT, "#document", NULL);

  SoupNode* cur = doc->root;
  size_t len = strlen(html);
  size_t i = 0;

  while (i < len) {
    if (html[i] != '<') {
      size_t start = i;
      while (i < len && html[i] != '<') ++i;
      if (i > start) {
        SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, NULL);
        tn->text = soup_decode_entities(html + start, i - start);
        soup_append_child(cur, tn);
      }
      continue;
    }

    /* Comment: <!-- ... --> */
    if (i + 4 <= len && strncmp(html + i, "<!--", 4) == 0) {
      size_t cstart = i + 4;
      const char* end = strstr(html + cstart, "-->");
      size_t cend = end ? (size_t)(end - html) : len;
      SoupNode* cn = soup_node_new(doc, SOUP_NODE_COMMENT, NULL, NULL);
      cn->text = soup_strdup_n(html + cstart, cend - cstart);
      soup_append_child(cur, cn);
      i = end ? cend + 3 : len;
      continue;
    }

    /* CDATA: <![CDATA[ ... ]]> */
    if (i + 9 <= len && soup_strnicmp(html + i, "<![cdata[", 9) == 0) {
      size_t cstart = i + 9;
      const char* end = strstr(html + cstart, "]]>");
      size_t cend = end ? (size_t)(end - html) : len;
      SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, NULL);
      tn->text = soup_strdup_n(html + cstart, cend - cstart);
      soup_append_child(cur, tn);
      i = end ? cend + 3 : len;
      continue;
    }

    /* DOCTYPE or processing instruction: <! ... > or <? ... > */
    if (i + 1 < len && (html[i + 1] == '!' || html[i + 1] == '?')) {
      while (i < len && html[i] != '>') ++i;
      if (i < len) ++i;
      continue;
    }

    /* Closing tag: </tag> */
    if (i + 1 < len && html[i + 1] == '/') {
      i += 2;
      while (i < len && soup_is_space(html[i])) ++i;
      size_t tstart = i;
      while (i < len && !soup_is_space(html[i]) && html[i] != '>') ++i;
      char* cname = doc->xml_mode ? soup_strdup_n(html + tstart, i - tstart)
                                  : soup_strdup_lower_n(html + tstart, i - tstart);
      while (i < len && html[i] != '>') ++i;
      if (i < len) ++i;

      /* Find matching ancestor */
      SoupNode* match = cur;
      while (match && match->kind == SOUP_NODE_ELEMENT) {
        if (match->tag && strcmp(match->tag, cname) == 0) break;
        match = match->parent;
      }
      if (match && match->kind == SOUP_NODE_ELEMENT && match->parent) {
        cur = match->parent;
      }
      mylang_free(cname);
      continue;
    }

    /* Opening tag: <tag ...> */
    if (i + 1 < len && (isalpha((unsigned char)html[i + 1]) || html[i + 1] == '_')) {
      i += 1;
      size_t tstart = i;
      while (i < len && !soup_is_space(html[i]) && html[i] != '>' && html[i] != '/') ++i;
      char* tname = doc->xml_mode ? soup_strdup_n(html + tstart, i - tstart)
                                  : soup_strdup_lower_n(html + tstart, i - tstart);

      /* Implicit auto-close for forgiving HTML parsing */
      if (!doc->xml_mode) {
        while (cur->kind == SOUP_NODE_ELEMENT && cur->tag &&
               soup_should_auto_close(cur->tag, tname)) {
          cur = cur->parent;
        }
      }

      SoupNode* elem = soup_node_new(doc, SOUP_NODE_ELEMENT, NULL, NULL);
      elem->tag = tname;

      int self_closing = 0;
      while (i < len) {
        while (i < len && soup_is_space(html[i])) ++i;
        if (i >= len) break;
        if (html[i] == '>') {
          ++i;
          break;
        }
        if (html[i] == '/' && i + 1 < len && html[i + 1] == '>') {
          self_closing = 1;
          i += 2;
          break;
        }
        if (html[i] == '/') {
          ++i;
          continue;
        }
        size_t kstart = i;
        while (i < len && !soup_is_space(html[i]) && html[i] != '=' &&
               html[i] != '>' && html[i] != '/') {
          ++i;
        }
        if (i == kstart) {
          ++i;
          continue;
        }
        char* akey = doc->xml_mode ? soup_strdup_n(html + kstart, i - kstart)
                                   : soup_strdup_lower_n(html + kstart, i - kstart);
        while (i < len && soup_is_space(html[i])) ++i;
        char* aval = NULL;
        if (i < len && html[i] == '=') {
          ++i;
          while (i < len && soup_is_space(html[i])) ++i;
          if (i < len && (html[i] == '"' || html[i] == '\'')) {
            char q = html[i++];
            size_t vstart = i;
            while (i < len && html[i] != q) ++i;
            aval = soup_decode_entities(html + vstart, i - vstart);
            if (i < len && html[i] == q) ++i;
          } else {
            size_t vstart = i;
            while (i < len && !soup_is_space(html[i]) && html[i] != '>' &&
                   !(html[i] == '/' && i + 1 < len && html[i + 1] == '>')) {
              ++i;
            }
            aval = soup_decode_entities(html + vstart, i - vstart);
          }
        } else {
          aval = soup_strdup_n("", 0);
        }
        soup_node_set_attr_owned(elem, akey, aval);
      }

      soup_append_child(cur, elem);

      if (!self_closing && (doc->xml_mode || !soup_is_void_tag(elem->tag))) {
        if (!doc->xml_mode && soup_is_raw_text_tag(elem->tag)) {
          /* Scan verbatim until matching </tag> */
          size_t rstart = i;
          size_t tlen = strlen(elem->tag);
          size_t rend = len;
          while (i < len) {
            if (html[i] == '<' && i + 2 + tlen <= len && html[i + 1] == '/' &&
                soup_strnicmp(html + i + 2, elem->tag, tlen) == 0) {
              char after = (i + 2 + tlen < len) ? html[i + 2 + tlen] : '>';
              if (after == '>' || soup_is_space(after)) {
                rend = i;
                i += 2 + tlen;
                while (i < len && html[i] != '>') ++i;
                if (i < len) ++i;
                break;
              }
            }
            ++i;
          }
          if (rend > rstart) {
            SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, NULL);
            if (strcmp(elem->tag, "title") == 0 || strcmp(elem->tag, "textarea") == 0) {
              tn->text = soup_decode_entities(html + rstart, rend - rstart);
            } else {
              tn->text = soup_strdup_n(html + rstart, rend - rstart);
            }
            soup_append_child(elem, tn);
          }
        } else {
          cur = elem;
        }
      }
      continue;
    }

    /* Lone '<' treated as text */
    SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, "<");
    soup_append_child(cur, tn);
    ++i;
  }

  return doc;
}

void* mylang_soup_parse(const char* html) {
  return soup_parse_internal(html, 0);
}

void* mylang_soup_parse_xml(const char* xml) {
  return soup_parse_internal(xml, 1);
}

static void* soup_parse_file_internal(const char* path, int32_t xml_mode) {
  g_soup_err[0] = '\0';
  if (!path || !path[0]) {
    snprintf(g_soup_err, sizeof(g_soup_err), "empty file path");
    return NULL;
  }
  FILE* f = fopen(path, "rb");
  if (!f) {
    snprintf(g_soup_err, sizeof(g_soup_err), "cannot open file: %s", path);
    return NULL;
  }
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    snprintf(g_soup_err, sizeof(g_soup_err), "failed to seek file: %s", path);
    return NULL;
  }
  long sz = ftell(f);
  if (sz < 0) sz = 0;
  rewind(f);
  char* buf = (char*)mylang_alloc((size_t)sz + 1);
  if (!buf) {
    fclose(f);
    exit(1);
  }
  size_t nr = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
  fclose(f);
  buf[nr] = '\0';
  void* doc = soup_parse_internal(buf, xml_mode);
  mylang_free(buf);
  return doc;
}

void* mylang_soup_parse_file(const char* path) {
  return soup_parse_file_internal(path, 0);
}

void* mylang_soup_parse_xml_file(const char* path) {
  return soup_parse_file_internal(path, 1);
}

void mylang_soup_free(void* dp) {
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  if (!doc) return;
  soup_node_free_recursive(doc->root);
  for (int32_t i = 0; i < doc->det_len; ++i) {
    soup_node_free_recursive(doc->detached[i]);
  }
  mylang_free(doc->detached);
  for (int32_t i = 0; i < doc->str_len; ++i) {
    mylang_free(doc->str_pool[i]);
  }
  mylang_free(doc->str_pool);
  mylang_free(doc);
}

void* mylang_soup_root(void* dp) {
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  return doc ? (void*)doc->root : NULL;
}

void* mylang_soup_new_tag(void* dp, const char* name, const char* text) {
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  if (!doc || !name || !name[0]) return NULL;
  SoupNode* elem = soup_node_new(doc, SOUP_NODE_ELEMENT, name, NULL);
  if (text && text[0]) {
    SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, text);
    soup_append_child(elem, tn);
  }
  soup_doc_track_detached(doc, elem);
  return elem;
}

void* mylang_soup_new_text(void* dp, const char* text) {
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  if (!doc) return NULL;
  SoupNode* tn = soup_node_new(doc, SOUP_NODE_TEXT, NULL, text ? text : "");
  soup_doc_track_detached(doc, tn);
  return tn;
}

void* mylang_soup_new_comment(void* dp, const char* text) {
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  if (!doc) return NULL;
  SoupNode* cn = soup_node_new(doc, SOUP_NODE_COMMENT, NULL, text ? text : "");
  soup_doc_track_detached(doc, cn);
  return cn;
}

/* ---- NodeList helpers ---- */

static SoupNodeList* soup_list_new(void) {
  SoupNodeList* l = (SoupNodeList*)mylang_calloc(1, sizeof(SoupNodeList));
  if (!l) exit(1);
  return l;
}

static void soup_list_push(SoupNodeList* l, SoupNode* n) {
  if (!l || !n) return;
  if (l->len >= l->cap) {
    int32_t ncap = soup_grow_cap(l->cap, 8);
    SoupNode** ni = (SoupNode**)mylang_realloc(l->items, (size_t)ncap * sizeof(SoupNode*));
    if (!ni) exit(1);
    l->items = ni;
    l->cap = ncap;
  }
  l->items[l->len++] = n;
}

static int soup_list_contains(const SoupNodeList* l, const SoupNode* n) {
  for (int32_t i = 0; i < l->len; ++i) {
    if (l->items[i] == n) return 1;
  }
  return 0;
}

int32_t mylang_soup_list_len(void* lp) {
  return lp ? ((SoupNodeList*)lp)->len : 0;
}

void* mylang_soup_list_at(void* lp, int32_t idx) {
  SoupNodeList* l = (SoupNodeList*)lp;
  if (!l || idx < 0 || idx >= l->len) return NULL;
  return l->items[idx];
}

void mylang_soup_list_free(void* lp) {
  SoupNodeList* l = (SoupNodeList*)lp;
  if (!l) return;
  mylang_free(l->items);
  mylang_free(l);
}

/* ---- Node inspection ---- */

int32_t mylang_soup_node_kind(void* np) {
  return np ? ((SoupNode*)np)->kind : -1;
}

const char* mylang_soup_node_tag(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !n->tag) return "";
  return n->tag;
}

int32_t mylang_soup_node_attr_count(void* np) {
  SoupNode* n = (SoupNode*)np;
  return n ? n->attr_len : 0;
}

const char* mylang_soup_node_attr_key(void* np, int32_t idx) {
  SoupNode* n = (SoupNode*)np;
  if (!n || idx < 0 || idx >= n->attr_len) return "";
  return n->attrs[idx].key;
}

const char* mylang_soup_node_attr_val(void* np, int32_t idx) {
  SoupNode* n = (SoupNode*)np;
  if (!n || idx < 0 || idx >= n->attr_len) return "";
  return n->attrs[idx].val;
}

int32_t mylang_soup_node_has_attr(void* np, const char* key) {
  return soup_node_get_attr((SoupNode*)np, key) != NULL ? 1 : 0;
}

const char* mylang_soup_node_get_attr(void* np, const char* key, const char* fallback) {
  const char* v = soup_node_get_attr((SoupNode*)np, key);
  if (v) return v;
  return fallback ? fallback : "";
}

int32_t mylang_soup_node_equals(void* ap, void* bp) {
  return (ap != NULL && ap == bp) ? 1 : 0;
}

void mylang_soup_node_set_name(void* np, const char* name) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !name || !name[0]) return;
  mylang_free(n->tag);
  int is_xml = (n->doc && n->doc->xml_mode);
  n->tag = is_xml ? soup_strdup_n(name, strlen(name))
                  : soup_strdup_lower_n(name, strlen(name));
}

void mylang_soup_node_set_attr(void* np, const char* key, const char* val) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !key || !key[0]) return;
  int is_xml = (n->doc && n->doc->xml_mode);
  char* kdup = is_xml ? soup_strdup_n(key, strlen(key))
                      : soup_strdup_lower_n(key, strlen(key));
  soup_node_set_attr_owned(n, kdup,
                           soup_strdup_n(val ? val : "", val ? strlen(val) : 0));
}

void mylang_soup_node_remove_attr(void* np, const char* key) {
  SoupNode* n = (SoupNode*)np;
  if (!n || !key) return;
  int is_xml = (n->doc && n->doc->xml_mode);
  for (int32_t i = 0; i < n->attr_len; ++i) {
    if (is_xml ? (strcmp(n->attrs[i].key, key) == 0)
               : (soup_stricmp(n->attrs[i].key, key) == 0)) {
      mylang_free(n->attrs[i].key);
      mylang_free(n->attrs[i].val);
      for (int32_t j = i + 1; j < n->attr_len; ++j) {
        n->attrs[j - 1] = n->attrs[j];
      }
      n->attr_len--;
      return;
    }
  }
}

static int soup_has_word_token(const char* haystack, const char* needle, size_t nlen) {
  if (!haystack || !needle || nlen == 0) return 0;
  const char* p = haystack;
  while (*p) {
    while (*p && soup_is_space(*p)) ++p;
    if (!*p) break;
    const char* start = p;
    while (*p && !soup_is_space(*p)) ++p;
    if ((size_t)(p - start) == nlen && strncmp(start, needle, nlen) == 0) return 1;
  }
  return 0;
}

int32_t mylang_soup_node_has_class(void* np, const char* cls) {
  if (!np || !cls || !cls[0]) return 0;
  const char* attr = soup_node_get_attr((SoupNode*)np, "class");
  if (!attr) return 0;
  /* Support space-separated multi-class check: all tokens must match */
  const char* p = cls;
  int any = 0;
  while (*p) {
    while (*p && soup_is_space(*p)) ++p;
    if (!*p) break;
    const char* s = p;
    while (*p && !soup_is_space(*p)) ++p;
    any = 1;
    if (!soup_has_word_token(attr, s, (size_t)(p - s))) return 0;
  }
  return any;
}

void mylang_soup_node_add_class(void* np, const char* cls) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !cls || !cls[0]) return;
  if (mylang_soup_node_has_class(np, cls)) return;
  const char* cur = soup_node_get_attr(n, "class");
  SoupBuf b = {0};
  if (cur && cur[0]) {
    soupb_append(&b, cur);
    soupb_push(&b, ' ');
  }
  soupb_append(&b, cls);
  char* res = soupb_finish(&b);
  mylang_soup_node_set_attr(np, "class", res);
  mylang_free(res);
}

void mylang_soup_node_remove_class(void* np, const char* cls) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !cls || !cls[0]) return;
  const char* cur = soup_node_get_attr(n, "class");
  if (!cur || !cur[0]) return;
  size_t clen = strlen(cls);
  SoupBuf b = {0};
  const char* p = cur;
  while (*p) {
    while (*p && soup_is_space(*p)) ++p;
    if (!*p) break;
    const char* s = p;
    while (*p && !soup_is_space(*p)) ++p;
    size_t tok_len = (size_t)(p - s);
    if (tok_len == clen && strncmp(s, cls, clen) == 0) continue;
    if (b.len > 0) soupb_push(&b, ' ');
    soupb_append_n(&b, s, tok_len);
  }
  char* res = soupb_finish(&b);
  if (res[0] == '\0') mylang_soup_node_remove_attr(np, "class");
  else mylang_soup_node_set_attr(np, "class", res);
  mylang_free(res);
}

int32_t mylang_soup_node_toggle_class(void* np, const char* cls) {
  if (!np || !cls || !cls[0]) return 0;
  if (mylang_soup_node_has_class(np, cls)) {
    mylang_soup_node_remove_class(np, cls);
    return 0;
  }
  mylang_soup_node_add_class(np, cls);
  return 1;
}

/* ---- Text extraction ---- */

static void soup_collect_text(const SoupNode* n, SoupBuf* b, const char* sep, int strip) {
  if (!n) return;
  if (n->kind == SOUP_NODE_TEXT && n->text) {
    const char* s = n->text;
    size_t len = strlen(s);
    if (strip) {
      while (len > 0 && soup_is_space(*s)) { ++s; --len; }
      while (len > 0 && soup_is_space(s[len - 1])) { --len; }
      if (len == 0) return;
    }
    if (b->len > 0 && sep && sep[0]) soupb_append(b, sep);
    soupb_append_n(b, s, len);
    return;
  }
  if (n->kind == SOUP_NODE_COMMENT) return;
  for (const SoupNode* c = n->first_child; c; c = c->next_sibling) {
    soup_collect_text(c, b, sep, strip);
  }
}

const char* mylang_soup_node_get_text(void* np, const char* sep, int32_t strip) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return "";
  SoupBuf b = {0};
  if (n->kind == SOUP_NODE_COMMENT && n->text) {
    soupb_append(&b, n->text);
  } else {
    soup_collect_text(n, &b, sep ? sep : "", strip ? 1 : 0);
  }
  return soup_doc_track_str(n->doc, soupb_finish(&b));
}

const char* mylang_soup_node_text_clean(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return "";
  SoupBuf raw = {0};
  soup_collect_text(n, &raw, " ", 0);
  const char* s = raw.data ? raw.data : "";
  SoupBuf out = {0};
  int in_space = 1; /* skip leading whitespace */
  for (const char* p = s; *p; ++p) {
    if (soup_is_space(*p)) {
      if (!in_space) {
        soupb_push(&out, ' ');
        in_space = 1;
      }
    } else {
      soupb_push(&out, *p);
      in_space = 0;
    }
  }
  if (out.len > 0 && out.data[out.len - 1] == ' ') {
    out.data[--out.len] = '\0';
  }
  mylang_free(raw.data);
  return soup_doc_track_str(n->doc, soupb_finish(&out));
}

/* ---- HTML serialization & prettify ---- */

static void soupb_append_escaped_text(SoupBuf* b, const char* s) {
  if (!s) return;
  for (const char* p = s; *p; ++p) {
    if (*p == '&') soupb_append(b, "&amp;");
    else if (*p == '<') soupb_append(b, "&lt;");
    else if (*p == '>') soupb_append(b, "&gt;");
    else soupb_push(b, *p);
  }
}

static void soupb_append_escaped_attr(SoupBuf* b, const char* s) {
  if (!s) return;
  for (const char* p = s; *p; ++p) {
    if (*p == '&') soupb_append(b, "&amp;");
    else if (*p == '"') soupb_append(b, "&quot;");
    else if (*p == '<') soupb_append(b, "&lt;");
    else if (*p == '>') soupb_append(b, "&gt;");
    else soupb_push(b, *p);
  }
}

static void soup_serialize_node(const SoupNode* n, SoupBuf* b, int pretty, int depth, int indent) {
  if (!n) return;
  if (n->kind == SOUP_NODE_DOCUMENT) {
    for (const SoupNode* c = n->first_child; c; c = c->next_sibling) {
      soup_serialize_node(c, b, pretty, depth, indent);
    }
    return;
  }
  if (n->kind == SOUP_NODE_TEXT) {
    if (!n->text) return;
    int raw = (n->parent && n->parent->kind == SOUP_NODE_ELEMENT && n->parent->tag &&
               (strcmp(n->parent->tag, "script") == 0 || strcmp(n->parent->tag, "style") == 0));
    if (pretty) {
      const char* s = n->text;
      size_t len = strlen(s);
      while (len > 0 && soup_is_space(*s)) { ++s; --len; }
      while (len > 0 && soup_is_space(s[len - 1])) { --len; }
      if (len == 0) return;
      for (int k = 0; k < depth * indent; ++k) soupb_push(b, ' ');
      if (raw) {
        soupb_append_n(b, s, len);
      } else {
        char* tmp = soup_strdup_n(s, len);
        soupb_append_escaped_text(b, tmp);
        mylang_free(tmp);
      }
      soupb_push(b, '\n');
    } else {
      if (raw) soupb_append(b, n->text);
      else soupb_append_escaped_text(b, n->text);
    }
    return;
  }
  if (n->kind == SOUP_NODE_COMMENT) {
    if (pretty) {
      for (int k = 0; k < depth * indent; ++k) soupb_push(b, ' ');
    }
    soupb_append(b, "<!--");
    if (n->text) soupb_append(b, n->text);
    soupb_append(b, "-->");
    if (pretty) soupb_push(b, '\n');
    return;
  }

  /* Element */
  if (pretty) {
    for (int k = 0; k < depth * indent; ++k) soupb_push(b, ' ');
  }
  soupb_push(b, '<');
  soupb_append(b, n->tag ? n->tag : "");
  for (int32_t i = 0; i < n->attr_len; ++i) {
    soupb_push(b, ' ');
    soupb_append(b, n->attrs[i].key);
    if (n->attrs[i].val && n->attrs[i].val[0] != '\0') {
      soupb_append(b, "=\"");
      soupb_append_escaped_attr(b, n->attrs[i].val);
      soupb_push(b, '"');
    }
  }
  int is_xml = (n->doc && n->doc->xml_mode);
  if (is_xml && !n->first_child) {
    soupb_append(b, "/>");
    if (pretty) soupb_push(b, '\n');
    return;
  }
  soupb_push(b, '>');

  if (!is_xml && n->tag && soup_is_void_tag(n->tag)) {
    if (pretty) soupb_push(b, '\n');
    return;
  }

  /* Compact single-line pretty printing for empty elements or short single-text leaves */
  if (pretty) {
    if (!n->first_child) {
      soupb_append(b, "</");
      soupb_append(b, n->tag ? n->tag : "");
      soupb_append(b, ">\n");
      return;
    }
    if (n->first_child == n->last_child && n->first_child->kind == SOUP_NODE_TEXT &&
        n->first_child->text) {
      const char* s = n->first_child->text;
      size_t len = strlen(s);
      while (len > 0 && soup_is_space(*s)) { ++s; --len; }
      while (len > 0 && soup_is_space(s[len - 1])) { --len; }
      if (len <= 80 && memchr(s, '\n', len) == NULL) {
        int raw = (n->tag && (strcmp(n->tag, "script") == 0 || strcmp(n->tag, "style") == 0));
        if (raw) {
          soupb_append_n(b, s, len);
        } else if (len > 0) {
          char* tmp = soup_strdup_n(s, len);
          soupb_append_escaped_text(b, tmp);
          mylang_free(tmp);
        }
        soupb_append(b, "</");
        soupb_append(b, n->tag ? n->tag : "");
        soupb_append(b, ">\n");
        return;
      }
    }
    soupb_push(b, '\n');
  }

  for (const SoupNode* c = n->first_child; c; c = c->next_sibling) {
    soup_serialize_node(c, b, pretty, depth + 1, indent);
  }
  if (pretty) {
    for (int k = 0; k < depth * indent; ++k) soupb_push(b, ' ');
  }
  soupb_append(b, "</");
  soupb_append(b, n->tag ? n->tag : "");
  soupb_push(b, '>');
  if (pretty) soupb_push(b, '\n');
}

const char* mylang_soup_node_outer_html(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return "";
  SoupBuf b = {0};
  soup_serialize_node(n, &b, 0, 0, 0);
  return soup_doc_track_str(n->doc, soupb_finish(&b));
}

const char* mylang_soup_node_inner_html(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return "";
  SoupBuf b = {0};
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    soup_serialize_node(c, &b, 0, 0, 0);
  }
  return soup_doc_track_str(n->doc, soupb_finish(&b));
}

const char* mylang_soup_node_prettify(void* np, int32_t indent) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return "";
  if (indent < 0) indent = 2;
  SoupBuf b = {0};
  soup_serialize_node(n, &b, 1, 0, indent);
  return soup_doc_track_str(n->doc, soupb_finish(&b));
}

int32_t mylang_soup_save_file(void* dp, const char* path, int32_t pretty, int32_t indent) {
  g_soup_err[0] = '\0';
  MylangSoupDoc* doc = (MylangSoupDoc*)dp;
  if (!doc || !doc->root || !path || !path[0]) {
    snprintf(g_soup_err, sizeof(g_soup_err), "invalid document or file path");
    return 0;
  }
  SoupBuf b = {0};
  soup_serialize_node(doc->root, &b, pretty ? 1 : 0, 0, indent < 0 ? 2 : indent);
  char* out = soupb_finish(&b);
  FILE* f = fopen(path, "wb");
  if (!f) {
    snprintf(g_soup_err, sizeof(g_soup_err), "cannot write file: %s", path);
    mylang_free(out);
    return 0;
  }
  size_t len = strlen(out);
  size_t nw = len > 0 ? fwrite(out, 1, len, f) : 0;
  int rc = fclose(f);
  mylang_free(out);
  if (nw != len || rc != 0) {
    snprintf(g_soup_err, sizeof(g_soup_err), "failed writing file: %s", path);
    return 0;
  }
  return 1;
}

/* ---- Tree navigation ---- */

void* mylang_soup_node_parent(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n || !n->parent || n->parent->kind == SOUP_NODE_DOCUMENT) return NULL;
  return n->parent;
}

void* mylang_soup_node_next_sibling(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return NULL;
  SoupNode* s = n->next_sibling;
  while (s && s->kind != SOUP_NODE_ELEMENT) s = s->next_sibling;
  return s;
}

void* mylang_soup_node_prev_sibling(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return NULL;
  SoupNode* s = n->prev_sibling;
  while (s && s->kind != SOUP_NODE_ELEMENT) s = s->prev_sibling;
  return s;
}

void* mylang_soup_node_children(void* np, int32_t include_non_elements) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    if (include_non_elements || c->kind == SOUP_NODE_ELEMENT) {
      soup_list_push(out, c);
    }
  }
  return out;
}

static void soup_collect_descendants(SoupNode* n, SoupNodeList* out) {
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    if (c->kind == SOUP_NODE_ELEMENT) soup_list_push(out, c);
    soup_collect_descendants(c, out);
  }
}

void* mylang_soup_node_descendants(void* np) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (n) soup_collect_descendants(n, out);
  return out;
}

static void soup_collect_text_nodes(SoupNode* n, SoupNodeList* out) {
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    if (c->kind == SOUP_NODE_TEXT && c->text) {
      const char* s = c->text;
      while (*s && soup_is_space(*s)) ++s;
      if (*s != '\0') soup_list_push(out, c);
    } else if (c->kind == SOUP_NODE_ELEMENT) {
      soup_collect_text_nodes(c, out);
    }
  }
}

void* mylang_soup_node_text_nodes(void* np) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (n) soup_collect_text_nodes(n, out);
  return out;
}

void* mylang_soup_node_parents(void* np) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  SoupNode* p = n->parent;
  while (p && p->kind == SOUP_NODE_ELEMENT) {
    soup_list_push(out, p);
    p = p->parent;
  }
  return out;
}

void* mylang_soup_node_next_siblings(void* np) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* s = n->next_sibling; s; s = s->next_sibling) {
    if (s->kind == SOUP_NODE_ELEMENT) soup_list_push(out, s);
  }
  return out;
}

void* mylang_soup_node_prev_siblings(void* np) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* s = n->prev_sibling; s; s = s->prev_sibling) {
    if (s->kind == SOUP_NODE_ELEMENT) soup_list_push(out, s);
  }
  return out;
}

/* ---- Tree mutation ---- */

void mylang_soup_node_set_text(void* np, const char* text) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return;
  if (n->kind == SOUP_NODE_TEXT || n->kind == SOUP_NODE_COMMENT) {
    mylang_free(n->text);
    n->text = soup_strdup_n(text ? text : "", text ? strlen(text) : 0);
    return;
  }
  SoupNode* c = n->first_child;
  while (c) {
    SoupNode* next = c->next_sibling;
    soup_node_free_recursive(c);
    c = next;
  }
  n->first_child = NULL;
  n->last_child = NULL;
  if (text && text[0]) {
    SoupNode* tn = soup_node_new(n->doc, SOUP_NODE_TEXT, NULL, text);
    soup_append_child(n, tn);
  }
}

void mylang_soup_node_clear(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return;
  SoupNode* c = n->first_child;
  while (c) {
    SoupNode* next = c->next_sibling;
    soup_node_free_recursive(c);
    c = next;
  }
  n->first_child = NULL;
  n->last_child = NULL;
}

void mylang_soup_node_append(void* parentp, void* childp) {
  SoupNode* p = (SoupNode*)parentp;
  SoupNode* c = (SoupNode*)childp;
  if (!p || !c || p == c) return;
  /* Guard against creating a cycle */
  for (SoupNode* anc = p; anc; anc = anc->parent) {
    if (anc == c) return;
  }
  soup_append_child(p, c);
}

void* mylang_soup_node_extract(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind == SOUP_NODE_DOCUMENT) return NULL;
  soup_unlink(n);
  if (n->doc) soup_doc_track_detached(n->doc, n);
  return n;
}

void mylang_soup_node_decompose(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind == SOUP_NODE_DOCUMENT) return;
  soup_unlink(n);
  if (n->doc) soup_doc_untrack_detached(n->doc, n);
  soup_node_free_recursive(n);
}

static int soup_is_ancestor(const SoupNode* maybe_anc, const SoupNode* node) {
  for (const SoupNode* a = node; a; a = a->parent) {
    if (a == maybe_anc) return 1;
  }
  return 0;
}

void mylang_soup_node_insert_before(void* refp, void* nodep) {
  SoupNode* ref = (SoupNode*)refp;
  SoupNode* node = (SoupNode*)nodep;
  if (!ref || !node || !ref->parent || ref == node) return;
  if (soup_is_ancestor(node, ref)) return;
  if (node->parent) soup_unlink(node);
  if (node->doc) soup_doc_untrack_detached(node->doc, node);
  SoupNode* p = ref->parent;
  node->doc = p->doc;
  node->parent = p;
  node->next_sibling = ref;
  node->prev_sibling = ref->prev_sibling;
  if (ref->prev_sibling) ref->prev_sibling->next_sibling = node;
  else p->first_child = node;
  ref->prev_sibling = node;
}

void mylang_soup_node_insert_after(void* refp, void* nodep) {
  SoupNode* ref = (SoupNode*)refp;
  SoupNode* node = (SoupNode*)nodep;
  if (!ref || !node || !ref->parent || ref == node) return;
  if (soup_is_ancestor(node, ref)) return;
  if (node->parent) soup_unlink(node);
  if (node->doc) soup_doc_untrack_detached(node->doc, node);
  SoupNode* p = ref->parent;
  node->doc = p->doc;
  node->parent = p;
  node->prev_sibling = ref;
  node->next_sibling = ref->next_sibling;
  if (ref->next_sibling) ref->next_sibling->prev_sibling = node;
  else p->last_child = node;
  ref->next_sibling = node;
}

void mylang_soup_node_insert(void* parentp, int32_t idx, void* childp) {
  SoupNode* p = (SoupNode*)parentp;
  SoupNode* c = (SoupNode*)childp;
  if (!p || !c || p == c || soup_is_ancestor(c, p)) return;
  if (idx <= 0) {
    if (p->first_child) mylang_soup_node_insert_before(p->first_child, c);
    else soup_append_child(p, c);
    return;
  }
  SoupNode* cur = p->first_child;
  int32_t i = 0;
  while (cur && i < idx) {
    cur = cur->next_sibling;
    ++i;
  }
  if (cur) mylang_soup_node_insert_before(cur, c);
  else soup_append_child(p, c);
}

void* mylang_soup_node_replace_with(void* targetp, void* replp) {
  SoupNode* target = (SoupNode*)targetp;
  SoupNode* repl = (SoupNode*)replp;
  if (!target || !repl || !target->parent || target == repl) return NULL;
  if (soup_is_ancestor(repl, target)) return NULL;
  mylang_soup_node_insert_before(target, repl);
  return mylang_soup_node_extract(target);
}

void* mylang_soup_node_wrap(void* targetp, void* wrapperp) {
  SoupNode* target = (SoupNode*)targetp;
  SoupNode* wrapper = (SoupNode*)wrapperp;
  if (!target || !wrapper || !target->parent || target == wrapper) return NULL;
  if (soup_is_ancestor(wrapper, target)) return NULL;
  mylang_soup_node_insert_before(target, wrapper);
  soup_append_child(wrapper, target);
  return wrapper;
}

void* mylang_soup_node_unwrap(void* targetp) {
  SoupNode* target = (SoupNode*)targetp;
  if (!target || !target->parent || target->kind == SOUP_NODE_DOCUMENT) return NULL;
  SoupNode* c = target->first_child;
  while (c) {
    SoupNode* next = c->next_sibling;
    mylang_soup_node_insert_before(target, c);
    c = next;
  }
  return mylang_soup_node_extract(target);
}

static SoupNode* soup_clone_recursive(const SoupNode* src, MylangSoupDoc* doc) {
  if (!src) return NULL;
  SoupNode* dst = soup_node_new(doc, src->kind, NULL, src->text);
  if (src->tag) dst->tag = soup_strdup_n(src->tag, strlen(src->tag));
  for (int32_t i = 0; i < src->attr_len; ++i) {
    soup_node_set_attr_owned(
        dst, soup_strdup_n(src->attrs[i].key, strlen(src->attrs[i].key)),
        soup_strdup_n(src->attrs[i].val, strlen(src->attrs[i].val)));
  }
  for (const SoupNode* c = src->first_child; c; c = c->next_sibling) {
    soup_append_child(dst, soup_clone_recursive(c, doc));
  }
  return dst;
}

void* mylang_soup_node_clone(void* np) {
  SoupNode* n = (SoupNode*)np;
  if (!n || !n->doc) return NULL;
  SoupNode* copy = soup_clone_recursive(n, n->doc);
  soup_doc_track_detached(n->doc, copy);
  return copy;
}

static void soup_rebind_doc_recursive(SoupNode* n, MylangSoupDoc* doc) {
  if (!n) return;
  n->doc = doc;
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    soup_rebind_doc_recursive(c, doc);
  }
}

void mylang_soup_node_append_html(void* np, const char* html) {
  SoupNode* n = (SoupNode*)np;
  if (!n || !html || !html[0]) return;
  if (n->kind != SOUP_NODE_ELEMENT && n->kind != SOUP_NODE_DOCUMENT) return;
  int xml = (n->doc && n->doc->xml_mode) ? 1 : 0;
  MylangSoupDoc* tmp = (MylangSoupDoc*)soup_parse_internal(html, xml);
  if (!tmp) return;
  SoupNode* c = tmp->root->first_child;
  while (c) {
    SoupNode* next = c->next_sibling;
    soup_unlink(c);
    soup_rebind_doc_recursive(c, n->doc);
    soup_append_child(n, c);
    c = next;
  }
  mylang_soup_free(tmp);
}

void mylang_soup_node_set_html(void* np, const char* html) {
  SoupNode* n = (SoupNode*)np;
  if (!n) return;
  mylang_soup_node_clear(np);
  mylang_soup_node_append_html(np, html);
}

/* ---- BeautifulSoup find / find_all ---- */

static int soup_node_matches_find(const SoupNode* n, const char* tag,
                                  const char* id, const char* cls,
                                  const char* attr, const char* attr_val,
                                  const char* text) {
  if (!n || n->kind != SOUP_NODE_ELEMENT) return 0;
  if (tag && tag[0] && strcmp(tag, "*") != 0) {
    if (!n->tag) return 0;
    int is_xml = (n->doc && n->doc->xml_mode);
    if (is_xml ? (strcmp(n->tag, tag) != 0) : (soup_stricmp(n->tag, tag) != 0)) return 0;
  }
  if (id && id[0]) {
    const char* v = soup_node_get_attr(n, "id");
    if (!v || strcmp(v, id) != 0) return 0;
  }
  if (cls && cls[0]) {
    if (!mylang_soup_node_has_class((void*)n, cls)) return 0;
  }
  if (attr && attr[0]) {
    const char* v = soup_node_get_attr(n, attr);
    if (!v) return 0;
    if (attr_val && attr_val[0] && strcmp(v, attr_val) != 0) return 0;
  }
  if (text && text[0]) {
    SoupBuf b = {0};
    soup_collect_text(n, &b, "", 0);
    int ok = (b.data && strstr(b.data, text) != NULL);
    mylang_free(b.data);
    if (!ok) return 0;
  }
  return 1;
}

static void soup_find_dfs(SoupNode* n, const char* tag, const char* id,
                          const char* cls, const char* attr, const char* attr_val,
                          const char* text, int32_t limit, int32_t recursive,
                          SoupNodeList* out) {
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    if (limit > 0 && out->len >= limit) return;
    if (c->kind == SOUP_NODE_ELEMENT) {
      if (soup_node_matches_find(c, tag, id, cls, attr, attr_val, text)) {
        soup_list_push(out, c);
        if (limit > 0 && out->len >= limit) return;
      }
      if (recursive) {
        soup_find_dfs(c, tag, id, cls, attr, attr_val, text, limit, 1, out);
      }
    }
  }
}

void* mylang_soup_find_all(void* np, const char* tag, const char* id,
                           const char* cls, const char* attr, const char* attr_val,
                           const char* text, int32_t limit, int32_t recursive) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  soup_find_dfs(n, tag, id, cls, attr, attr_val, text, limit, recursive ? 1 : 0, out);
  return out;
}

void* mylang_soup_find(void* np, const char* tag, const char* id,
                       const char* cls, const char* attr, const char* attr_val,
                       const char* text, int32_t recursive) {
  SoupNodeList* l = (SoupNodeList*)mylang_soup_find_all(
      np, tag, id, cls, attr, attr_val, text, 1, recursive);
  void* res = l->len > 0 ? (void*)l->items[0] : NULL;
  mylang_soup_list_free(l);
  return res;
}

void* mylang_soup_find_parents(void* np, const char* tag, const char* id,
                               const char* cls, const char* attr, const char* attr_val,
                               const char* text, int32_t limit) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* p = n->parent; p && p->kind == SOUP_NODE_ELEMENT; p = p->parent) {
    if (limit > 0 && out->len >= limit) break;
    if (soup_node_matches_find(p, tag, id, cls, attr, attr_val, text)) {
      soup_list_push(out, p);
    }
  }
  return out;
}

void* mylang_soup_find_parent(void* np, const char* tag, const char* id,
                              const char* cls, const char* attr, const char* attr_val,
                              const char* text) {
  SoupNodeList* l = (SoupNodeList*)mylang_soup_find_parents(
      np, tag, id, cls, attr, attr_val, text, 1);
  void* res = l->len > 0 ? (void*)l->items[0] : NULL;
  mylang_soup_list_free(l);
  return res;
}

void* mylang_soup_find_next_siblings(void* np, const char* tag, const char* id,
                                     const char* cls, const char* attr, const char* attr_val,
                                     const char* text, int32_t limit) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* s = n->next_sibling; s; s = s->next_sibling) {
    if (limit > 0 && out->len >= limit) break;
    if (s->kind == SOUP_NODE_ELEMENT &&
        soup_node_matches_find(s, tag, id, cls, attr, attr_val, text)) {
      soup_list_push(out, s);
    }
  }
  return out;
}

void* mylang_soup_find_next_sibling(void* np, const char* tag, const char* id,
                                    const char* cls, const char* attr, const char* attr_val,
                                    const char* text) {
  SoupNodeList* l = (SoupNodeList*)mylang_soup_find_next_siblings(
      np, tag, id, cls, attr, attr_val, text, 1);
  void* res = l->len > 0 ? (void*)l->items[0] : NULL;
  mylang_soup_list_free(l);
  return res;
}

void* mylang_soup_find_prev_siblings(void* np, const char* tag, const char* id,
                                     const char* cls, const char* attr, const char* attr_val,
                                     const char* text, int32_t limit) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  for (SoupNode* s = n->prev_sibling; s; s = s->prev_sibling) {
    if (limit > 0 && out->len >= limit) break;
    if (s->kind == SOUP_NODE_ELEMENT &&
        soup_node_matches_find(s, tag, id, cls, attr, attr_val, text)) {
      soup_list_push(out, s);
    }
  }
  return out;
}

void* mylang_soup_find_prev_sibling(void* np, const char* tag, const char* id,
                                    const char* cls, const char* attr, const char* attr_val,
                                    const char* text) {
  SoupNodeList* l = (SoupNodeList*)mylang_soup_find_prev_siblings(
      np, tag, id, cls, attr, attr_val, text, 1);
  void* res = l->len > 0 ? (void*)l->items[0] : NULL;
  mylang_soup_list_free(l);
  return res;
}

static void soup_find_regex_dfs(SoupNode* n, const char* tag, const char* attr,
                                void* attr_re, void* text_re, int32_t limit,
                                SoupNodeList* out) {
  for (SoupNode* c = n->first_child; c; c = c->next_sibling) {
    if (limit > 0 && out->len >= limit) return;
    if (c->kind == SOUP_NODE_ELEMENT) {
      int ok = 1;
      if (tag && tag[0] && strcmp(tag, "*") != 0) {
        if (!c->tag || soup_stricmp(c->tag, tag) != 0) ok = 0;
      }
      if (ok && attr && attr[0]) {
        const char* v = soup_node_get_attr(c, attr);
        if (!v) ok = 0;
        else if (attr_re && !mylang_regex_is_match(attr_re, v)) ok = 0;
      }
      if (ok && text_re) {
        SoupBuf b = {0};
        soup_collect_text(c, &b, "", 0);
        const char* txt = b.data ? b.data : "";
        if (!mylang_regex_is_match(text_re, txt)) ok = 0;
        mylang_free(b.data);
      }
      if (ok) {
        soup_list_push(out, c);
        if (limit > 0 && out->len >= limit) return;
      }
      soup_find_regex_dfs(c, tag, attr, attr_re, text_re, limit, out);
    }
  }
}

void* mylang_soup_find_regex(void* np, const char* tag, const char* attr,
                             const char* attr_pattern, const char* text_pattern,
                             int32_t limit) {
  SoupNode* n = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!n) return out;
  void* attr_re = NULL;
  void* text_re = NULL;
  if (attr_pattern && attr_pattern[0]) {
    attr_re = mylang_regex_compile(attr_pattern);
    if (!attr_re) return out;
  }
  if (text_pattern && text_pattern[0]) {
    text_re = mylang_regex_compile(text_pattern);
    if (!text_re) {
      if (attr_re) mylang_regex_free(attr_re);
      return out;
    }
  }
  soup_find_regex_dfs(n, tag, attr, attr_re, text_re, limit, out);
  if (attr_re) mylang_regex_free(attr_re);
  if (text_re) mylang_regex_free(text_re);
  return out;
}

/* ---- CSS Selector Engine ---- */

enum {
  SEL_ATTR_EXISTS = 0,
  SEL_ATTR_EQ = 1,
  SEL_ATTR_WORD = 2,
  SEL_ATTR_PREFIX = 3,
  SEL_ATTR_SUFFIX = 4,
  SEL_ATTR_SUBSTR = 5,
  SEL_ATTR_DASH = 6
};

enum {
  SEL_COMB_NONE = 0,
  SEL_COMB_DESC = 1, /* A B */
  SEL_COMB_CHILD = 2, /* A > B */
  SEL_COMB_ADJ = 3, /* A + B */
  SEL_COMB_SIB = 4 /* A ~ B */
};

typedef struct {
  char key[64];
  char val[128];
  int op;
  int icase;
} CssAttrCond;

typedef struct {
  int active;
  int a; /* step in an+b */
  int b; /* offset in an+b */
} CssNth;

typedef struct {
  char tag[64];
  char id[64];
  char classes[8][64];
  int class_len;
  CssAttrCond attrs[6];
  int attr_len;
  int pseudo_first_child;
  int pseudo_last_child;
  int pseudo_only_child;
  int pseudo_first_of_type;
  int pseudo_last_of_type;
  int pseudo_empty;
  CssNth nth_child;
  CssNth nth_of_type;
  char contains_text[128];
  char not_raw[128];
  int comb; /* combinator from previous segment to this segment */
} CssSegment;

typedef struct {
  CssSegment segs[16];
  int len;
} CssChain;

static int soup_parse_css_ident(const char** pp, char* out, size_t max_len) {
  const char* p = *pp;
  size_t k = 0;
  while (*p) {
    if (*p == '\\' && p[1]) {
      ++p;
      if (k + 1 < max_len) out[k++] = *p;
      ++p;
    } else if (isalnum((unsigned char)*p) || *p == '-' || *p == '_') {
      if (k + 1 < max_len) out[k++] = *p;
      ++p;
    } else {
      break;
    }
  }
  out[k] = '\0';
  *pp = p;
  return (int)k;
}

static int soup_parse_css_tag_or_attr(const char** pp, char* out, size_t max_len, int allow_colon) {
  const char* p = *pp;
  size_t k = 0;
  while (*p) {
    if (*p == '\\' && p[1]) {
      ++p;
      if (k + 1 < max_len) out[k++] = *p;
      ++p;
    } else if (*p == '|' && p[1] != '=' && (isalpha((unsigned char)p[1]) || p[1] == '_')) {
      /* CSS namespace separator `svg|path` maps to XML `svg:path` */
      if (k + 1 < max_len) out[k++] = ':';
      ++p;
    } else if (isalnum((unsigned char)*p) || *p == '-' || *p == '_' ||
               (allow_colon && *p == ':')) {
      if (k + 1 < max_len) out[k++] = *p;
      ++p;
    } else {
      break;
    }
  }
  out[k] = '\0';
  *pp = p;
  return (int)k;
}

static void soup_parse_nth(const char* raw, CssNth* out) {
  memset(out, 0, sizeof(*out));
  if (!raw || !raw[0]) return;
  char buf[64];
  size_t k = 0;
  for (const char* p = raw; *p && k + 1 < sizeof(buf); ++p) {
    if (!soup_is_space(*p)) buf[k++] = (char)tolower((unsigned char)*p);
  }
  buf[k] = '\0';
  if (strcmp(buf, "odd") == 0) {
    out->active = 1; out->a = 2; out->b = 1;
    return;
  }
  if (strcmp(buf, "even") == 0) {
    out->active = 1; out->a = 2; out->b = 0;
    return;
  }
  const char* npos = strchr(buf, 'n');
  if (!npos) {
    int v = atoi(buf);
    if (v > 0) { out->active = 1; out->a = 0; out->b = v; }
    return;
  }
  /* Parse a before 'n' */
  if (npos == buf) out->a = 1;
  else if (npos == buf + 1 && buf[0] == '+') out->a = 1;
  else if (npos == buf + 1 && buf[0] == '-') out->a = -1;
  else {
    char abuf[32];
    size_t alen = (size_t)(npos - buf);
    if (alen >= sizeof(abuf)) alen = sizeof(abuf) - 1;
    memcpy(abuf, buf, alen);
    abuf[alen] = '\0';
    out->a = atoi(abuf);
  }
  out->b = npos[1] ? atoi(npos + 1) : 0;
  out->active = 1;
}

static int soup_match_nth(int idx, const CssNth* nth) {
  if (!nth->active) return 1;
  if (nth->a == 0) return idx == nth->b;
  int diff = idx - nth->b;
  if (nth->a > 0) return diff >= 0 && (diff % nth->a) == 0;
  return diff <= 0 && ((-diff) % (-nth->a)) == 0;
}

static int soup_parse_css_segment(const char** pp, CssSegment* seg, int comb) {
  memset(seg, 0, sizeof(*seg));
  seg->comb = comb;
  const char* p = *pp;
  int got = 0;

  if (*p == '*') {
    strcpy(seg->tag, "*");
    ++p;
    got = 1;
  } else if (isalpha((unsigned char)*p) || *p == '_') {
    soup_parse_css_tag_or_attr(&p, seg->tag, sizeof(seg->tag), 0);
    got = 1;
  }

  while (*p && !soup_is_space(*p) && *p != ',' && *p != '>' && *p != '+' && *p != '~' && *p != ')') {
    if (*p == '#') {
      ++p;
      soup_parse_css_ident(&p, seg->id, sizeof(seg->id));
      got = 1;
    } else if (*p == '.') {
      ++p;
      if (seg->class_len < 8) {
        soup_parse_css_ident(&p, seg->classes[seg->class_len], 64);
        if (seg->classes[seg->class_len][0]) seg->class_len++;
      } else {
        char skip[64];
        soup_parse_css_ident(&p, skip, sizeof(skip));
      }
      got = 1;
    } else if (*p == '[') {
      ++p;
      while (*p && soup_is_space(*p)) ++p;
      CssAttrCond cond;
      memset(&cond, 0, sizeof(cond));
      soup_parse_css_tag_or_attr(&p, cond.key, sizeof(cond.key), 1);
      while (*p && soup_is_space(*p)) ++p;
      if (*p == '=' || *p == '~' || *p == '^' || *p == '$' || *p == '*' || *p == '|') {
        if (*p == '=') { cond.op = SEL_ATTR_EQ; ++p; }
        else if (*p == '~' && p[1] == '=') { cond.op = SEL_ATTR_WORD; p += 2; }
        else if (*p == '^' && p[1] == '=') { cond.op = SEL_ATTR_PREFIX; p += 2; }
        else if (*p == '$' && p[1] == '=') { cond.op = SEL_ATTR_SUFFIX; p += 2; }
        else if (*p == '*' && p[1] == '=') { cond.op = SEL_ATTR_SUBSTR; p += 2; }
        else if (*p == '|' && p[1] == '=') { cond.op = SEL_ATTR_DASH; p += 2; }
        else { ++p; }
        while (*p && soup_is_space(*p)) ++p;
        size_t vk = 0;
        if (*p == '"' || *p == '\'') {
          char q = *p++;
          while (*p && *p != q) {
            if (vk + 1 < sizeof(cond.val)) cond.val[vk++] = *p;
            ++p;
          }
          if (*p == q) ++p;
        } else {
          while (*p && *p != ']' && !soup_is_space(*p)) {
            if (vk + 1 < sizeof(cond.val)) cond.val[vk++] = *p;
            ++p;
          }
        }
        cond.val[vk] = '\0';
        while (*p && soup_is_space(*p)) ++p;
        if (*p == 'i' || *p == 'I') {
          cond.icase = 1;
          ++p;
        }
      } else {
        cond.op = SEL_ATTR_EXISTS;
      }
      while (*p && *p != ']') ++p;
      if (*p == ']') ++p;
      if (cond.key[0] && seg->attr_len < 6) {
        seg->attrs[seg->attr_len++] = cond;
      }
      got = 1;
    } else if (*p == ':') {
      ++p;
      char pname[32];
      soup_parse_css_ident(&p, pname, sizeof(pname));
      if (soup_stricmp(pname, "first-child") == 0) seg->pseudo_first_child = 1;
      else if (soup_stricmp(pname, "last-child") == 0) seg->pseudo_last_child = 1;
      else if (soup_stricmp(pname, "only-child") == 0) seg->pseudo_only_child = 1;
      else if (soup_stricmp(pname, "first-of-type") == 0) seg->pseudo_first_of_type = 1;
      else if (soup_stricmp(pname, "last-of-type") == 0) seg->pseudo_last_of_type = 1;
      else if (soup_stricmp(pname, "empty") == 0) seg->pseudo_empty = 1;
      else if ((soup_stricmp(pname, "nth-child") == 0 ||
                soup_stricmp(pname, "nth-of-type") == 0) && *p == '(') {
        int is_type = (soup_stricmp(pname, "nth-of-type") == 0);
        ++p;
        char arg[64];
        size_t ak = 0;
        while (*p && *p != ')') {
          if (ak + 1 < sizeof(arg)) arg[ak++] = *p;
          ++p;
        }
        arg[ak] = '\0';
        if (*p == ')') ++p;
        soup_parse_nth(arg, is_type ? &seg->nth_of_type : &seg->nth_child);
      } else if (soup_stricmp(pname, "contains") == 0 && *p == '(') {
        ++p;
        while (*p && soup_is_space(*p)) ++p;
        size_t ck = 0;
        if (*p == '"' || *p == '\'') {
          char q = *p++;
          while (*p && *p != q) {
            if (ck + 1 < sizeof(seg->contains_text)) seg->contains_text[ck++] = *p;
            ++p;
          }
          if (*p == q) ++p;
        } else {
          while (*p && *p != ')') {
            if (ck + 1 < sizeof(seg->contains_text)) seg->contains_text[ck++] = *p;
            ++p;
          }
        }
        seg->contains_text[ck] = '\0';
        while (*p && *p != ')') ++p;
        if (*p == ')') ++p;
      } else if (soup_stricmp(pname, "not") == 0 && *p == '(') {
        ++p;
        while (*p && soup_is_space(*p)) ++p;
        size_t nk = 0;
        int depth = 1;
        while (*p && depth > 0) {
          if (*p == '(') ++depth;
          else if (*p == ')') { --depth; if (depth == 0) { ++p; break; } }
          if (nk + 1 < sizeof(seg->not_raw)) seg->not_raw[nk++] = *p;
          ++p;
        }
        seg->not_raw[nk] = '\0';
      }
      got = 1;
    } else {
      break;
    }
  }

  *pp = p;
  return got;
}

static int soup_parse_css_chain(const char** pp, CssChain* chain) {
  memset(chain, 0, sizeof(*chain));
  const char* p = *pp;
  while (*p && soup_is_space(*p)) ++p;
  int next_comb = SEL_COMB_NONE;

  while (*p && *p != ',' && chain->len < 16) {
    if (!soup_parse_css_segment(&p, &chain->segs[chain->len], next_comb)) break;
    chain->len++;

    /* Parse combinator */
    int saw_space = 0;
    while (*p && soup_is_space(*p)) { saw_space = 1; ++p; }
    if (*p == '>') { next_comb = SEL_COMB_CHILD; ++p; while (*p && soup_is_space(*p)) ++p; }
    else if (*p == '+') { next_comb = SEL_COMB_ADJ; ++p; while (*p && soup_is_space(*p)) ++p; }
    else if (*p == '~') { next_comb = SEL_COMB_SIB; ++p; while (*p && soup_is_space(*p)) ++p; }
    else if (*p == ',' || *p == '\0') { break; }
    else if (saw_space) { next_comb = SEL_COMB_DESC; }
    else { break; }
  }

  *pp = p;
  return chain->len > 0;
}

static int soup_elem_child_index(const SoupNode* n, int* out_total) {
  if (!n || !n->parent) {
    if (out_total) *out_total = 0;
    return 0;
  }
  int idx = 0, total = 0;
  for (const SoupNode* c = n->parent->first_child; c; c = c->next_sibling) {
    if (c->kind != SOUP_NODE_ELEMENT) continue;
    ++total;
    if (c == n) idx = total;
  }
  if (out_total) *out_total = total;
  return idx;
}

static int soup_elem_type_index(const SoupNode* n, int* out_total) {
  if (!n || !n->parent || !n->tag) {
    if (out_total) *out_total = 0;
    return 0;
  }
  int idx = 0, total = 0;
  for (const SoupNode* c = n->parent->first_child; c; c = c->next_sibling) {
    if (c->kind != SOUP_NODE_ELEMENT || !c->tag) continue;
    if (strcmp(c->tag, n->tag) != 0) continue;
    ++total;
    if (c == n) idx = total;
  }
  if (out_total) *out_total = total;
  return idx;
}

static int soup_strstr_icase(const char* hay, const char* needle) {
  if (!hay || !needle || !needle[0]) return 0;
  size_t nlen = strlen(needle);
  for (const char* p = hay; *p; ++p) {
    if (soup_strnicmp(p, needle, nlen) == 0) return 1;
  }
  return 0;
}

static int soup_match_segment(const SoupNode* n, const CssSegment* seg) {
  if (!n || n->kind != SOUP_NODE_ELEMENT) return 0;
  if (seg->tag[0] && strcmp(seg->tag, "*") != 0) {
    if (!n->tag) return 0;
    int is_xml = (n->doc && n->doc->xml_mode);
    if (is_xml ? strcmp(n->tag, seg->tag) != 0 : soup_stricmp(n->tag, seg->tag) != 0) {
      return 0;
    }
  }
  if (seg->id[0]) {
    const char* v = soup_node_get_attr(n, "id");
    if (!v || strcmp(v, seg->id) != 0) return 0;
  }
  for (int i = 0; i < seg->class_len; ++i) {
    const char* cls = soup_node_get_attr(n, "class");
    if (!cls || !soup_has_word_token(cls, seg->classes[i], strlen(seg->classes[i]))) {
      return 0;
    }
  }
  for (int i = 0; i < seg->attr_len; ++i) {
    const CssAttrCond* c = &seg->attrs[i];
    const char* v = soup_node_get_attr(n, c->key);
    if (!v) return 0;
    size_t vlen = strlen(v);
    size_t clen = strlen(c->val);
    if (c->op == SEL_ATTR_EQ) {
      if (c->icase ? soup_stricmp(v, c->val) != 0 : strcmp(v, c->val) != 0) return 0;
    } else if (c->op == SEL_ATTR_WORD) {
      if (!soup_has_word_token(v, c->val, clen)) return 0;
    } else if (c->op == SEL_ATTR_PREFIX) {
      if (clen == 0 || vlen < clen ||
          (c->icase ? soup_strnicmp(v, c->val, clen) != 0 : strncmp(v, c->val, clen) != 0)) {
        return 0;
      }
    } else if (c->op == SEL_ATTR_SUFFIX) {
      if (clen == 0 || vlen < clen ||
          (c->icase ? soup_stricmp(v + vlen - clen, c->val) != 0
                    : strcmp(v + vlen - clen, c->val) != 0)) {
        return 0;
      }
    } else if (c->op == SEL_ATTR_SUBSTR) {
      if (clen == 0) return 0;
      if (c->icase ? !soup_strstr_icase(v, c->val) : strstr(v, c->val) == NULL) return 0;
    } else if (c->op == SEL_ATTR_DASH) {
      if (clen == 0 || vlen < clen) return 0;
      int head_ok = c->icase ? (soup_strnicmp(v, c->val, clen) == 0)
                             : (strncmp(v, c->val, clen) == 0);
      if (!head_ok || (v[clen] != '\0' && v[clen] != '-')) return 0;
    }
  }
  if (seg->pseudo_first_child || seg->pseudo_last_child ||
      seg->pseudo_only_child || seg->nth_child.active) {
    int total = 0;
    int idx = soup_elem_child_index(n, &total);
    if (seg->pseudo_first_child && idx != 1) return 0;
    if (seg->pseudo_last_child && idx != total) return 0;
    if (seg->pseudo_only_child && total != 1) return 0;
    if (!soup_match_nth(idx, &seg->nth_child)) return 0;
  }
  if (seg->pseudo_first_of_type || seg->pseudo_last_of_type ||
      seg->nth_of_type.active) {
    int total = 0;
    int idx = soup_elem_type_index(n, &total);
    if (seg->pseudo_first_of_type && idx != 1) return 0;
    if (seg->pseudo_last_of_type && idx != total) return 0;
    if (!soup_match_nth(idx, &seg->nth_of_type)) return 0;
  }
  if (seg->pseudo_empty) {
    for (const SoupNode* c = n->first_child; c; c = c->next_sibling) {
      if (c->kind == SOUP_NODE_ELEMENT) return 0;
      if (c->kind == SOUP_NODE_TEXT && c->text && c->text[0]) return 0;
    }
  }
  if (seg->contains_text[0]) {
    SoupBuf b = {0};
    soup_collect_text(n, &b, "", 0);
    int ok = (b.data && strstr(b.data, seg->contains_text) != NULL);
    mylang_free(b.data);
    if (!ok) return 0;
  }
  if (seg->not_raw[0]) {
    const char* np = seg->not_raw;
    while (*np) {
      while (*np && soup_is_space(*np)) ++np;
      if (!*np) break;
      CssSegment neg;
      if (soup_parse_css_segment(&np, &neg, SEL_COMB_NONE)) {
        if (soup_match_segment(n, &neg)) return 0;
      }
      while (*np && *np != ',') ++np;
      if (*np == ',') ++np;
    }
  }
  return 1;
}

static int soup_match_chain_at(const SoupNode* n, const CssChain* chain, int idx,
                               const SoupNode* scope_root) {
  if (!n || !soup_match_segment(n, &chain->segs[idx])) return 0;
  if (idx == 0) return 1;
  int comb = chain->segs[idx].comb;
  if (comb == SEL_COMB_CHILD) {
    if (!n->parent || n->parent == scope_root || n->parent->kind != SOUP_NODE_ELEMENT) return 0;
    return soup_match_chain_at(n->parent, chain, idx - 1, scope_root);
  }
  if (comb == SEL_COMB_DESC) {
    for (const SoupNode* anc = n->parent; anc && anc != scope_root; anc = anc->parent) {
      if (anc->kind == SOUP_NODE_ELEMENT &&
          soup_match_chain_at(anc, chain, idx - 1, scope_root)) {
        return 1;
      }
    }
    return 0;
  }
  if (comb == SEL_COMB_ADJ) {
    const SoupNode* prev = (const SoupNode*)mylang_soup_node_prev_sibling((void*)n);
    if (!prev) return 0;
    return soup_match_chain_at(prev, chain, idx - 1, scope_root);
  }
  if (comb == SEL_COMB_SIB) {
    for (const SoupNode* prev = n->prev_sibling; prev; prev = prev->prev_sibling) {
      if (prev->kind == SOUP_NODE_ELEMENT &&
          soup_match_chain_at(prev, chain, idx - 1, scope_root)) {
        return 1;
      }
    }
    return 0;
  }
  return 0;
}

static void soup_select_dfs(SoupNode* cur, const SoupNode* scope_root,
                            const CssChain* chains, int nchains,
                            int32_t limit, SoupNodeList* out) {
  for (SoupNode* c = cur->first_child; c; c = c->next_sibling) {
    if (limit > 0 && out->len >= limit) return;
    if (c->kind == SOUP_NODE_ELEMENT) {
      for (int k = 0; k < nchains; ++k) {
        if (soup_match_chain_at(c, &chains[k], chains[k].len - 1, scope_root)) {
          if (!soup_list_contains(out, c)) {
            soup_list_push(out, c);
          }
          break;
        }
      }
      if (limit > 0 && out->len >= limit) return;
      soup_select_dfs(c, scope_root, chains, nchains, limit, out);
    }
  }
}

void* mylang_soup_select(void* np, const char* selector, int32_t limit) {
  SoupNode* root = (SoupNode*)np;
  SoupNodeList* out = soup_list_new();
  if (!root || !selector || !selector[0]) return out;

  CssChain chains[16];
  int nchains = 0;
  const char* p = selector;
  while (*p && nchains < 16) {
    if (soup_parse_css_chain(&p, &chains[nchains])) {
      nchains++;
    }
    while (*p && *p != ',') ++p;
    if (*p == ',') ++p;
  }
  if (nchains == 0) return out;
  soup_select_dfs(root, root, chains, nchains, limit, out);
  return out;
}

void* mylang_soup_select_one(void* np, const char* selector) {
  SoupNodeList* l = (SoupNodeList*)mylang_soup_select(np, selector, 1);
  void* res = l->len > 0 ? (void*)l->items[0] : NULL;
  mylang_soup_list_free(l);
  return res;
}

int32_t mylang_soup_node_matches(void* np, const char* selector) {
  SoupNode* n = (SoupNode*)np;
  if (!n || n->kind != SOUP_NODE_ELEMENT || !selector || !selector[0]) return 0;
  CssChain chains[16];
  int nchains = 0;
  const char* p = selector;
  while (*p && nchains < 16) {
    if (soup_parse_css_chain(&p, &chains[nchains])) {
      nchains++;
    }
    while (*p && *p != ',') ++p;
    if (*p == ',') ++p;
  }
  for (int k = 0; k < nchains; ++k) {
    if (soup_match_chain_at(n, &chains[k], chains[k].len - 1, NULL)) return 1;
  }
  return 0;
}
