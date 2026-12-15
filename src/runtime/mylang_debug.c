/* Native interactive debugger runtime for `mylangc build --debug`.
 * Activated when MYLANG_DEBUG=1 is set in the environment.
 * Protocol:
 *   stderr -> IDE:
 *     @DBG PAUSED <file>|<line>|<func>|<depth>
 *     @DBG STACK <depth>|<func>|<file>|<line>
 *     @DBG VAR <name>|<type>|<value>
 *     @DBG END
 *   IDE -> stdin:
 *     bp <file>|<line>
 *     bpclear
 *     c   (continue to next breakpoint)
 *     n   (step over)
 *     s   (step into)
 *     o   (step out)
 *     q   (quit immediately)
 */

#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DBG_MAX_FRAMES 128
#define DBG_MAX_VARS 256
#define DBG_MAX_BPS 128

enum {
  DBG_V_INT = 1,
  DBG_V_FLOAT = 2,
  DBG_V_BOOL = 3,
  DBG_V_STR = 4,
  DBG_V_CUSTOM = 5
};

enum {
  DBG_MODE_INIT = 0,
  DBG_MODE_CONTINUE = 1,
  DBG_MODE_STEP_IN = 2,
  DBG_MODE_STEP_OVER = 3,
  DBG_MODE_STEP_OUT = 4
};

typedef struct {
  char name[96];
  char vtype[64];
  int kind;
  int64_t ival;
  double fval;
  char sval[128];
} DbgVar;

typedef struct {
  const char* func;
  const char* file;
  int32_t line;
  DbgVar vars[DBG_MAX_VARS];
  int var_count;
} DbgFrame;

typedef struct {
  char file[512];
  int32_t line;
} DbgBp;

static int g_dbg_checked = 0;
static int g_dbg_enabled = 0;
static int g_dbg_mode = DBG_MODE_INIT;
static int g_dbg_target_depth = 0;
static const char* g_dbg_last_file = NULL;
static int32_t g_dbg_last_line = -1;

static DbgFrame g_dbg_frames[DBG_MAX_FRAMES];
static int g_dbg_depth = 0;

static DbgBp g_dbg_bps[DBG_MAX_BPS];
static int g_dbg_bp_count = 0;

static int dbg_is_enabled(void) {
  if (!g_dbg_checked) {
    g_dbg_checked = 1;
    const char* env = getenv("MYLANG_DEBUG");
    g_dbg_enabled = (env && env[0] == '1') ? 1 : 0;
    if (g_dbg_enabled) {
      setvbuf(stdout, NULL, _IONBF, 0);
      setvbuf(stderr, NULL, _IONBF, 0);
    }
  }
  return g_dbg_enabled;
}

static const char* dbg_basename(const char* p) {
  if (!p) return "";
  const char* last = p;
  for (const char* s = p; *s; ++s) {
    if (*s == '/' || *s == '\\') last = s + 1;
  }
  return last;
}

static int dbg_path_eq(const char* a, const char* b) {
  if (!a || !b) return 0;
  /* Compare full path case-insensitively with normalized slashes. */
  const char* pa = a;
  const char* pb = b;
  while (*pa && *pb) {
    char ca = (*pa == '\\') ? '/' : (char)tolower((unsigned char)*pa);
    char cb = (*pb == '\\') ? '/' : (char)tolower((unsigned char)*pb);
    if (ca != cb) break;
    ++pa;
    ++pb;
  }
  if (*pa == '\0' && *pb == '\0') return 1;
  /* Fallback: basename match when one side is relative/short. */
  const char* ba = dbg_basename(a);
  const char* bb = dbg_basename(b);
  if (!*ba || !*bb) return 0;
  while (*ba && *bb) {
    if (tolower((unsigned char)*ba) != tolower((unsigned char)*bb)) return 0;
    ++ba;
    ++bb;
  }
  return (*ba == '\0' && *bb == '\0') ? 1 : 0;
}

static int dbg_has_bp(const char* file, int32_t line) {
  for (int i = 0; i < g_dbg_bp_count; ++i) {
    if (g_dbg_bps[i].line == line && dbg_path_eq(g_dbg_bps[i].file, file)) {
      return 1;
    }
  }
  return 0;
}

static void dbg_sanitize_str(const char* src, char* dst, size_t cap) {
  if (!dst || cap == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t o = 0;
  for (size_t i = 0; src[i] && o + 2 < cap; ++i) {
    unsigned char c = (unsigned char)src[i];
    if (c == '\n') {
      dst[o++] = '\\';
      dst[o++] = 'n';
    } else if (c == '\r') {
      dst[o++] = '\\';
      dst[o++] = 'r';
    } else if (c == '|') {
      dst[o++] = '/';
    } else if (c < 32) {
      dst[o++] = ' ';
    } else {
      dst[o++] = (char)c;
    }
  }
  dst[o] = '\0';
}

static void dbg_emit_state(const char* file, int32_t line) {
  const char* func =
      (g_dbg_depth > 0 && g_dbg_frames[g_dbg_depth - 1].func)
          ? g_dbg_frames[g_dbg_depth - 1].func
          : "<top>";
  fprintf(stderr, "@DBG PAUSED %s|%d|%s|%d\n", file ? file : "", (int)line,
          func, g_dbg_depth);
  for (int i = g_dbg_depth - 1; i >= 0; --i) {
    fprintf(stderr, "@DBG STACK %d|%s|%s|%d\n", i + 1,
            g_dbg_frames[i].func ? g_dbg_frames[i].func : "<fn>",
            g_dbg_frames[i].file ? g_dbg_frames[i].file : "",
            (int)g_dbg_frames[i].line);
  }
  if (g_dbg_depth > 0) {
    DbgFrame* f = &g_dbg_frames[g_dbg_depth - 1];
    for (int i = 0; i < f->var_count; ++i) {
      DbgVar* v = &f->vars[i];
      if (v->kind == DBG_V_INT) {
        fprintf(stderr, "@DBG VAR %s|int|%lld\n", v->name,
                (long long)v->ival);
      } else if (v->kind == DBG_V_FLOAT) {
        fprintf(stderr, "@DBG VAR %s|float|%.12g\n", v->name, v->fval);
      } else if (v->kind == DBG_V_BOOL) {
        fprintf(stderr, "@DBG VAR %s|bool|%s\n", v->name,
                v->ival ? "true" : "false");
      } else if (v->kind == DBG_V_STR) {
        fprintf(stderr, "@DBG VAR %s|str|\"%s\"\n", v->name, v->sval);
      } else if (v->kind == DBG_V_CUSTOM) {
        fprintf(stderr, "@DBG VAR %s|%s|%s\n", v->name,
                v->vtype[0] ? v->vtype : "val", v->sval);
      }
    }
  }
  fprintf(stderr, "@DBG END\n");
  fflush(stderr);
}

static void dbg_read_commands(int emit_pause, const char* file, int32_t line) {
  if (emit_pause) {
    dbg_emit_state(file, line);
  }
  char buf[1024];
  while (fgets(buf, sizeof(buf), stdin)) {
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
      buf[--len] = '\0';
    }
    if (len == 0) continue;
    if (strcmp(buf, "bpclear") == 0) {
      g_dbg_bp_count = 0;
    } else if (strncmp(buf, "bp ", 3) == 0) {
      char* bar = strrchr(buf + 3, '|');
      if (bar && g_dbg_bp_count < DBG_MAX_BPS) {
        *bar = '\0';
        int32_t bline = (int32_t)atoi(bar + 1);
        if (bline > 0) {
          strncpy(g_dbg_bps[g_dbg_bp_count].file, buf + 3,
                  sizeof(g_dbg_bps[0].file) - 1);
          g_dbg_bps[g_dbg_bp_count].file[sizeof(g_dbg_bps[0].file) - 1] = '\0';
          g_dbg_bps[g_dbg_bp_count].line = bline;
          g_dbg_bp_count++;
        }
      }
    } else if (strcmp(buf, "c") == 0) {
      g_dbg_mode = DBG_MODE_CONTINUE;
      return;
    } else if (strcmp(buf, "s") == 0) {
      g_dbg_mode = DBG_MODE_STEP_IN;
      return;
    } else if (strcmp(buf, "n") == 0) {
      g_dbg_mode = DBG_MODE_STEP_OVER;
      g_dbg_target_depth = g_dbg_depth;
      return;
    } else if (strcmp(buf, "o") == 0) {
      g_dbg_mode = DBG_MODE_STEP_OUT;
      g_dbg_target_depth = g_dbg_depth;
      return;
    } else if (strcmp(buf, "q") == 0) {
      exit(0);
    }
  }
  /* EOF on stdin -> terminate cleanly */
  exit(0);
}

static DbgVar* dbg_find_or_add_var(const char* name) {
  if (!name || !name[0] || g_dbg_depth <= 0) return NULL;
  DbgFrame* f = &g_dbg_frames[g_dbg_depth - 1];
  for (int i = 0; i < f->var_count; ++i) {
    if (strcmp(f->vars[i].name, name) == 0) return &f->vars[i];
  }
  if (f->var_count >= DBG_MAX_VARS) return NULL;
  DbgVar* v = &f->vars[f->var_count++];
  memset(v, 0, sizeof(*v));
  strncpy(v->name, name, sizeof(v->name) - 1);
  return v;
}

void mylang_dbg_enter(const char* func, const char* file, int32_t line) {
  if (!dbg_is_enabled()) return;
  if (g_dbg_depth < DBG_MAX_FRAMES) {
    DbgFrame* f = &g_dbg_frames[g_dbg_depth++];
    f->func = func;
    f->file = file;
    f->line = line;
    f->var_count = 0;
  }
}

void mylang_dbg_leave(void) {
  if (!dbg_is_enabled()) return;
  if (g_dbg_depth > 0) g_dbg_depth--;
}

void mylang_dbg_step(const char* file, int32_t line) {
  if (!dbg_is_enabled()) return;
  if (g_dbg_depth > 0) {
    g_dbg_frames[g_dbg_depth - 1].file = file;
    g_dbg_frames[g_dbg_depth - 1].line = line;
  }
  if (g_dbg_mode == DBG_MODE_INIT) {
    /* Read initial breakpoints + start mode (c or s) from IDE. */
    dbg_read_commands(0, file, line);
  }
  int should_pause = 0;
  if (dbg_has_bp(file, line)) {
    should_pause = 1;
  } else if (g_dbg_mode == DBG_MODE_STEP_IN) {
    should_pause = 1;
  } else if (g_dbg_mode == DBG_MODE_STEP_OVER) {
    if (g_dbg_depth <= g_dbg_target_depth) should_pause = 1;
  } else if (g_dbg_mode == DBG_MODE_STEP_OUT) {
    if (g_dbg_depth < g_dbg_target_depth) should_pause = 1;
  }
  if (should_pause) {
    g_dbg_last_file = file;
    g_dbg_last_line = line;
    dbg_read_commands(1, file, line);
  }
}

void mylang_dbg_var_int(const char* name, int64_t val) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_INT;
  v->ival = val;
}

void mylang_dbg_var_float(const char* name, double val) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_FLOAT;
  v->fval = val;
}

void mylang_dbg_var_bool(const char* name, int32_t val) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_BOOL;
  v->ival = val ? 1 : 0;
}

void mylang_dbg_var_str(const char* name, const char* val) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_STR;
  dbg_sanitize_str(val, v->sval, sizeof(v->sval));
}

void mylang_dbg_var_custom(const char* name, const char* type_name,
                           const char* val_str) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_CUSTOM;
  dbg_sanitize_str(type_name ? type_name : "val", v->vtype, sizeof(v->vtype));
  dbg_sanitize_str(val_str ? val_str : "", v->sval, sizeof(v->sval));
}

void mylang_dbg_var_ptr(const char* name, const char* type_name,
                        const void* ptr_val) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_CUSTOM;
  dbg_sanitize_str(type_name ? type_name : "ptr", v->vtype, sizeof(v->vtype));
  if (!ptr_val) {
    snprintf(v->sval, sizeof(v->sval), "null");
  } else {
    snprintf(v->sval, sizeof(v->sval), "0x%llx",
             (unsigned long long)(uintptr_t)ptr_val);
  }
}

void mylang_dbg_var_len(const char* name, const char* type_name, int64_t count,
                        int32_t is_map) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_CUSTOM;
  dbg_sanitize_str(type_name ? type_name : (is_map ? "map" : "array"),
                   v->vtype, sizeof(v->vtype));
  if (is_map) {
    snprintf(v->sval, sizeof(v->sval), "{len=%lld}", (long long)count);
  } else {
    snprintf(v->sval, sizeof(v->sval), "[len=%lld]", (long long)count);
  }
}

void mylang_dbg_var_enum(const char* name, const char* enum_name, int32_t tag,
                         const char* variants_csv) {
  if (!dbg_is_enabled()) return;
  DbgVar* v = dbg_find_or_add_var(name);
  if (!v) return;
  v->kind = DBG_V_CUSTOM;
  const char* ename = enum_name ? enum_name : "enum";
  dbg_sanitize_str(ename, v->vtype, sizeof(v->vtype));
  const char* found = NULL;
  size_t found_len = 0;
  if (variants_csv && tag >= 0) {
    int cur = 0;
    const char* p = variants_csv;
    while (*p) {
      const char* comma = strchr(p, ',');
      size_t seg_len = comma ? (size_t)(comma - p) : strlen(p);
      if (cur == tag) {
        found = p;
        found_len = seg_len;
        break;
      }
      if (!comma) break;
      p = comma + 1;
      cur++;
    }
  }
  if (found && found_len > 0) {
    char vbuf[64];
    size_t cp = found_len < sizeof(vbuf) - 1 ? found_len : sizeof(vbuf) - 1;
    memcpy(vbuf, found, cp);
    vbuf[cp] = '\0';
    snprintf(v->sval, sizeof(v->sval), "%s.%s", v->vtype, vbuf);
  } else {
    snprintf(v->sval, sizeof(v->sval), "%s(tag=%d)", v->vtype, (int)tag);
  }
}
