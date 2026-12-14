/* Portable child process spawning, pipes, and argv execution (included by mylang_rt.c). */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char** environ;
#endif

#if defined(_MSC_VER)
static __declspec(thread) char g_proc_err[512] = {0};
#else
static _Thread_local char g_proc_err[512] = {0};
#endif

const char* mylang_proc_last_error(void) { return g_proc_err; }

static void proc_set_err(const char* msg) {
  if (!msg) msg = "unknown process error";
  snprintf(g_proc_err, sizeof(g_proc_err), "%s", msg);
}

static char* proc_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* proc_strdup(const char* s) {
  return proc_strdup_n(s ? s : "", s ? strlen(s) : 0);
}

/* ---- Dynamic Byte Buffer & String List ---- */

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} ProcBuf;

static void pb_reserve(ProcBuf* b, size_t need) {
  if (b->len + need + 1 <= b->cap) return;
  size_t ncap = b->cap == 0 ? 256 : b->cap;
  while (ncap < b->len + need + 1) {
    size_t next = (ncap * 1618 + 999) / 1000;
    ncap = next > ncap ? next : ncap + 256;
  }
  char* nd = (char*)mylang_realloc(b->data, ncap);
  if (!nd) exit(1);
  b->data = nd;
  b->cap = ncap;
}

static void pb_append(ProcBuf* b, const char* s, size_t n) {
  pb_reserve(b, n);
  if (n > 0) memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void pb_append_cstr(ProcBuf* b, const char* s) {
  if (s) pb_append(b, s, strlen(s));
}

static void pb_push(ProcBuf* b, char c) { pb_append(b, &c, 1); }

typedef struct {
  char** items;
  int32_t len;
  int32_t cap;
} ProcStrVec;

static void psv_push(ProcStrVec* v, const char* s) {
  if (v->len >= v->cap) {
    int32_t ncap = v->cap == 0 ? 8 : (v->cap * 1618 + 999) / 1000;
    if (ncap <= v->cap) ncap = v->cap + 4;
    char** ni =
        (char**)mylang_realloc(v->items, (size_t)ncap * sizeof(char*));
    if (!ni) exit(1);
    v->items = ni;
    v->cap = ncap;
  }
  v->items[v->len++] = proc_strdup(s);
}

static void psv_free(ProcStrVec* v) {
  for (int32_t i = 0; i < v->len; ++i) mylang_free(v->items[i]);
  mylang_free(v->items);
  v->items = NULL;
  v->len = 0;
  v->cap = 0;
}

/* ---- Command Spec Builder ---- */

typedef struct {
  char* program;
  ProcStrVec args;
  char* cwd;
  ProcStrVec env_keys;
  ProcStrVec env_vals;
  ProcStrVec env_removes;
  int env_clear;
  int inherit_stdio;
  int no_window;
  int32_t timeout_ms;
  char* stdin_data;
} MylangProcSpec;

void* mylang_proc_spec_new(const char* program) {
  MylangProcSpec* sp = (MylangProcSpec*)mylang_calloc(1, sizeof(*sp));
  if (!sp) exit(1);
  sp->program = proc_strdup(program ? program : "");
  sp->cwd = proc_strdup("");
  sp->stdin_data = proc_strdup("");
  return sp;
}

void mylang_proc_spec_arg(void* p, const char* arg) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp || !arg) return;
  psv_push(&sp->args, arg);
}

void mylang_proc_spec_cwd(void* p, const char* cwd) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  mylang_free(sp->cwd);
  sp->cwd = proc_strdup(cwd ? cwd : "");
}

void mylang_proc_spec_env(void* p, const char* k, const char* v) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp || !k || !k[0]) return;
  psv_push(&sp->env_keys, k);
  psv_push(&sp->env_vals, v ? v : "");
}

void mylang_proc_spec_env_remove(void* p, const char* k) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp || !k || !k[0]) return;
  psv_push(&sp->env_removes, k);
}

void mylang_proc_spec_env_clear(void* p) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  sp->env_clear = 1;
}

void mylang_proc_spec_inherit_stdio(void* p, int32_t enabled) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  sp->inherit_stdio = enabled ? 1 : 0;
}

void mylang_proc_spec_no_window(void* p, int32_t enabled) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  sp->no_window = enabled ? 1 : 0;
}

void mylang_proc_spec_timeout(void* p, int32_t ms) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  sp->timeout_ms = ms > 0 ? ms : 0;
}

void mylang_proc_spec_stdin(void* p, const char* data) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  mylang_free(sp->stdin_data);
  sp->stdin_data = proc_strdup(data ? data : "");
}

void mylang_proc_spec_free(void* p) {
  MylangProcSpec* sp = (MylangProcSpec*)p;
  if (!sp) return;
  mylang_free(sp->program);
  psv_free(&sp->args);
  mylang_free(sp->cwd);
  psv_free(&sp->env_keys);
  psv_free(&sp->env_vals);
  psv_free(&sp->env_removes);
  mylang_free(sp->stdin_data);
  mylang_free(sp);
}

/* ---- Child Process Handle ---- */

typedef struct {
#ifdef _WIN32
  HANDLE hProcess;
  HANDLE hStdinW;
  HANDLE hStdoutR;
  HANDLE hStderrR;
  DWORD pid;
#else
  pid_t pid;
  int fdStdinW;
  int fdStdoutR;
  int fdStderrR;
#endif
  int exited;
  int32_t exit_code;
} MylangChild;

#ifdef _WIN32
static wchar_t* proc_utf8_to_wide(const char* s) {
  if (!s) return NULL;
  int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (need <= 0) need = 1;
  wchar_t* ws = (wchar_t*)mylang_alloc((size_t)need * sizeof(wchar_t));
  if (!ws) exit(1);
  if (MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, need) <= 0) ws[0] = L'\0';
  return ws;
}

static char* proc_wide_to_utf8(const wchar_t* ws) {
  if (!ws) return proc_strdup("");
  int need = WideCharToMultiByte(CP_UTF8, 0, ws, -1, NULL, 0, NULL, NULL);
  if (need <= 0) return proc_strdup("");
  char* out = (char*)mylang_alloc((size_t)need);
  if (!out) exit(1);
  if (WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, need, NULL, NULL) <= 0)
    out[0] = '\0';
  return out;
}

static void win_append_quoted_arg(ProcBuf* b, const char* arg) {
  int need_quote = (!arg[0]);
  for (const char* p = arg; *p; ++p) {
    if (*p == ' ' || *p == '\t' || *p == '"' || *p == '\n' || *p == '\v') {
      need_quote = 1;
      break;
    }
  }
  if (!need_quote) {
    pb_append_cstr(b, arg);
    return;
  }
  pb_push(b, '"');
  size_t bs = 0;
  for (const char* p = arg; *p; ++p) {
    if (*p == '\\') {
      bs++;
    } else if (*p == '"') {
      for (size_t i = 0; i < bs * 2 + 1; ++i) pb_push(b, '\\');
      pb_push(b, '"');
      bs = 0;
    } else {
      for (size_t i = 0; i < bs; ++i) pb_push(b, '\\');
      pb_push(b, *p);
      bs = 0;
    }
  }
  for (size_t i = 0; i < bs * 2; ++i) pb_push(b, '\\');
  pb_push(b, '"');
}

static wchar_t* win_build_env_block_w(const MylangProcSpec* sp) {
  if (!sp->env_clear && sp->env_keys.len == 0 && sp->env_removes.len == 0)
    return NULL;
  ProcStrVec entries = {NULL, 0, 0};
  if (!sp->env_clear) {
    LPWCH base = GetEnvironmentStringsW();
    if (base) {
      const wchar_t* cur = base;
      while (*cur) {
        size_t wlen = wcslen(cur);
        char* u8 = proc_wide_to_utf8(cur);
        const char* eq = strchr(u8, '=');
        int skip = 0;
        if (eq && eq > u8) {
          size_t klen = (size_t)(eq - u8);
          for (int32_t i = 0; i < sp->env_keys.len; ++i) {
            if (strlen(sp->env_keys.items[i]) == klen &&
                _strnicmp(sp->env_keys.items[i], u8, klen) == 0) {
              skip = 1;
              break;
            }
          }
          if (!skip) {
            for (int32_t i = 0; i < sp->env_removes.len; ++i) {
              if (strlen(sp->env_removes.items[i]) == klen &&
                  _strnicmp(sp->env_removes.items[i], u8, klen) == 0) {
                skip = 1;
                break;
              }
            }
          }
        }
        if (!skip) psv_push(&entries, u8);
        mylang_free(u8);
        cur += wlen + 1;
      }
      FreeEnvironmentStringsW(base);
    }
  }
  for (int32_t i = 0; i < sp->env_keys.len; ++i) {
    ProcBuf kv = {NULL, 0, 0};
    pb_append_cstr(&kv, sp->env_keys.items[i]);
    pb_push(&kv, '=');
    pb_append_cstr(&kv, sp->env_vals.items[i]);
    psv_push(&entries, kv.data ? kv.data : "");
    mylang_free(kv.data);
  }
  size_t total_w = 1;
  for (int32_t i = 0; i < entries.len; ++i) {
    int n = MultiByteToWideChar(CP_UTF8, 0, entries.items[i], -1, NULL, 0);
    if (n > 0) total_w += (size_t)n;
  }
  wchar_t* blk = (wchar_t*)mylang_alloc((total_w + 1) * sizeof(wchar_t));
  if (!blk) exit(1);
  size_t pos = 0;
  for (int32_t i = 0; i < entries.len; ++i) {
    int n = MultiByteToWideChar(CP_UTF8, 0, entries.items[i], -1, blk + pos,
                                (int)(total_w - pos));
    if (n > 0) pos += (size_t)n;
  }
  if (pos == 0) blk[pos++] = L'\0';
  blk[pos] = L'\0';
  psv_free(&entries);
  return blk;
}
#endif

void* mylang_proc_spawn(void* spec_ptr) {
  g_proc_err[0] = '\0';
  MylangProcSpec* sp = (MylangProcSpec*)spec_ptr;
  if (!sp || !sp->program[0]) {
    proc_set_err("empty program name");
    return NULL;
  }

#ifdef _WIN32
  HANDLE in_r = NULL, in_w = NULL;
  HANDLE out_r = NULL, out_w = NULL;
  HANDLE err_r = NULL, err_w = NULL;

  if (!sp->inherit_stdio) {
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    if (!CreatePipe(&in_r, &in_w, &sa, 0) ||
        !CreatePipe(&out_r, &out_w, &sa, 0) ||
        !CreatePipe(&err_r, &err_w, &sa, 0)) {
      if (in_r) CloseHandle(in_r);
      if (in_w) CloseHandle(in_w);
      if (out_r) CloseHandle(out_r);
      if (out_w) CloseHandle(out_w);
      if (err_r) CloseHandle(err_r);
      if (err_w) CloseHandle(err_w);
      proc_set_err("CreatePipe failed");
      return NULL;
    }

    SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
  }

  ProcBuf cmdline = {NULL, 0, 0};
  win_append_quoted_arg(&cmdline, sp->program);
  for (int32_t i = 0; i < sp->args.len; ++i) {
    pb_push(&cmdline, ' ');
    win_append_quoted_arg(&cmdline, sp->args.items[i]);
  }

  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  memset(&si, 0, sizeof(si));
  memset(&pi, 0, sizeof(pi));
  si.cb = sizeof(si);
  if (!sp->inherit_stdio) {
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_r;
    si.hStdOutput = out_w;
    si.hStdError = err_w;
  }

  wchar_t* cmdline_w = proc_utf8_to_wide(cmdline.data ? cmdline.data : "");
  wchar_t* env_blk = win_build_env_block_w(sp);
  wchar_t* cwd_w = sp->cwd[0] ? proc_utf8_to_wide(sp->cwd) : NULL;
  DWORD cflags = (env_blk ? CREATE_UNICODE_ENVIRONMENT : 0) |
                 (sp->no_window ? CREATE_NO_WINDOW : 0);

  BOOL ok = CreateProcessW(NULL, cmdline_w, NULL, NULL,
                           sp->inherit_stdio ? FALSE : TRUE, cflags, env_blk,
                           cwd_w, &si, &pi);
  DWORD win_err = ok ? 0 : GetLastError();
  mylang_free(cmdline.data);
  mylang_free(cmdline_w);
  mylang_free(env_blk);
  mylang_free(cwd_w);

  if (in_r) CloseHandle(in_r);
  if (out_w) CloseHandle(out_w);
  if (err_w) CloseHandle(err_w);

  if (!ok) {
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    if (err_r) CloseHandle(err_r);
    snprintf(g_proc_err, sizeof(g_proc_err),
             "failed to spawn '%s' (win32 error %lu)", sp->program,
             (unsigned long)win_err);
    return NULL;
  }

  CloseHandle(pi.hThread);
  MylangChild* ch = (MylangChild*)mylang_calloc(1, sizeof(*ch));
  if (!ch) exit(1);
  ch->hProcess = pi.hProcess;
  ch->hStdinW = in_w;
  ch->hStdoutR = out_r;
  ch->hStderrR = err_r;
  ch->pid = pi.dwProcessId;
  return ch;
#else
  int in_pipe[2] = {-1, -1};
  int out_pipe[2] = {-1, -1};
  int err_pipe[2] = {-1, -1};
  int exec_pipe[2] = {-1, -1};

  if (pipe(exec_pipe) != 0 ||
      (!sp->inherit_stdio &&
       (pipe(in_pipe) != 0 || pipe(out_pipe) != 0 || pipe(err_pipe) != 0))) {
    for (int i = 0; i < 2; ++i) {
      if (in_pipe[i] >= 0) close(in_pipe[i]);
      if (out_pipe[i] >= 0) close(out_pipe[i]);
      if (err_pipe[i] >= 0) close(err_pipe[i]);
      if (exec_pipe[i] >= 0) close(exec_pipe[i]);
    }
    proc_set_err("pipe() failed");
    return NULL;
  }
  fcntl(exec_pipe[1], F_SETFD, FD_CLOEXEC);

  pid_t pid = fork();
  if (pid < 0) {
    for (int i = 0; i < 2; ++i) {
      if (in_pipe[i] >= 0) close(in_pipe[i]);
      if (out_pipe[i] >= 0) close(out_pipe[i]);
      if (err_pipe[i] >= 0) close(err_pipe[i]);
      close(exec_pipe[i]);
    }
    proc_set_err("fork() failed");
    return NULL;
  }

  if (pid == 0) {
    if (!sp->inherit_stdio) {
      dup2(in_pipe[0], STDIN_FILENO);
      dup2(out_pipe[1], STDOUT_FILENO);
      dup2(err_pipe[1], STDERR_FILENO);
      close(in_pipe[0]);
      close(in_pipe[1]);
      close(out_pipe[0]);
      close(out_pipe[1]);
      close(err_pipe[0]);
      close(err_pipe[1]);
    }
    close(exec_pipe[0]);

    if (sp->cwd[0] && chdir(sp->cwd) != 0) {
      int e = errno;
      ssize_t unused = write(exec_pipe[1], &e, sizeof(e));
      (void)unused;
      _exit(127);
    }
    if (sp->env_clear && environ) {
      environ[0] = NULL;
    }
    for (int32_t i = 0; i < sp->env_removes.len; ++i) {
      unsetenv(sp->env_removes.items[i]);
    }
    for (int32_t i = 0; i < sp->env_keys.len; ++i) {
      setenv(sp->env_keys.items[i], sp->env_vals.items[i], 1);
    }

    char** argv = (char**)calloc((size_t)sp->args.len + 2, sizeof(char*));
    if (!argv) _exit(127);
    argv[0] = sp->program;
    for (int32_t i = 0; i < sp->args.len; ++i) argv[i + 1] = sp->args.items[i];
    argv[sp->args.len + 1] = NULL;

    execvp(sp->program, argv);
    int e = errno;
    ssize_t unused = write(exec_pipe[1], &e, sizeof(e));
    (void)unused;
    _exit(127);
  }

  if (!sp->inherit_stdio) {
    close(in_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[1]);
  }
  close(exec_pipe[1]);

  int child_errno = 0;
  ssize_t er = read(exec_pipe[0], &child_errno, sizeof(child_errno));
  close(exec_pipe[0]);
  if (er > 0) {
    int st = 0;
    waitpid(pid, &st, 0);
    if (!sp->inherit_stdio) {
      close(in_pipe[1]);
      close(out_pipe[0]);
      close(err_pipe[0]);
    }
    snprintf(g_proc_err, sizeof(g_proc_err), "failed to exec '%s': %s",
             sp->program, strerror(child_errno));
    return NULL;
  }

  MylangChild* ch = (MylangChild*)mylang_calloc(1, sizeof(*ch));
  if (!ch) exit(1);
  ch->pid = pid;
  ch->fdStdinW = in_pipe[1];
  ch->fdStdoutR = out_pipe[0];
  ch->fdStderrR = err_pipe[0];
  return ch;
#endif
}

int32_t mylang_proc_child_pid(void* cp) {
  return cp ? (int32_t)((MylangChild*)cp)->pid : -1;
}

int32_t mylang_proc_write_stdin(void* cp, const char* data) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch || !data) return 0;
  size_t len = strlen(data);
  if (len == 0) return 1;
#ifdef _WIN32
  if (ch->hStdinW == NULL || ch->hStdinW == INVALID_HANDLE_VALUE) return 0;
  size_t off = 0;
  while (off < len) {
    DWORD written = 0;
    if (!WriteFile(ch->hStdinW, data + off, (DWORD)(len - off), &written,
                   NULL)) {
      return 0;
    }
    off += (size_t)written;
  }
  return 1;
#else
  if (ch->fdStdinW < 0) return 0;
  size_t off = 0;
  while (off < len) {
    ssize_t w = write(ch->fdStdinW, data + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      return 0;
    }
    off += (size_t)w;
  }
  return 1;
#endif
}

void mylang_proc_close_stdin(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return;
#ifdef _WIN32
  if (ch->hStdinW && ch->hStdinW != INVALID_HANDLE_VALUE) {
    CloseHandle(ch->hStdinW);
    ch->hStdinW = NULL;
  }
#else
  if (ch->fdStdinW >= 0) {
    close(ch->fdStdinW);
    ch->fdStdinW = -1;
  }
#endif
}

static char* proc_read_pipe_all(
#ifdef _WIN32
    HANDLE h
#else
    int fd
#endif
) {
  ProcBuf b = {NULL, 0, 0};
  pb_push(&b, '\0');
  b.len = 0;
  char tmp[4096];
#ifdef _WIN32
  if (!h || h == INVALID_HANDLE_VALUE) return b.data;
  for (;;) {
    DWORD got = 0;
    if (!ReadFile(h, tmp, sizeof(tmp), &got, NULL) || got == 0) break;
    pb_append(&b, tmp, (size_t)got);
  }
#else
  if (fd < 0) return b.data;
  for (;;) {
    ssize_t got = read(fd, tmp, sizeof(tmp));
    if (got < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (got == 0) break;
    pb_append(&b, tmp, (size_t)got);
  }
#endif
  return b.data;
}

char* mylang_proc_read_stdout(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  char* out = proc_read_pipe_all(ch->hStdoutR);
  if (ch->hStdoutR) {
    CloseHandle(ch->hStdoutR);
    ch->hStdoutR = NULL;
  }
  return out;
#else
  char* out = proc_read_pipe_all(ch->fdStdoutR);
  if (ch->fdStdoutR >= 0) {
    close(ch->fdStdoutR);
    ch->fdStdoutR = -1;
  }
  return out;
#endif
}

char* mylang_proc_read_stderr(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  char* out = proc_read_pipe_all(ch->hStderrR);
  if (ch->hStderrR) {
    CloseHandle(ch->hStderrR);
    ch->hStderrR = NULL;
  }
  return out;
#else
  char* out = proc_read_pipe_all(ch->fdStderrR);
  if (ch->fdStderrR >= 0) {
    close(ch->fdStderrR);
    ch->fdStderrR = -1;
  }
  return out;
#endif
}

static char* proc_read_pipe_line(
#ifdef _WIN32
    HANDLE* hp
#else
    int* fdp
#endif
) {
  ProcBuf b = {NULL, 0, 0};
  pb_push(&b, '\0');
  b.len = 0;
#ifdef _WIN32
  if (!hp || !*hp || *hp == INVALID_HANDLE_VALUE) return b.data;
  for (;;) {
    char c = 0;
    DWORD got = 0;
    if (!ReadFile(*hp, &c, 1, &got, NULL) || got == 0) {
      CloseHandle(*hp);
      *hp = NULL;
      break;
    }
    if (c == '\n') break;
    pb_push(&b, c);
  }
#else
  if (!fdp || *fdp < 0) return b.data;
  for (;;) {
    char c = 0;
    ssize_t got = read(*fdp, &c, 1);
    if (got < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (got == 0) {
      close(*fdp);
      *fdp = -1;
      break;
    }
    if (c == '\n') break;
    pb_push(&b, c);
  }
#endif
  if (b.len > 0 && b.data[b.len - 1] == '\r') {
    b.len--;
    b.data[b.len] = '\0';
  }
  return b.data;
}

static char* proc_try_read_pipe(
#ifdef _WIN32
    HANDLE* hp
#else
    int* fdp
#endif
) {
  ProcBuf b = {NULL, 0, 0};
  pb_push(&b, '\0');
  b.len = 0;
  char tmp[4096];
#ifdef _WIN32
  if (!hp || !*hp || *hp == INVALID_HANDLE_VALUE) return b.data;
  for (;;) {
    DWORD avail = 0;
    if (!PeekNamedPipe(*hp, NULL, 0, NULL, &avail, NULL)) {
      CloseHandle(*hp);
      *hp = NULL;
      break;
    }
    if (avail == 0) break;
    DWORD to_read = avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp);
    DWORD got = 0;
    if (!ReadFile(*hp, tmp, to_read, &got, NULL) || got == 0) break;
    pb_append(&b, tmp, (size_t)got);
  }
#else
  if (!fdp || *fdp < 0) return b.data;
  for (;;) {
    struct pollfd pfd;
    pfd.fd = *fdp;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int pr = poll(&pfd, 1, 0);
    if (pr <= 0) break;
    if (pfd.revents & (POLLIN | POLLHUP | POLLERR)) {
      ssize_t got = read(*fdp, tmp, sizeof(tmp));
      if (got > 0) {
        pb_append(&b, tmp, (size_t)got);
      } else if (got == 0) {
        close(*fdp);
        *fdp = -1;
        break;
      } else if (errno != EINTR) {
        break;
      }
    } else {
      break;
    }
  }
#endif
  return b.data;
}

char* mylang_proc_read_stdout_line(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  return proc_read_pipe_line(&ch->hStdoutR);
#else
  return proc_read_pipe_line(&ch->fdStdoutR);
#endif
}

char* mylang_proc_read_stderr_line(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  return proc_read_pipe_line(&ch->hStderrR);
#else
  return proc_read_pipe_line(&ch->fdStderrR);
#endif
}

char* mylang_proc_try_read_stdout(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  return proc_try_read_pipe(&ch->hStdoutR);
#else
  return proc_try_read_pipe(&ch->fdStdoutR);
#endif
}

char* mylang_proc_try_read_stderr(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return proc_strdup("");
#ifdef _WIN32
  return proc_try_read_pipe(&ch->hStderrR);
#else
  return proc_try_read_pipe(&ch->fdStderrR);
#endif
}

int32_t mylang_proc_poll(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return -1;
  if (ch->exited) return ch->exit_code;
#ifdef _WIN32
  DWORD rc = WaitForSingleObject(ch->hProcess, 0);
  if (rc == WAIT_OBJECT_0) {
    DWORD code = 0;
    GetExitCodeProcess(ch->hProcess, &code);
    ch->exited = 1;
    ch->exit_code = (int32_t)code;
    return ch->exit_code;
  }
  return -1;
#else
  int st = 0;
  pid_t r = waitpid(ch->pid, &st, WNOHANG);
  if (r == ch->pid) {
    ch->exited = 1;
    if (WIFEXITED(st))
      ch->exit_code = (int32_t)WEXITSTATUS(st);
    else if (WIFSIGNALED(st))
      ch->exit_code = 128 + (int32_t)WTERMSIG(st);
    else
      ch->exit_code = -1;
    return ch->exit_code;
  }
  return -1;
#endif
}

int32_t mylang_proc_wait(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return -1;
  if (ch->exited) return ch->exit_code;
#ifdef _WIN32
  WaitForSingleObject(ch->hProcess, INFINITE);
  DWORD code = 0;
  GetExitCodeProcess(ch->hProcess, &code);
  ch->exited = 1;
  ch->exit_code = (int32_t)code;
  return ch->exit_code;
#else
  int st = 0;
  while (waitpid(ch->pid, &st, 0) < 0) {
    if (errno != EINTR) return -1;
  }
  ch->exited = 1;
  if (WIFEXITED(st))
    ch->exit_code = (int32_t)WEXITSTATUS(st);
  else if (WIFSIGNALED(st))
    ch->exit_code = 128 + (int32_t)WTERMSIG(st);
  else
    ch->exit_code = -1;
  return ch->exit_code;
#endif
}

static uint64_t proc_now_ms(void) {
#ifdef _WIN32
  return (uint64_t)GetTickCount64();
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

int32_t mylang_proc_wait_timeout(void* cp, int32_t ms) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return -1;
  if (ch->exited) return ch->exit_code;
  if (ms < 0) return mylang_proc_wait(cp);
#ifdef _WIN32
  DWORD rc = WaitForSingleObject(ch->hProcess, (DWORD)ms);
  if (rc == WAIT_OBJECT_0) {
    DWORD code = 0;
    GetExitCodeProcess(ch->hProcess, &code);
    ch->exited = 1;
    ch->exit_code = (int32_t)code;
    return ch->exit_code;
  }
  return -1;
#else
  uint64_t start = proc_now_ms();
  for (;;) {
    int32_t r = mylang_proc_poll(cp);
    if (ch->exited) return r;
    uint64_t elapsed = proc_now_ms() - start;
    if (elapsed >= (uint64_t)ms) return -1;
    uint64_t rem = (uint64_t)ms - elapsed;
    uint64_t sleep_ms = rem > 5 ? 5 : rem;
    struct timespec ts;
    ts.tv_sec = (time_t)(sleep_ms / 1000);
    ts.tv_nsec = (long)((sleep_ms % 1000) * 1000000ULL);
    nanosleep(&ts, NULL);
  }
#endif
}

int32_t mylang_proc_is_running(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return 0;
  if (ch->exited) return 0;
  (void)mylang_proc_poll(cp);
  return ch->exited ? 0 : 1;
}

int32_t mylang_proc_kill(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return 0;
  if (ch->exited) return 1;
#ifdef _WIN32
  return TerminateProcess(ch->hProcess, 1) ? 1 : 0;
#else
  return kill(ch->pid, SIGKILL) == 0 ? 1 : 0;
#endif
}

void mylang_proc_child_free(void* cp) {
  MylangChild* ch = (MylangChild*)cp;
  if (!ch) return;
  mylang_proc_close_stdin(ch);
#ifdef _WIN32
  if (ch->hStdoutR) CloseHandle(ch->hStdoutR);
  if (ch->hStderrR) CloseHandle(ch->hStderrR);
  if (ch->hProcess) CloseHandle(ch->hProcess);
#else
  if (ch->fdStdoutR >= 0) close(ch->fdStdoutR);
  if (ch->fdStderrR >= 0) close(ch->fdStderrR);
#endif
  mylang_free(ch);
}

/* ---- Run to completion capturing both stdout and stderr without deadlock ---- */

typedef struct {
  int32_t exit_code;
  char* out_str;
  char* err_str;
} MylangProcOutput;

void* mylang_proc_run_output(void* spec_ptr) {
  MylangProcSpec* sp = (MylangProcSpec*)spec_ptr;
  if (!sp) return NULL;
  sp->inherit_stdio = 0;
  MylangChild* ch = (MylangChild*)mylang_proc_spawn(sp);
  if (!ch) return NULL;

  uint64_t start_ms = sp->timeout_ms > 0 ? proc_now_ms() : 0;

  if (sp->stdin_data && sp->stdin_data[0]) {
    mylang_proc_write_stdin(ch, sp->stdin_data);
  }
  mylang_proc_close_stdin(ch);

  ProcBuf ob = {NULL, 0, 0};
  ProcBuf eb = {NULL, 0, 0};
  pb_push(&ob, '\0');
  ob.len = 0;
  pb_push(&eb, '\0');
  eb.len = 0;
  char tmp[4096];
  int timed_out = 0;

#ifdef _WIN32
  int out_open = (ch->hStdoutR != NULL);
  int err_open = (ch->hStderrR != NULL);
  while (out_open || err_open) {
    if (sp->timeout_ms > 0 &&
        (proc_now_ms() - start_ms) >= (uint64_t)sp->timeout_ms) {
      timed_out = 1;
      break;
    }
    int did_io = 0;
    if (out_open) {
      DWORD avail = 0;
      if (PeekNamedPipe(ch->hStdoutR, NULL, 0, NULL, &avail, NULL)) {
        if (avail > 0) {
          DWORD got = 0;
          if (ReadFile(ch->hStdoutR, tmp, sizeof(tmp), &got, NULL) && got > 0) {
            pb_append(&ob, tmp, (size_t)got);
            did_io = 1;
          }
        }
      } else {
        out_open = 0;
      }
    }
    if (err_open) {
      DWORD avail = 0;
      if (PeekNamedPipe(ch->hStderrR, NULL, 0, NULL, &avail, NULL)) {
        if (avail > 0) {
          DWORD got = 0;
          if (ReadFile(ch->hStderrR, tmp, sizeof(tmp), &got, NULL) && got > 0) {
            pb_append(&eb, tmp, (size_t)got);
            did_io = 1;
          }
        }
      } else {
        err_open = 0;
      }
    }
    if (!did_io) {
      DWORD w = WaitForSingleObject(ch->hProcess, 5);
      if (w == WAIT_OBJECT_0) {
        /* Drain any remaining bytes from both pipes */
        if (out_open) {
          DWORD got = 0;
          while (ReadFile(ch->hStdoutR, tmp, sizeof(tmp), &got, NULL) &&
                 got > 0) {
            pb_append(&ob, tmp, (size_t)got);
          }
          out_open = 0;
        }
        if (err_open) {
          DWORD got = 0;
          while (ReadFile(ch->hStderrR, tmp, sizeof(tmp), &got, NULL) &&
                 got > 0) {
            pb_append(&eb, tmp, (size_t)got);
          }
          err_open = 0;
        }
      }
    }
  }
#else
  int out_open = (ch->fdStdoutR >= 0);
  int err_open = (ch->fdStderrR >= 0);
  while (out_open || err_open) {
    int poll_ms = -1;
    if (sp->timeout_ms > 0) {
      uint64_t elapsed = proc_now_ms() - start_ms;
      if (elapsed >= (uint64_t)sp->timeout_ms) {
        timed_out = 1;
        break;
      }
      uint64_t rem = (uint64_t)sp->timeout_ms - elapsed;
      poll_ms = rem > 50 ? 50 : (int)rem;
    }
    struct pollfd pfds[2];
    int nfds = 0;
    int out_idx = -1, err_idx = -1;
    if (out_open) {
      out_idx = nfds;
      pfds[nfds].fd = ch->fdStdoutR;
      pfds[nfds].events = POLLIN;
      pfds[nfds].revents = 0;
      nfds++;
    }
    if (err_open) {
      err_idx = nfds;
      pfds[nfds].fd = ch->fdStderrR;
      pfds[nfds].events = POLLIN;
      pfds[nfds].revents = 0;
      nfds++;
    }
    int pr = poll(pfds, (nfds_t)nfds, poll_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) continue;
    if (out_idx >= 0 && (pfds[out_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
      ssize_t got = read(ch->fdStdoutR, tmp, sizeof(tmp));
      if (got > 0)
        pb_append(&ob, tmp, (size_t)got);
      else if (got == 0 || (got < 0 && errno != EINTR))
        out_open = 0;
    }
    if (err_idx >= 0 && (pfds[err_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
      ssize_t got = read(ch->fdStderrR, tmp, sizeof(tmp));
      if (got > 0)
        pb_append(&eb, tmp, (size_t)got);
      else if (got == 0 || (got < 0 && errno != EINTR))
        err_open = 0;
    }
  }
#endif

  if (timed_out) {
    mylang_proc_kill(ch);
    mylang_proc_wait(ch);
    mylang_proc_child_free(ch);
    mylang_free(ob.data);
    mylang_free(eb.data);
    snprintf(g_proc_err, sizeof(g_proc_err), "process timed out after %d ms",
             (int)sp->timeout_ms);
    return NULL;
  }

  int32_t code = mylang_proc_wait(ch);
  mylang_proc_child_free(ch);

  MylangProcOutput* out = (MylangProcOutput*)mylang_calloc(1, sizeof(*out));
  if (!out) exit(1);
  out->exit_code = code;
  out->out_str = ob.data;
  out->err_str = eb.data;
  return out;
}

int32_t mylang_proc_run_status(void* spec_ptr) {
  MylangProcSpec* sp = (MylangProcSpec*)spec_ptr;
  if (!sp) return -1;
  sp->inherit_stdio = 1;
  MylangChild* ch = (MylangChild*)mylang_proc_spawn(sp);
  if (!ch) return -1;
  int32_t code = -1;
  if (sp->timeout_ms > 0) {
    code = mylang_proc_wait_timeout(ch, sp->timeout_ms);
    if (!ch->exited) {
      mylang_proc_kill(ch);
      mylang_proc_wait(ch);
      mylang_proc_child_free(ch);
      snprintf(g_proc_err, sizeof(g_proc_err), "process timed out after %d ms",
               (int)sp->timeout_ms);
      return -1;
    }
  } else {
    code = mylang_proc_wait(ch);
  }
  mylang_proc_child_free(ch);
  return code;
}

char* mylang_proc_which(const char* program) {
  if (!program || !program[0]) return proc_strdup("");
#ifdef _WIN32
  wchar_t* wprog = proc_utf8_to_wide(program);
  const char* slash1 = strrchr(program, '/');
  const char* slash2 = strrchr(program, '\\');
  const char* base = slash1 > slash2 ? slash1 + 1 : (slash2 ? slash2 + 1 : program);
  int has_ext = (strchr(base, '.') != NULL);
  static const wchar_t* const exts[] = {L".exe", L".cmd", L".bat", L".com", NULL};
  wchar_t buf[MAX_PATH * 4];
  DWORD n = 0;
  if (has_ext) {
    n = SearchPathW(NULL, wprog, NULL, (DWORD)(sizeof(buf) / sizeof(buf[0])),
                    buf, NULL);
  } else {
    for (int i = 0; exts[i] && n == 0; ++i) {
      n = SearchPathW(NULL, wprog, exts[i],
                      (DWORD)(sizeof(buf) / sizeof(buf[0])), buf, NULL);
    }
    if (n == 0) {
      n = SearchPathW(NULL, wprog, NULL, (DWORD)(sizeof(buf) / sizeof(buf[0])),
                      buf, NULL);
    }
  }
  mylang_free(wprog);
  if (n > 0 && n < (DWORD)(sizeof(buf) / sizeof(buf[0]))) {
    return proc_wide_to_utf8(buf);
  }
  return proc_strdup("");
#else
  if (strchr(program, '/')) {
    struct stat st;
    if (stat(program, &st) == 0 && !S_ISDIR(st.st_mode) &&
        access(program, X_OK) == 0) {
      return proc_strdup(program);
    }
    return proc_strdup("");
  }
  const char* path_env = getenv("PATH");
  if (!path_env) return proc_strdup("");
  const char* p = path_env;
  while (*p) {
    const char* colon = strchr(p, ':');
    size_t dlen = colon ? (size_t)(colon - p) : strlen(p);
    ProcBuf cand = {NULL, 0, 0};
    if (dlen > 0) {
      pb_append(&cand, p, dlen);
      if (cand.data[cand.len - 1] != '/') pb_push(&cand, '/');
    }
    pb_append_cstr(&cand, program);
    struct stat st;
    if (cand.data && stat(cand.data, &st) == 0 && !S_ISDIR(st.st_mode) &&
        access(cand.data, X_OK) == 0) {
      return cand.data;
    }
    mylang_free(cand.data);
    if (!colon) break;
    p = colon + 1;
  }
  return proc_strdup("");
#endif
}

int32_t mylang_proc_out_code(void* op) {
  return op ? ((MylangProcOutput*)op)->exit_code : -1;
}
char* mylang_proc_out_stdout(void* op) {
  return proc_strdup(op ? ((MylangProcOutput*)op)->out_str : "");
}
char* mylang_proc_out_stderr(void* op) {
  return proc_strdup(op ? ((MylangProcOutput*)op)->err_str : "");
}
void mylang_proc_out_free(void* op) {
  MylangProcOutput* o = (MylangProcOutput*)op;
  if (!o) return;
  mylang_free(o->out_str);
  mylang_free(o->err_str);
  mylang_free(o);
}
