/* Dynamic SQLite 3 wrapper for mylang (included by mylang_rt.c).
 * Loads winsqlite3.dll (built into Windows 10/11) with sqlite3.dll fallback,
 * or libsqlite3.dylib / libsqlite3.so.0 / libsqlite3.so on POSIX. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define ML_SQLITE_CALL __stdcall
#else
#include <pthread.h>
#define ML_SQLITE_CALL
#endif

#define ML_SQLITE_OK 0
#define ML_SQLITE_ROW 100
#define ML_SQLITE_DONE 101
#define ML_SQLITE_OPEN_READONLY 0x00000001
#define ML_SQLITE_OPEN_READWRITE 0x00000002
#define ML_SQLITE_OPEN_CREATE 0x00000004
#define ML_SQLITE_TRANSIENT ((void (*)(void*))(-1))

typedef struct ml_sqlite3 ml_sqlite3;
typedef struct ml_sqlite3_stmt ml_sqlite3_stmt;

typedef const char* (ML_SQLITE_CALL* pfn_sqlite3_libversion)(void);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_open_v2)(const char*, ml_sqlite3**, int, const char*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_close)(ml_sqlite3*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_exec)(ml_sqlite3*, const char*, int (*)(void*, int, char**, char**), void*, char**);
typedef void (ML_SQLITE_CALL* pfn_sqlite3_free)(void*);
typedef const char* (ML_SQLITE_CALL* pfn_sqlite3_errmsg)(ml_sqlite3*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_errcode)(ml_sqlite3*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_changes)(ml_sqlite3*);
typedef int64_t (ML_SQLITE_CALL* pfn_sqlite3_last_insert_rowid)(ml_sqlite3*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_busy_timeout)(ml_sqlite3*, int);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_prepare_v2)(ml_sqlite3*, const char*, int, ml_sqlite3_stmt**, const char**);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_finalize)(ml_sqlite3_stmt*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_step)(ml_sqlite3_stmt*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_reset)(ml_sqlite3_stmt*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_clear_bindings)(ml_sqlite3_stmt*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_parameter_index)(ml_sqlite3_stmt*, const char*);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_null)(ml_sqlite3_stmt*, int);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_int64)(ml_sqlite3_stmt*, int, int64_t);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_double)(ml_sqlite3_stmt*, int, double);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_text)(ml_sqlite3_stmt*, int, const char*, int, void (*)(void*));
typedef int (ML_SQLITE_CALL* pfn_sqlite3_bind_blob)(ml_sqlite3_stmt*, int, const void*, int, void (*)(void*));
typedef int (ML_SQLITE_CALL* pfn_sqlite3_column_count)(ml_sqlite3_stmt*);
typedef const char* (ML_SQLITE_CALL* pfn_sqlite3_column_name)(ml_sqlite3_stmt*, int);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_column_type)(ml_sqlite3_stmt*, int);
typedef int64_t (ML_SQLITE_CALL* pfn_sqlite3_column_int64)(ml_sqlite3_stmt*, int);
typedef double (ML_SQLITE_CALL* pfn_sqlite3_column_double)(ml_sqlite3_stmt*, int);
typedef const unsigned char* (ML_SQLITE_CALL* pfn_sqlite3_column_text)(ml_sqlite3_stmt*, int);
typedef const void* (ML_SQLITE_CALL* pfn_sqlite3_column_blob)(ml_sqlite3_stmt*, int);
typedef int (ML_SQLITE_CALL* pfn_sqlite3_column_bytes)(ml_sqlite3_stmt*, int);

typedef struct {
  int loaded;
  int failed;
#ifdef _WIN32
  HMODULE mod;
#else
  void* mod;
#endif
  pfn_sqlite3_libversion libversion;
  pfn_sqlite3_open_v2 open_v2;
  pfn_sqlite3_close close_v2;
  pfn_sqlite3_exec exec;
  pfn_sqlite3_free sfree;
  pfn_sqlite3_errmsg errmsg;
  pfn_sqlite3_errcode errcode;
  pfn_sqlite3_changes changes;
  pfn_sqlite3_last_insert_rowid last_insert_rowid;
  pfn_sqlite3_busy_timeout busy_timeout;
  pfn_sqlite3_prepare_v2 prepare_v2;
  pfn_sqlite3_finalize finalize;
  pfn_sqlite3_step step;
  pfn_sqlite3_reset reset;
  pfn_sqlite3_clear_bindings clear_bindings;
  pfn_sqlite3_bind_parameter_index bind_parameter_index;
  pfn_sqlite3_bind_null bind_null;
  pfn_sqlite3_bind_int64 bind_int64;
  pfn_sqlite3_bind_double bind_double;
  pfn_sqlite3_bind_text bind_text;
  pfn_sqlite3_bind_blob bind_blob;
  pfn_sqlite3_column_count column_count;
  pfn_sqlite3_column_name column_name;
  pfn_sqlite3_column_type column_type;
  pfn_sqlite3_column_int64 column_int64;
  pfn_sqlite3_column_double column_double;
  pfn_sqlite3_column_text column_text;
  pfn_sqlite3_column_blob column_blob;
  pfn_sqlite3_column_bytes column_bytes;
} MlSqliteApi;

static MlSqliteApi g_sq = {0};
static char g_sq_load_err[256] = {0};

#ifdef _WIN32
static INIT_ONCE g_sq_once = INIT_ONCE_STATIC_INIT;
#else
static pthread_once_t g_sq_once = PTHREAD_ONCE_INIT;
#endif

#if defined(_MSC_VER)
static __declspec(thread) char g_sqlite_err[512] = {0};
#else
static _Thread_local char g_sqlite_err[512] = {0};
#endif

static void ml_sqlite_set_err(const char* msg) {
  if (!msg) msg = "";
  snprintf(g_sqlite_err, sizeof(g_sqlite_err), "%s", msg);
}

static void ml_sqlite_set_db_err(ml_sqlite3* db, const char* fallback) {
  if (db && g_sq.errmsg) {
    const char* m = g_sq.errmsg(db);
    if (m && m[0]) {
      ml_sqlite_set_err(m);
      return;
    }
  }
  ml_sqlite_set_err(fallback ? fallback : "sqlite error");
}

static void* ml_sqlite_sym(const char* name) {
#ifdef _WIN32
  return (void*)GetProcAddress(g_sq.mod, name);
#else
  return dlsym(g_sq.mod, name);
#endif
}

static void ml_sqlite_do_load(void) {
#ifdef _WIN32
  g_sq.mod = LoadLibraryW(L"winsqlite3.dll");
  if (!g_sq.mod) g_sq.mod = LoadLibraryW(L"sqlite3.dll");
  if (!g_sq.mod) {
    g_sq.failed = 1;
    snprintf(g_sq_load_err, sizeof(g_sq_load_err),
             "failed to load winsqlite3.dll or sqlite3.dll");
    return;
  }
#elif defined(__APPLE__)
  g_sq.mod = dlopen("libsqlite3.dylib", RTLD_NOW);
  if (!g_sq.mod) {
    g_sq.failed = 1;
    snprintf(g_sq_load_err, sizeof(g_sq_load_err),
             "failed to load libsqlite3.dylib");
    return;
  }
#else
  g_sq.mod = dlopen("libsqlite3.so.0", RTLD_NOW);
  if (!g_sq.mod) g_sq.mod = dlopen("libsqlite3.so", RTLD_NOW);
  if (!g_sq.mod) {
    g_sq.failed = 1;
    snprintf(g_sq_load_err, sizeof(g_sq_load_err),
             "failed to load libsqlite3.so.0 or libsqlite3.so");
    return;
  }
#endif

  g_sq.libversion = (pfn_sqlite3_libversion)ml_sqlite_sym("sqlite3_libversion");
  g_sq.open_v2 = (pfn_sqlite3_open_v2)ml_sqlite_sym("sqlite3_open_v2");
  g_sq.close_v2 = (pfn_sqlite3_close)ml_sqlite_sym("sqlite3_close_v2");
  if (!g_sq.close_v2) g_sq.close_v2 = (pfn_sqlite3_close)ml_sqlite_sym("sqlite3_close");
  g_sq.exec = (pfn_sqlite3_exec)ml_sqlite_sym("sqlite3_exec");
  g_sq.sfree = (pfn_sqlite3_free)ml_sqlite_sym("sqlite3_free");
  g_sq.errmsg = (pfn_sqlite3_errmsg)ml_sqlite_sym("sqlite3_errmsg");
  g_sq.errcode = (pfn_sqlite3_errcode)ml_sqlite_sym("sqlite3_errcode");
  g_sq.changes = (pfn_sqlite3_changes)ml_sqlite_sym("sqlite3_changes");
  g_sq.last_insert_rowid = (pfn_sqlite3_last_insert_rowid)ml_sqlite_sym("sqlite3_last_insert_rowid");
  g_sq.busy_timeout = (pfn_sqlite3_busy_timeout)ml_sqlite_sym("sqlite3_busy_timeout");
  g_sq.prepare_v2 = (pfn_sqlite3_prepare_v2)ml_sqlite_sym("sqlite3_prepare_v2");
  g_sq.finalize = (pfn_sqlite3_finalize)ml_sqlite_sym("sqlite3_finalize");
  g_sq.step = (pfn_sqlite3_step)ml_sqlite_sym("sqlite3_step");
  g_sq.reset = (pfn_sqlite3_reset)ml_sqlite_sym("sqlite3_reset");
  g_sq.clear_bindings = (pfn_sqlite3_clear_bindings)ml_sqlite_sym("sqlite3_clear_bindings");
  g_sq.bind_parameter_index = (pfn_sqlite3_bind_parameter_index)ml_sqlite_sym("sqlite3_bind_parameter_index");
  g_sq.bind_null = (pfn_sqlite3_bind_null)ml_sqlite_sym("sqlite3_bind_null");
  g_sq.bind_int64 = (pfn_sqlite3_bind_int64)ml_sqlite_sym("sqlite3_bind_int64");
  g_sq.bind_double = (pfn_sqlite3_bind_double)ml_sqlite_sym("sqlite3_bind_double");
  g_sq.bind_text = (pfn_sqlite3_bind_text)ml_sqlite_sym("sqlite3_bind_text");
  g_sq.bind_blob = (pfn_sqlite3_bind_blob)ml_sqlite_sym("sqlite3_bind_blob");
  g_sq.column_count = (pfn_sqlite3_column_count)ml_sqlite_sym("sqlite3_column_count");
  g_sq.column_name = (pfn_sqlite3_column_name)ml_sqlite_sym("sqlite3_column_name");
  g_sq.column_type = (pfn_sqlite3_column_type)ml_sqlite_sym("sqlite3_column_type");
  g_sq.column_int64 = (pfn_sqlite3_column_int64)ml_sqlite_sym("sqlite3_column_int64");
  g_sq.column_double = (pfn_sqlite3_column_double)ml_sqlite_sym("sqlite3_column_double");
  g_sq.column_text = (pfn_sqlite3_column_text)ml_sqlite_sym("sqlite3_column_text");
  g_sq.column_blob = (pfn_sqlite3_column_blob)ml_sqlite_sym("sqlite3_column_blob");
  g_sq.column_bytes = (pfn_sqlite3_column_bytes)ml_sqlite_sym("sqlite3_column_bytes");

  if (!g_sq.open_v2 || !g_sq.close_v2 || !g_sq.exec || !g_sq.prepare_v2 ||
      !g_sq.finalize || !g_sq.step || !g_sq.bind_null || !g_sq.bind_int64 ||
      !g_sq.bind_double || !g_sq.bind_text || !g_sq.bind_blob ||
      !g_sq.column_count || !g_sq.column_name || !g_sq.column_type ||
      !g_sq.column_int64 || !g_sq.column_double || !g_sq.column_text ||
      !g_sq.column_blob || !g_sq.column_bytes) {
    g_sq.failed = 1;
    snprintf(g_sq_load_err, sizeof(g_sq_load_err),
             "loaded sqlite library is missing required symbols");
    return;
  }

  g_sq.loaded = 1;
}

#ifdef _WIN32
static BOOL CALLBACK ml_sqlite_init_once_win(PINIT_ONCE once, PVOID param,
                                             PVOID* ctx) {
  (void)once;
  (void)param;
  (void)ctx;
  ml_sqlite_do_load();
  return TRUE;
}
#endif

static int ml_sqlite_ensure_loaded(void) {
#ifdef _WIN32
  InitOnceExecuteOnce(&g_sq_once, ml_sqlite_init_once_win, NULL, NULL);
#else
  pthread_once(&g_sq_once, ml_sqlite_do_load);
#endif
  if (!g_sq.loaded) {
    ml_sqlite_set_err(g_sq_load_err[0] ? g_sq_load_err : "sqlite load failed");
    return 0;
  }
  return 1;
}

static char* ml_sqlite_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0 && s) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

typedef struct {
  ml_sqlite3_stmt* stmt;
  ml_sqlite3* db;
} MlSqliteStmtBox;

const char* mylang_sqlite_last_error(void) { return g_sqlite_err; }

const char* mylang_sqlite_version(void) {
  if (!ml_sqlite_ensure_loaded() || !g_sq.libversion) return "";
  const char* v = g_sq.libversion();
  return v ? ml_sqlite_strdup_n(v, strlen(v)) : ml_sqlite_strdup_n("", 0);
}

void* mylang_sqlite_open(const char* path, int32_t flags) {
  g_sqlite_err[0] = '\0';
  if (!ml_sqlite_ensure_loaded()) return NULL;
  if (!path) path = ":memory:";
  int fl = (flags == 0) ? (ML_SQLITE_OPEN_READWRITE | ML_SQLITE_OPEN_CREATE)
                        : (int)flags;
  ml_sqlite3* db = NULL;
  int rc = g_sq.open_v2(path, &db, fl, NULL);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(db, "sqlite3_open_v2 failed");
    if (db) g_sq.close_v2(db);
    return NULL;
  }
  return (void*)db;
}

int32_t mylang_sqlite_close(void* dbp) {
  if (!dbp || !ml_sqlite_ensure_loaded()) return 0;
  int rc = g_sq.close_v2((ml_sqlite3*)dbp);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err((ml_sqlite3*)dbp, "sqlite3_close failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_busy_timeout(void* dbp, int32_t ms) {
  if (!dbp || !ml_sqlite_ensure_loaded() || !g_sq.busy_timeout) return 0;
  int rc = g_sq.busy_timeout((ml_sqlite3*)dbp, (int)ms);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err((ml_sqlite3*)dbp, "sqlite3_busy_timeout failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_exec(void* dbp, const char* sql) {
  g_sqlite_err[0] = '\0';
  if (!dbp || !sql || !ml_sqlite_ensure_loaded()) {
    ml_sqlite_set_err("invalid db or sql");
    return 0;
  }
  char* errmsg = NULL;
  int rc = g_sq.exec((ml_sqlite3*)dbp, sql, NULL, NULL, &errmsg);
  if (rc != ML_SQLITE_OK) {
    if (errmsg) {
      ml_sqlite_set_err(errmsg);
      if (g_sq.sfree) g_sq.sfree(errmsg);
    } else {
      ml_sqlite_set_db_err((ml_sqlite3*)dbp, "sqlite3_exec failed");
    }
    return 0;
  }
  if (errmsg && g_sq.sfree) g_sq.sfree(errmsg);
  return 1;
}

int32_t mylang_sqlite_changes(void* dbp) {
  if (!dbp || !ml_sqlite_ensure_loaded() || !g_sq.changes) return 0;
  return (int32_t)g_sq.changes((ml_sqlite3*)dbp);
}

int64_t mylang_sqlite_last_insert_rowid(void* dbp) {
  if (!dbp || !ml_sqlite_ensure_loaded() || !g_sq.last_insert_rowid) return 0;
  return g_sq.last_insert_rowid((ml_sqlite3*)dbp);
}

void* mylang_sqlite_prepare(void* dbp, const char* sql) {
  g_sqlite_err[0] = '\0';
  if (!dbp || !sql || !ml_sqlite_ensure_loaded()) {
    ml_sqlite_set_err("invalid db or sql");
    return NULL;
  }
  ml_sqlite3_stmt* stmt = NULL;
  int rc = g_sq.prepare_v2((ml_sqlite3*)dbp, sql, -1, &stmt, NULL);
  if (rc != ML_SQLITE_OK || !stmt) {
    ml_sqlite_set_db_err((ml_sqlite3*)dbp, "sqlite3_prepare_v2 failed");
    return NULL;
  }
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)mylang_calloc(1, sizeof(*box));
  if (!box) exit(1);
  box->stmt = stmt;
  box->db = (ml_sqlite3*)dbp;
  return (void*)box;
}

void mylang_sqlite_finalize(void* sp) {
  if (!sp || !ml_sqlite_ensure_loaded()) return;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (box->stmt) {
    g_sq.finalize(box->stmt);
    box->stmt = NULL;
  }
  mylang_free(box);
}

int32_t mylang_sqlite_step(void* sp) {
  g_sqlite_err[0] = '\0';
  if (!sp || !ml_sqlite_ensure_loaded()) {
    ml_sqlite_set_err("invalid statement");
    return -1;
  }
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) {
    ml_sqlite_set_err("statement already finalized");
    return -1;
  }
  int rc = g_sq.step(box->stmt);
  if (rc == ML_SQLITE_ROW) return 1;
  if (rc == ML_SQLITE_DONE) return 0;
  ml_sqlite_set_db_err(box->db, "sqlite3_step failed");
  return -1;
}

int32_t mylang_sqlite_reset(void* sp) {
  if (!sp || !ml_sqlite_ensure_loaded() || !g_sq.reset) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  int rc = g_sq.reset(box->stmt);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_reset failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_clear_bindings(void* sp) {
  if (!sp || !ml_sqlite_ensure_loaded() || !g_sq.clear_bindings) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  return g_sq.clear_bindings(box->stmt) == ML_SQLITE_OK ? 1 : 0;
}

int32_t mylang_sqlite_bind_index(void* sp, const char* name) {
  if (!sp || !name || !ml_sqlite_ensure_loaded() || !g_sq.bind_parameter_index)
    return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  return (int32_t)g_sq.bind_parameter_index(box->stmt, name);
}

int32_t mylang_sqlite_bind_null(void* sp, int32_t idx) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  int rc = g_sq.bind_null(box->stmt, (int)idx);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_bind_null failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_bind_int(void* sp, int32_t idx, int64_t val) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  int rc = g_sq.bind_int64(box->stmt, (int)idx, val);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_bind_int64 failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_bind_float(void* sp, int32_t idx, double val) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  int rc = g_sq.bind_double(box->stmt, (int)idx, val);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_bind_double failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_bind_str(void* sp, int32_t idx, const char* val) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  if (!val) return mylang_sqlite_bind_null(sp, idx);
  int rc = g_sq.bind_text(box->stmt, (int)idx, val, -1, ML_SQLITE_TRANSIENT);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_bind_text failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_bind_blob(void* sp, int32_t idx, const void* data,
                                size_t len) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  const void* ptr = (len > 0 && data) ? data : (const void*)"";
  int rc = g_sq.bind_blob(box->stmt, (int)idx, ptr, (int)len, ML_SQLITE_TRANSIENT);
  if (rc != ML_SQLITE_OK) {
    ml_sqlite_set_db_err(box->db, "sqlite3_bind_blob failed");
    return 0;
  }
  return 1;
}

int32_t mylang_sqlite_column_count(void* sp) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  return (int32_t)g_sq.column_count(box->stmt);
}

const char* mylang_sqlite_column_name(void* sp, int32_t col) {
  if (!sp || !ml_sqlite_ensure_loaded()) return ml_sqlite_strdup_n("", 0);
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return ml_sqlite_strdup_n("", 0);
  const char* n = g_sq.column_name(box->stmt, (int)col);
  return n ? ml_sqlite_strdup_n(n, strlen(n)) : ml_sqlite_strdup_n("", 0);
}

int32_t mylang_sqlite_column_type(void* sp, int32_t col) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 5;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 5;
  return (int32_t)g_sq.column_type(box->stmt, (int)col);
}

int64_t mylang_sqlite_column_int(void* sp, int32_t col) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0;
  return g_sq.column_int64(box->stmt, (int)col);
}

double mylang_sqlite_column_float(void* sp, int32_t col) {
  if (!sp || !ml_sqlite_ensure_loaded()) return 0.0;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return 0.0;
  return g_sq.column_double(box->stmt, (int)col);
}

const char* mylang_sqlite_column_str(void* sp, int32_t col) {
  if (!sp || !ml_sqlite_ensure_loaded()) return ml_sqlite_strdup_n("", 0);
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return ml_sqlite_strdup_n("", 0);
  const unsigned char* txt = g_sq.column_text(box->stmt, (int)col);
  if (!txt) return ml_sqlite_strdup_n("", 0);
  int n = g_sq.column_bytes(box->stmt, (int)col);
  if (n < 0) n = 0;
  return ml_sqlite_strdup_n((const char*)txt, (size_t)n);
}

void* mylang_sqlite_column_blob(void* sp, int32_t col, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!sp || !ml_sqlite_ensure_loaded()) return NULL;
  MlSqliteStmtBox* box = (MlSqliteStmtBox*)sp;
  if (!box->stmt) return NULL;
  const void* src = g_sq.column_blob(box->stmt, (int)col);
  int n = g_sq.column_bytes(box->stmt, (int)col);
  if (!src || n <= 0) return NULL;
  void* dst = mylang_alloc((size_t)n);
  if (!dst) exit(1);
  memcpy(dst, src, (size_t)n);
  if (out_len) *out_len = (size_t)n;
  return dst;
}
