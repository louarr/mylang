/* Linear-time PikeVM regex engine for mylang (included by mylang_rt.c). */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MYLANG_RX_MAX_GROUPS 16
#define MYLANG_RX_SLOTS (MYLANG_RX_MAX_GROUPS * 2)

static char g_rx_err[256] = {0};

const char* mylang_regex_last_error(void) { return g_rx_err; }

static void rx_set_err(const char* msg) {
  if (!msg) msg = "regex error";
  snprintf(g_rx_err, sizeof(g_rx_err), "%s", msg);
}

static char* rx_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

typedef enum {
  RX_CHAR = 1,
  RX_ANY,
  RX_CLASS,
  RX_BOL,
  RX_EOL,
  RX_WB,
  RX_NWB,
  RX_SPLIT,
  RX_JMP,
  RX_SAVE,
  RX_MATCH
} RxOp;

typedef struct {
  uint8_t bits[32];
  int32_t negate;
} RxClass;

typedef struct {
  RxOp op;
  int32_t x;
  int32_t y;
  uint8_t ch;
  int32_t cls_idx;
} RxInst;

typedef struct {
  RxInst* code;
  int32_t code_len;
  int32_t code_cap;
  RxClass* classes;
  int32_t cls_len;
  int32_t cls_cap;
  int32_t num_groups;
} MylangRegex;

static void rx_cls_set(RxClass* c, uint8_t ch) {
  c->bits[ch >> 3] |= (uint8_t)(1u << (ch & 7));
}

static int rx_cls_test(const RxClass* c, uint8_t ch) {
  int hit = (c->bits[ch >> 3] & (1u << (ch & 7))) != 0;
  return c->negate ? !hit : hit;
}

static void rx_cls_add_shorthand(RxClass* c, char code) {
  for (int i = 0; i < 256; ++i) {
    uint8_t ch = (uint8_t)i;
    int m = 0;
    if (code == 'd' || code == 'D') {
      m = (ch >= '0' && ch <= '9');
      if (code == 'D') m = !m;
    } else if (code == 'w' || code == 'W') {
      m = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '_';
      if (code == 'W') m = !m;
    } else if (code == 's' || code == 'S') {
      m = (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ||
           ch == '\f' || ch == '\v');
      if (code == 'S') m = !m;
    }
    if (m) rx_cls_set(c, ch);
  }
}

static int32_t rx_add_class(MylangRegex* rx, const RxClass* c) {
  if (rx->cls_len >= rx->cls_cap) {
    int32_t ncap = rx->cls_cap == 0 ? 4 : (rx->cls_cap * 1618 + 999) / 1000;
    if (ncap <= rx->cls_cap) ncap = rx->cls_cap + 4;
    RxClass* nc =
        (RxClass*)mylang_realloc(rx->classes, (size_t)ncap * sizeof(RxClass));
    if (!nc) exit(1);
    rx->classes = nc;
    rx->cls_cap = ncap;
  }
  rx->classes[rx->cls_len] = *c;
  return rx->cls_len++;
}

static int32_t rx_emit(MylangRegex* rx, RxOp op, int32_t x, int32_t y,
                       uint8_t ch, int32_t cls_idx) {
  if (rx->code_len >= rx->code_cap) {
    int32_t ncap = rx->code_cap == 0 ? 16 : (rx->code_cap * 1618 + 999) / 1000;
    if (ncap <= rx->code_cap) ncap = rx->code_cap + 8;
    RxInst* ni =
        (RxInst*)mylang_realloc(rx->code, (size_t)ncap * sizeof(RxInst));
    if (!ni) exit(1);
    rx->code = ni;
    rx->code_cap = ncap;
  }
  int32_t pc = rx->code_len++;
  rx->code[pc].op = op;
  rx->code[pc].x = x;
  rx->code[pc].y = y;
  rx->code[pc].ch = ch;
  rx->code[pc].cls_idx = cls_idx;
  return pc;
}

/* ---- AST for Regex Compiler ---- */

typedef enum {
  RN_EMPTY = 1,
  RN_CHAR,
  RN_ANY,
  RN_CLASS,
  RN_BOL,
  RN_EOL,
  RN_WB,
  RN_NWB,
  RN_CAT,
  RN_ALT,
  RN_REPEAT,
  RN_GROUP
} RxNodeKind;

typedef struct RxNode RxNode;
struct RxNode {
  RxNodeKind kind;
  uint8_t ch;
  int32_t cls_idx;
  int32_t min_rep;
  int32_t max_rep; /* -1 = unbounded */
  int32_t greedy;
  int32_t group_id; /* -1 = non-capturing */
  RxNode* left;
  RxNode* right;
};

typedef struct {
  const char* p;
  MylangRegex* rx;
  int32_t next_group;
  int err;
} RxParser;

static RxNode* rn_new(RxNodeKind k) {
  RxNode* n = (RxNode*)mylang_calloc(1, sizeof(*n));
  if (!n) exit(1);
  n->kind = k;
  return n;
}

static void rn_free(RxNode* n) {
  if (!n) return;
  rn_free(n->left);
  rn_free(n->right);
  mylang_free(n);
}

static RxNode* rx_parse_alt(RxParser* ps);

static int rx_parse_escape_char(RxParser* ps, uint8_t* out_ch,
                                char* out_shorthand) {
  char c = *ps->p;
  if (!c) {
    rx_set_err("trailing '\\' in pattern");
    ps->err = 1;
    return 0;
  }
  ps->p++;
  *out_shorthand = 0;
  if (c == 'd' || c == 'D' || c == 'w' || c == 'W' || c == 's' || c == 'S') {
    *out_shorthand = c;
    return 1;
  }
  switch (c) {
    case 'n': *out_ch = '\n'; break;
    case 'r': *out_ch = '\r'; break;
    case 't': *out_ch = '\t'; break;
    case '0': *out_ch = '\0'; break;
    default: *out_ch = (uint8_t)c; break;
  }
  return 1;
}

static RxNode* rx_parse_class(RxParser* ps) {
  RxClass cls;
  memset(&cls, 0, sizeof(cls));
  ps->p++; /* skip '[' */
  if (*ps->p == '^') {
    cls.negate = 1;
    ps->p++;
  }
  int first = 1;
  while (*ps->p && (*ps->p != ']' || first)) {
    first = 0;
    uint8_t ch = 0;
    char sh = 0;
    if (*ps->p == '\\') {
      ps->p++;
      if (!rx_parse_escape_char(ps, &ch, &sh)) return NULL;
      if (sh) {
        rx_cls_add_shorthand(&cls, sh);
        continue;
      }
    } else {
      ch = (uint8_t)(*ps->p++);
    }

    if (*ps->p == '-' && ps->p[1] && ps->p[1] != ']') {
      ps->p++; /* skip '-' */
      uint8_t end_ch = 0;
      char end_sh = 0;
      if (*ps->p == '\\') {
        ps->p++;
        if (!rx_parse_escape_char(ps, &end_ch, &end_sh)) return NULL;
        if (end_sh) {
          rx_set_err("character class shorthand cannot be range endpoint");
          ps->err = 1;
          return NULL;
        }
      } else {
        end_ch = (uint8_t)(*ps->p++);
      }
      if (ch > end_ch) {
        rx_set_err("character class range out of order");
        ps->err = 1;
        return NULL;
      }
      for (int v = ch; v <= end_ch; ++v) rx_cls_set(&cls, (uint8_t)v);
    } else {
      rx_cls_set(&cls, ch);
    }
  }
  if (*ps->p != ']') {
    rx_set_err("unclosed '[' character class");
    ps->err = 1;
    return NULL;
  }
  ps->p++; /* skip ']' */
  RxNode* n = rn_new(RN_CLASS);
  n->cls_idx = rx_add_class(ps->rx, &cls);
  return n;
}

static RxNode* rx_parse_atom(RxParser* ps) {
  char c = *ps->p;
  if (c == '(') {
    ps->p++;
    int32_t gid = -1;
    if (ps->p[0] == '?' && ps->p[1] == ':') {
      ps->p += 2;
    } else {
      if (ps->next_group >= MYLANG_RX_MAX_GROUPS) {
        rx_set_err("too many capture groups (max 15)");
        ps->err = 1;
        return NULL;
      }
      gid = ps->next_group++;
    }
    RxNode* inner = rx_parse_alt(ps);
    if (ps->err) {
      rn_free(inner);
      return NULL;
    }
    if (*ps->p != ')') {
      rn_free(inner);
      rx_set_err("unclosed '(' group");
      ps->err = 1;
      return NULL;
    }
    ps->p++;
    if (gid < 0) return inner;
    RxNode* g = rn_new(RN_GROUP);
    g->group_id = gid;
    g->left = inner;
    return g;
  }
  if (c == '[') return rx_parse_class(ps);
  if (c == '.') {
    ps->p++;
    return rn_new(RN_ANY);
  }
  if (c == '^') {
    ps->p++;
    return rn_new(RN_BOL);
  }
  if (c == '$') {
    ps->p++;
    return rn_new(RN_EOL);
  }
  if (c == '\\') {
    ps->p++;
    if (*ps->p == 'b') {
      ps->p++;
      return rn_new(RN_WB);
    }
    if (*ps->p == 'B') {
      ps->p++;
      return rn_new(RN_NWB);
    }
    uint8_t ch = 0;
    char sh = 0;
    if (!rx_parse_escape_char(ps, &ch, &sh)) return NULL;
    if (sh) {
      RxClass cls;
      memset(&cls, 0, sizeof(cls));
      rx_cls_add_shorthand(&cls, sh);
      RxNode* n = rn_new(RN_CLASS);
      n->cls_idx = rx_add_class(ps->rx, &cls);
      return n;
    }
    RxNode* n = rn_new(RN_CHAR);
    n->ch = ch;
    return n;
  }
  if (c == '*' || c == '+' || c == '?' || c == '{') {
    rx_set_err("nothing to repeat before quantifier");
    ps->err = 1;
    return NULL;
  }
  ps->p++;
  RxNode* n = rn_new(RN_CHAR);
  n->ch = (uint8_t)c;
  return n;
}

static int rx_parse_uint(const char** pp, int32_t* out) {
  if (**pp < '0' || **pp > '9') return 0;
  int32_t v = 0;
  while (**pp >= '0' && **pp <= '9') {
    v = v * 10 + (**pp - '0');
    if (v > 1000) return 0;
    (*pp)++;
  }
  *out = v;
  return 1;
}

static RxNode* rx_parse_piece(RxParser* ps) {
  RxNode* atom = rx_parse_atom(ps);
  if (!atom || ps->err) return atom;
  while (*ps->p == '*' || *ps->p == '+' || *ps->p == '?' || *ps->p == '{') {
    int32_t min_r = 0, max_r = 0;
    if (*ps->p == '*') {
      ps->p++;
      min_r = 0;
      max_r = -1;
    } else if (*ps->p == '+') {
      ps->p++;
      min_r = 1;
      max_r = -1;
    } else if (*ps->p == '?') {
      ps->p++;
      min_r = 0;
      max_r = 1;
    } else {
      const char* save = ps->p;
      ps->p++; /* '{' */
      if (!rx_parse_uint(&ps->p, &min_r)) {
        ps->p = save;
        break;
      }
      if (*ps->p == '}') {
        ps->p++;
        max_r = min_r;
      } else if (*ps->p == ',') {
        ps->p++;
        if (*ps->p == '}') {
          ps->p++;
          max_r = -1;
        } else if (rx_parse_uint(&ps->p, &max_r) && *ps->p == '}') {
          ps->p++;
          if (max_r < min_r) {
            rn_free(atom);
            rx_set_err("invalid quantifier {m,n} with n < m");
            ps->err = 1;
            return NULL;
          }
        } else {
          ps->p = save;
          break;
        }
      } else {
        ps->p = save;
        break;
      }
    }
    int32_t greedy = 1;
    if (*ps->p == '?') {
      greedy = 0;
      ps->p++;
    }
    RxNode* r = rn_new(RN_REPEAT);
    r->min_rep = min_r;
    r->max_rep = max_r;
    r->greedy = greedy;
    r->left = atom;
    atom = r;
  }
  return atom;
}

static RxNode* rx_parse_seq(RxParser* ps) {
  RxNode* head = NULL;
  while (*ps->p && *ps->p != '|' && *ps->p != ')') {
    RxNode* piece = rx_parse_piece(ps);
    if (ps->err) {
      rn_free(head);
      rn_free(piece);
      return NULL;
    }
    if (!head) {
      head = piece;
    } else {
      RxNode* cat = rn_new(RN_CAT);
      cat->left = head;
      cat->right = piece;
      head = cat;
    }
  }
  return head ? head : rn_new(RN_EMPTY);
}

static RxNode* rx_parse_alt(RxParser* ps) {
  RxNode* left = rx_parse_seq(ps);
  if (ps->err) {
    rn_free(left);
    return NULL;
  }
  while (*ps->p == '|') {
    ps->p++;
    RxNode* right = rx_parse_seq(ps);
    if (ps->err) {
      rn_free(left);
      rn_free(right);
      return NULL;
    }
    RxNode* alt = rn_new(RN_ALT);
    alt->left = left;
    alt->right = right;
    left = alt;
  }
  return left;
}

/* ---- AST -> Bytecode Compiler ---- */

static void rx_compile_node(MylangRegex* rx, const RxNode* n) {
  if (!n) return;
  switch (n->kind) {
    case RN_EMPTY:
      break;
    case RN_CHAR:
      rx_emit(rx, RX_CHAR, 0, 0, n->ch, 0);
      break;
    case RN_ANY:
      rx_emit(rx, RX_ANY, 0, 0, 0, 0);
      break;
    case RN_CLASS:
      rx_emit(rx, RX_CLASS, 0, 0, 0, n->cls_idx);
      break;
    case RN_BOL:
      rx_emit(rx, RX_BOL, 0, 0, 0, 0);
      break;
    case RN_EOL:
      rx_emit(rx, RX_EOL, 0, 0, 0, 0);
      break;
    case RN_WB:
      rx_emit(rx, RX_WB, 0, 0, 0, 0);
      break;
    case RN_NWB:
      rx_emit(rx, RX_NWB, 0, 0, 0, 0);
      break;
    case RN_CAT:
      rx_compile_node(rx, n->left);
      rx_compile_node(rx, n->right);
      break;
    case RN_GROUP:
      rx_emit(rx, RX_SAVE, n->group_id * 2, 0, 0, 0);
      rx_compile_node(rx, n->left);
      rx_emit(rx, RX_SAVE, n->group_id * 2 + 1, 0, 0, 0);
      break;
    case RN_ALT: {
      int32_t sp = rx_emit(rx, RX_SPLIT, 0, 0, 0, 0);
      rx->code[sp].x = rx->code_len;
      rx_compile_node(rx, n->left);
      int32_t jmp = rx_emit(rx, RX_JMP, 0, 0, 0, 0);
      rx->code[sp].y = rx->code_len;
      rx_compile_node(rx, n->right);
      rx->code[jmp].x = rx->code_len;
      break;
    }
    case RN_REPEAT: {
      for (int32_t i = 0; i < n->min_rep; ++i) {
        rx_compile_node(rx, n->left);
      }
      if (n->max_rep < 0) {
        int32_t sp = rx_emit(rx, RX_SPLIT, 0, 0, 0, 0);
        int32_t body_pc = rx->code_len;
        rx_compile_node(rx, n->left);
        rx_emit(rx, RX_JMP, sp, 0, 0, 0);
        int32_t after_pc = rx->code_len;
        if (n->greedy) {
          rx->code[sp].x = body_pc;
          rx->code[sp].y = after_pc;
        } else {
          rx->code[sp].x = after_pc;
          rx->code[sp].y = body_pc;
        }
      } else {
        int32_t opt_count = n->max_rep - n->min_rep;
        for (int32_t i = 0; i < opt_count; ++i) {
          int32_t sp = rx_emit(rx, RX_SPLIT, 0, 0, 0, 0);
          int32_t body_pc = rx->code_len;
          rx_compile_node(rx, n->left);
          int32_t after_pc = rx->code_len;
          if (n->greedy) {
            rx->code[sp].x = body_pc;
            rx->code[sp].y = after_pc;
          } else {
            rx->code[sp].x = after_pc;
            rx->code[sp].y = body_pc;
          }
        }
      }
      break;
    }
  }
}

void* mylang_regex_compile(const char* pattern) {
  g_rx_err[0] = '\0';
  if (!pattern) pattern = "";
  MylangRegex* rx = (MylangRegex*)mylang_calloc(1, sizeof(*rx));
  if (!rx) exit(1);

  RxParser ps;
  ps.p = pattern;
  ps.rx = rx;
  ps.next_group = 1;
  ps.err = 0;

  RxNode* root = rx_parse_alt(&ps);
  if (!ps.err && *ps.p != '\0') {
    rx_set_err("unexpected ')' in pattern");
    ps.err = 1;
  }
  if (ps.err) {
    rn_free(root);
    mylang_free(rx->code);
    mylang_free(rx->classes);
    mylang_free(rx);
    return NULL;
  }

  rx->num_groups = ps.next_group;
  rx_emit(rx, RX_SAVE, 0, 0, 0, 0);
  rx_compile_node(rx, root);
  rx_emit(rx, RX_SAVE, 1, 0, 0, 0);
  rx_emit(rx, RX_MATCH, 0, 0, 0, 0);
  rn_free(root);
  return rx;
}

void mylang_regex_free(void* rp) {
  MylangRegex* rx = (MylangRegex*)rp;
  if (!rx) return;
  mylang_free(rx->code);
  mylang_free(rx->classes);
  mylang_free(rx);
}

/* ---- PikeVM Execution ---- */

typedef struct {
  int32_t pc;
  int32_t caps[MYLANG_RX_SLOTS];
} RxThread;

typedef struct {
  RxThread* th;
  int32_t len;
  int32_t cap;
} RxList;

static void rxl_push(RxList* l, int32_t pc, const int32_t* caps,
                     int32_t nslots) {
  if (l->len >= l->cap) {
    int32_t ncap = l->cap == 0 ? 16 : (l->cap * 1618 + 999) / 1000;
    if (ncap <= l->cap) ncap = l->cap + 8;
    RxThread* nt =
        (RxThread*)mylang_realloc(l->th, (size_t)ncap * sizeof(RxThread));
    if (!nt) exit(1);
    l->th = nt;
    l->cap = ncap;
  }
  l->th[l->len].pc = pc;
  memcpy(l->th[l->len].caps, caps, (size_t)nslots * sizeof(int32_t));
  l->len++;
}

static int rx_is_word(uint8_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

static int rx_at_word_boundary(const char* text, size_t len, size_t pos) {
  int left = (pos > 0) ? rx_is_word((uint8_t)text[pos - 1]) : 0;
  int right = (pos < len) ? rx_is_word((uint8_t)text[pos]) : 0;
  return left != right;
}

static void rx_add_thread(const MylangRegex* rx, RxList* l, int32_t pc,
                          int32_t* caps, int32_t nslots, const char* text,
                          size_t text_len, size_t pos, int32_t* gen,
                          int32_t cur_gen) {
  if (pc < 0 || pc >= rx->code_len) return;
  if (gen[pc] == cur_gen) return;
  gen[pc] = cur_gen;

  const RxInst* inst = &rx->code[pc];
  switch (inst->op) {
    case RX_JMP:
      rx_add_thread(rx, l, inst->x, caps, nslots, text, text_len, pos, gen,
                    cur_gen);
      break;
    case RX_SPLIT:
      rx_add_thread(rx, l, inst->x, caps, nslots, text, text_len, pos, gen,
                    cur_gen);
      rx_add_thread(rx, l, inst->y, caps, nslots, text, text_len, pos, gen,
                    cur_gen);
      break;
    case RX_SAVE: {
      int32_t old = caps[inst->x];
      caps[inst->x] = (int32_t)pos;
      rx_add_thread(rx, l, pc + 1, caps, nslots, text, text_len, pos, gen,
                    cur_gen);
      caps[inst->x] = old;
      break;
    }
    case RX_BOL:
      if (pos == 0) {
        rx_add_thread(rx, l, pc + 1, caps, nslots, text, text_len, pos, gen,
                      cur_gen);
      }
      break;
    case RX_EOL:
      if (pos == text_len) {
        rx_add_thread(rx, l, pc + 1, caps, nslots, text, text_len, pos, gen,
                      cur_gen);
      }
      break;
    case RX_WB:
      if (rx_at_word_boundary(text, text_len, pos)) {
        rx_add_thread(rx, l, pc + 1, caps, nslots, text, text_len, pos, gen,
                      cur_gen);
      }
      break;
    case RX_NWB:
      if (!rx_at_word_boundary(text, text_len, pos)) {
        rx_add_thread(rx, l, pc + 1, caps, nslots, text, text_len, pos, gen,
                      cur_gen);
      }
      break;
    default:
      rxl_push(l, pc, caps, nslots);
      break;
  }
}

static int rx_exec(const MylangRegex* rx, const char* text, size_t start_pos,
                   int anchored, int full_match, int32_t* out_caps) {
  if (!rx || !text) return 0;
  size_t len = strlen(text);
  if (start_pos > len) return 0;
  int32_t nslots = rx->num_groups * 2;

  int32_t* gen = (int32_t*)mylang_calloc((size_t)rx->code_len, sizeof(int32_t));
  if (!gen) exit(1);
  int32_t cur_gen = 1;

  RxList cur = {NULL, 0, 0};
  RxList nxt = {NULL, 0, 0};
  int matched = 0;
  int32_t best[MYLANG_RX_SLOTS];
  for (int32_t i = 0; i < nslots; ++i) best[i] = -1;

  int32_t init_caps[MYLANG_RX_SLOTS];
  for (int32_t i = 0; i < nslots; ++i) init_caps[i] = -1;

  cur_gen++;
  rx_add_thread(rx, &cur, 0, init_caps, nslots, text, len, start_pos, gen,
                cur_gen);

  for (size_t pos = start_pos; pos <= len; ++pos) {
    /* Check if any active thread reached RX_MATCH (leftmost-first priority) */
    for (int32_t i = 0; i < cur.len; ++i) {
      if (rx->code[cur.th[i].pc].op == RX_MATCH) {
        if (!full_match || pos == len) {
          matched = 1;
          memcpy(best, cur.th[i].caps, (size_t)nslots * sizeof(int32_t));
        }
        /* Higher priority threads are earlier; prune lower-priority ones */
        cur.len = i;
        break;
      }
    }

    if (pos == len) break;
    if (cur.len == 0 && (matched || anchored)) break;

    uint8_t ch = (uint8_t)text[pos];
    nxt.len = 0;
    cur_gen++;

    for (int32_t i = 0; i < cur.len; ++i) {
      RxThread* t = &cur.th[i];
      const RxInst* inst = &rx->code[t->pc];
      int ok = 0;
      if (inst->op == RX_CHAR)
        ok = (inst->ch == ch);
      else if (inst->op == RX_ANY)
        ok = (ch != '\n');
      else if (inst->op == RX_CLASS)
        ok = rx_cls_test(&rx->classes[inst->cls_idx], ch);
      if (ok) {
        rx_add_thread(rx, &nxt, t->pc + 1, t->caps, nslots, text, len, pos + 1,
                      gen, cur_gen);
      }
    }

    /* If unanchored and no match has started yet, try starting at pos + 1 */
    if (!anchored && !matched) {
      rx_add_thread(rx, &nxt, 0, init_caps, nslots, text, len, pos + 1, gen,
                    cur_gen);
    }

    RxList tmp = cur;
    cur = nxt;
    nxt = tmp;
  }

  /* Final check at pos == len if not already checked after last step */
  if (cur.len > 0) {
    for (int32_t i = 0; i < cur.len; ++i) {
      if (rx->code[cur.th[i].pc].op == RX_MATCH) {
        if (!full_match) {
          matched = 1;
          memcpy(best, cur.th[i].caps, (size_t)nslots * sizeof(int32_t));
        }
        break;
      }
    }
  }

  if (matched && out_caps) {
    memcpy(out_caps, best, (size_t)nslots * sizeof(int32_t));
  }
  mylang_free(cur.th);
  mylang_free(nxt.th);
  mylang_free(gen);
  return matched;
}

/* ---- Match Object & Public API ---- */

typedef struct {
  int32_t num_groups;
  int32_t caps[MYLANG_RX_SLOTS];
  char* text_copy;
} MylangRegexMatch;

int32_t mylang_regex_is_match(void* rp, const char* text) {
  return rx_exec((const MylangRegex*)rp, text, 0, 0, 0, NULL);
}

int32_t mylang_regex_full_match(void* rp, const char* text) {
  return rx_exec((const MylangRegex*)rp, text, 0, 1, 1, NULL);
}

void* mylang_regex_find(void* rp, const char* text, int32_t start_pos) {
  const MylangRegex* rx = (const MylangRegex*)rp;
  if (!rx || !text || start_pos < 0) return NULL;
  int32_t caps[MYLANG_RX_SLOTS];
  if (!rx_exec(rx, text, (size_t)start_pos, 0, 0, caps)) return NULL;
  MylangRegexMatch* m = (MylangRegexMatch*)mylang_calloc(1, sizeof(*m));
  if (!m) exit(1);
  m->num_groups = rx->num_groups;
  memcpy(m->caps, caps, (size_t)(rx->num_groups * 2) * sizeof(int32_t));
  m->text_copy = rx_strdup_n(text, strlen(text));
  return m;
}

int32_t mylang_regex_match_start(void* mp) {
  return mp ? ((MylangRegexMatch*)mp)->caps[0] : -1;
}
int32_t mylang_regex_match_end(void* mp) {
  return mp ? ((MylangRegexMatch*)mp)->caps[1] : -1;
}
int32_t mylang_regex_match_group_count(void* mp) {
  return mp ? ((MylangRegexMatch*)mp)->num_groups : 0;
}

int32_t mylang_regex_match_group_matched(void* mp, int32_t idx) {
  MylangRegexMatch* m = (MylangRegexMatch*)mp;
  if (!m || idx < 0 || idx >= m->num_groups) return 0;
  return (m->caps[idx * 2] >= 0 && m->caps[idx * 2 + 1] >= m->caps[idx * 2])
             ? 1
             : 0;
}

char* mylang_regex_match_group(void* mp, int32_t idx) {
  MylangRegexMatch* m = (MylangRegexMatch*)mp;
  if (!m || idx < 0 || idx >= m->num_groups) return rx_strdup_n("", 0);
  int32_t s = m->caps[idx * 2];
  int32_t e = m->caps[idx * 2 + 1];
  if (s < 0 || e < s) return rx_strdup_n("", 0);
  return rx_strdup_n(m->text_copy + s, (size_t)(e - s));
}

char* mylang_regex_match_text(void* mp) {
  return mylang_regex_match_group(mp, 0);
}

void mylang_regex_match_free(void* mp) {
  MylangRegexMatch* m = (MylangRegexMatch*)mp;
  if (!m) return;
  mylang_free(m->text_copy);
  mylang_free(m);
}

/* ---- Find All, Replace, Replace All, Split ---- */

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} RxBuf;

static void rxb_append(RxBuf* b, const char* s, size_t n) {
  if (b->len + n + 1 > b->cap) {
    size_t ncap = b->cap == 0 ? 128 : b->cap;
    while (ncap < b->len + n + 1) {
      size_t next = (ncap * 1618 + 999) / 1000;
      ncap = next > ncap ? next : ncap + 128;
    }
    char* nd = (char*)mylang_realloc(b->data, ncap);
    if (!nd) exit(1);
    b->data = nd;
    b->cap = ncap;
  }
  if (n > 0) memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void rxb_append_repl(RxBuf* b, const char* repl, const char* text,
                            const int32_t* caps, int32_t ngroups) {
  if (!repl) return;
  for (size_t i = 0; repl[i]; ++i) {
    if (repl[i] == '$' && repl[i + 1]) {
      char nx = repl[i + 1];
      if (nx == '$') {
        rxb_append(b, "$", 1);
        i++;
        continue;
      }
      if (nx >= '0' && nx <= '9') {
        int32_t g = nx - '0';
        i++;
        if (repl[i + 1] >= '0' && repl[i + 1] <= '9') {
          int32_t g2 = g * 10 + (repl[i + 1] - '0');
          if (g2 < ngroups) {
            g = g2;
            i++;
          }
        }
        if (g < ngroups && caps[g * 2] >= 0 && caps[g * 2 + 1] >= caps[g * 2]) {
          rxb_append(b, text + caps[g * 2],
                     (size_t)(caps[g * 2 + 1] - caps[g * 2]));
        }
        continue;
      }
    }
    rxb_append(b, &repl[i], 1);
  }
}

static char* rx_replace_impl(void* rp, const char* text, const char* repl,
                             int all) {
  const MylangRegex* rx = (const MylangRegex*)rp;
  if (!text) text = "";
  if (!rx) return rx_strdup_n(text, strlen(text));
  size_t len = strlen(text);
  RxBuf out = {NULL, 0, 0};
  rxb_append(&out, "", 0);

  size_t pos = 0;
  size_t last_emit = 0;
  int32_t caps[MYLANG_RX_SLOTS];

  while (pos <= len) {
    if (!rx_exec(rx, text, pos, 0, 0, caps)) break;
    int32_t ms = caps[0];
    int32_t me = caps[1];
    if (ms < 0 || me < ms) break;
    rxb_append(&out, text + last_emit, (size_t)ms - last_emit);
    rxb_append_repl(&out, repl, text, caps, rx->num_groups);
    last_emit = (size_t)me;
    if (!all) break;
    if (me > (int32_t)pos) {
      pos = (size_t)me;
    } else {
      if ((size_t)me < len) rxb_append(&out, text + me, 1);
      last_emit = (size_t)me + 1;
      pos = (size_t)me + 1;
    }
  }
  if (last_emit < len) rxb_append(&out, text + last_emit, len - last_emit);
  return out.data;
}

char* mylang_regex_replace(void* rp, const char* text, const char* repl) {
  return rx_replace_impl(rp, text, repl, 0);
}

char* mylang_regex_replace_all(void* rp, const char* text, const char* repl) {
  return rx_replace_impl(rp, text, repl, 1);
}

static void rx_arr_push_str(MylangArray* arr, char* s) {
  if (arr->len >= arr->cap) {
    int32_t ncap = arr->cap == 0 ? 4 : (arr->cap * 1618 + 999) / 1000;
    if (ncap <= arr->cap) ncap = arr->cap + 4;
    char** nd = (char**)mylang_realloc(arr->data, (size_t)ncap * sizeof(char*));
    if (!nd) exit(1);
    arr->data = nd;
    arr->cap = ncap;
  }
  ((char**)arr->data)[arr->len++] = s;
}

void mylang_regex_find_all(void* rp, const char* text, MylangArray* out) {
  if (!out) return;
  out->len = 0;
  out->cap = 0;
  out->data = NULL;
  const MylangRegex* rx = (const MylangRegex*)rp;
  if (!rx || !text) return;
  size_t len = strlen(text);
  size_t pos = 0;
  int32_t caps[MYLANG_RX_SLOTS];
  while (pos <= len) {
    if (!rx_exec(rx, text, pos, 0, 0, caps)) break;
    int32_t ms = caps[0];
    int32_t me = caps[1];
    if (ms < 0 || me < ms) break;
    rx_arr_push_str(out, rx_strdup_n(text + ms, (size_t)(me - ms)));
    pos = (me > (int32_t)pos) ? (size_t)me : (size_t)me + 1;
  }
}

void mylang_regex_split(void* rp, const char* text, MylangArray* out) {
  if (!out) return;
  out->len = 0;
  out->cap = 0;
  out->data = NULL;
  if (!text) text = "";
  const MylangRegex* rx = (const MylangRegex*)rp;
  size_t len = strlen(text);
  if (!rx) {
    rx_arr_push_str(out, rx_strdup_n(text, len));
    return;
  }
  size_t pos = 0;
  size_t last = 0;
  int32_t caps[MYLANG_RX_SLOTS];
  while (pos <= len) {
    if (!rx_exec(rx, text, pos, 0, 0, caps)) break;
    int32_t ms = caps[0];
    int32_t me = caps[1];
    if (ms < 0 || me < ms) break;
    if (me == ms && ms == (int32_t)pos && pos > 0) {
      pos++;
      continue;
    }
    rx_arr_push_str(out, rx_strdup_n(text + last, (size_t)ms - last));
    last = (size_t)me;
    pos = (me > (int32_t)pos) ? (size_t)me : (size_t)me + 1;
  }
  rx_arr_push_str(out, rx_strdup_n(text + last, len - last));
}
