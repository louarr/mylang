/* Portable multithreading, synchronization, and channels for mylang
 * (included by mylang_rt.c). Uses Win32 SRWLOCK/CONDITION_VARIABLE/CreateThread
 * on Windows and pthreads on POSIX. */

#ifndef _WIN32
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#endif

/* ---- Thread handle ---- */

typedef void (*MylangClosureFn)(void* env);

typedef struct {
  MylangClosureFn fn;
  void* env;
  int32_t done;
  int32_t detached;
  int32_t joined;
#ifdef _WIN32
  HANDLE handle;
  SRWLOCK lock;
#else
  pthread_t tid;
  pthread_mutex_t lock;
#endif
} MylangThread;

static void mylang_thread_destroy(MylangThread* t) {
  if (!t) return;
#ifndef _WIN32
  pthread_mutex_destroy(&t->lock);
#endif
  free(t);
}

#ifdef _WIN32
static DWORD WINAPI mylang_thread_trampoline(LPVOID arg) {
  MylangThread* t = (MylangThread*)arg;
  if (t && t->fn) {
    t->fn(t->env);
  }
  if (t) {
    AcquireSRWLockExclusive(&t->lock);
    t->done = 1;
    int32_t should_free = t->detached;
    ReleaseSRWLockExclusive(&t->lock);
    if (should_free) {
      mylang_thread_destroy(t);
    }
  }
  return 0;
}
#else
static void* mylang_thread_trampoline(void* arg) {
  MylangThread* t = (MylangThread*)arg;
  if (t && t->fn) {
    t->fn(t->env);
  }
  if (t) {
    pthread_mutex_lock(&t->lock);
    t->done = 1;
    int32_t should_free = t->detached;
    pthread_mutex_unlock(&t->lock);
    if (should_free) {
      mylang_thread_destroy(t);
    }
  }
  return NULL;
}
#endif

void* mylang_thread_spawn(const void* closure_ptr) {
  if (!closure_ptr) return NULL;
  MylangClosureFn fn = NULL;
  void* env = NULL;
  const char* raw = (const char*)closure_ptr;
  memcpy(&fn, raw, sizeof(void*));
  memcpy(&env, raw + sizeof(void*), sizeof(void*));
  if (!fn) return NULL;

  MylangThread* t = (MylangThread*)calloc(1, sizeof(MylangThread));
  if (!t) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  t->fn = fn;
  t->env = env;
#ifdef _WIN32
  InitializeSRWLock(&t->lock);
  t->handle = CreateThread(NULL, 0, mylang_thread_trampoline, t, 0, NULL);
  if (!t->handle) {
    mylang_thread_destroy(t);
    return NULL;
  }
#else
  pthread_mutex_init(&t->lock, NULL);
  if (pthread_create(&t->tid, NULL, mylang_thread_trampoline, t) != 0) {
    mylang_thread_destroy(t);
    return NULL;
  }
#endif
  return (void*)t;
}

int32_t mylang_thread_join(void* tp) {
  MylangThread* t = (MylangThread*)tp;
  if (!t) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  if (t->joined || t->detached) {
    ReleaseSRWLockExclusive(&t->lock);
    return 0;
  }
  t->joined = 1;
  HANDLE h = t->handle;
  t->handle = NULL;
  ReleaseSRWLockExclusive(&t->lock);
  if (h) {
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
  }
#else
  pthread_mutex_lock(&t->lock);
  if (t->joined || t->detached) {
    pthread_mutex_unlock(&t->lock);
    return 0;
  }
  t->joined = 1;
  pthread_t tid = t->tid;
  pthread_mutex_unlock(&t->lock);
  pthread_join(tid, NULL);
#endif
  mylang_thread_destroy(t);
  return 1;
}

int32_t mylang_thread_detach(void* tp) {
  MylangThread* t = (MylangThread*)tp;
  if (!t) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  if (t->joined || t->detached) {
    ReleaseSRWLockExclusive(&t->lock);
    return 0;
  }
  t->detached = 1;
  int32_t already_done = t->done;
  HANDLE h = t->handle;
  t->handle = NULL;
  ReleaseSRWLockExclusive(&t->lock);
  if (h) CloseHandle(h);
  if (already_done) mylang_thread_destroy(t);
#else
  pthread_mutex_lock(&t->lock);
  if (t->joined || t->detached) {
    pthread_mutex_unlock(&t->lock);
    return 0;
  }
  t->detached = 1;
  int32_t already_done = t->done;
  pthread_t tid = t->tid;
  pthread_mutex_unlock(&t->lock);
  pthread_detach(tid);
  if (already_done) mylang_thread_destroy(t);
#endif
  return 1;
}

int32_t mylang_thread_is_done(void* tp) {
  MylangThread* t = (MylangThread*)tp;
  if (!t) return 1;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  int32_t d = t->done;
  ReleaseSRWLockExclusive(&t->lock);
  return d;
#else
  pthread_mutex_lock(&t->lock);
  int32_t d = t->done;
  pthread_mutex_unlock(&t->lock);
  return d;
#endif
}

void mylang_thread_sleep_ms(int32_t ms) {
  if (ms <= 0) return;
#ifdef _WIN32
  Sleep((DWORD)ms);
#else
  struct timespec ts;
  ts.tv_sec = (time_t)(ms / 1000);
  ts.tv_nsec = (long)(ms % 1000) * 1000000L;
  nanosleep(&ts, NULL);
#endif
}

void mylang_thread_yield(void) {
#ifdef _WIN32
  SwitchToThread();
#else
  sched_yield();
#endif
}

int64_t mylang_thread_current_id(void) {
#ifdef _WIN32
  return (int64_t)GetCurrentThreadId();
#else
  pthread_t self = pthread_self();
  uint64_t id = 0;
  size_t n = sizeof(self) < sizeof(id) ? sizeof(self) : sizeof(id);
  memcpy(&id, &self, n);
  return (int64_t)id;
#endif
}

int32_t mylang_thread_cpu_count(void) {
#ifdef _WIN32
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  return si.dwNumberOfProcessors > 0 ? (int32_t)si.dwNumberOfProcessors : 1;
#else
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  return n > 0 ? (int32_t)n : 1;
#endif
}

/* ---- Mutex ---- */

typedef struct {
#ifdef _WIN32
  SRWLOCK lock;
#else
  pthread_mutex_t lock;
#endif
} MylangMutex;

void* mylang_mutex_new(void) {
  MylangMutex* m = (MylangMutex*)calloc(1, sizeof(MylangMutex));
  if (!m) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
#ifdef _WIN32
  InitializeSRWLock(&m->lock);
#else
  pthread_mutex_init(&m->lock, NULL);
#endif
  return (void*)m;
}

void mylang_mutex_lock(void* mp) {
  MylangMutex* m = (MylangMutex*)mp;
  if (!m) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&m->lock);
#else
  pthread_mutex_lock(&m->lock);
#endif
}

int32_t mylang_mutex_try_lock(void* mp) {
  MylangMutex* m = (MylangMutex*)mp;
  if (!m) return 0;
#ifdef _WIN32
  return TryAcquireSRWLockExclusive(&m->lock) ? 1 : 0;
#else
  return pthread_mutex_trylock(&m->lock) == 0 ? 1 : 0;
#endif
}

void mylang_mutex_unlock(void* mp) {
  MylangMutex* m = (MylangMutex*)mp;
  if (!m) return;
#ifdef _WIN32
  ReleaseSRWLockExclusive(&m->lock);
#else
  pthread_mutex_unlock(&m->lock);
#endif
}

void mylang_mutex_free(void* mp) {
  MylangMutex* m = (MylangMutex*)mp;
  if (!m) return;
#ifndef _WIN32
  pthread_mutex_destroy(&m->lock);
#endif
  free(m);
}

/* ---- AtomicInt ---- */

typedef struct {
#ifdef _WIN32
  volatile LONG64 val;
#else
  int64_t val;
#endif
} MylangAtomicInt;

void* mylang_atomic_new(int64_t init) {
  MylangAtomicInt* a = (MylangAtomicInt*)calloc(1, sizeof(MylangAtomicInt));
  if (!a) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
#ifdef _WIN32
  a->val = (LONG64)init;
#else
  __atomic_store_n(&a->val, init, __ATOMIC_SEQ_CST);
#endif
  return (void*)a;
}

int64_t mylang_atomic_load(void* ap) {
  MylangAtomicInt* a = (MylangAtomicInt*)ap;
  if (!a) return 0;
#ifdef _WIN32
  return (int64_t)InterlockedOr64(&a->val, 0);
#else
  return __atomic_load_n(&a->val, __ATOMIC_SEQ_CST);
#endif
}

void mylang_atomic_store(void* ap, int64_t v) {
  MylangAtomicInt* a = (MylangAtomicInt*)ap;
  if (!a) return;
#ifdef _WIN32
  InterlockedExchange64(&a->val, (LONG64)v);
#else
  __atomic_store_n(&a->val, v, __ATOMIC_SEQ_CST);
#endif
}

int64_t mylang_atomic_add(void* ap, int64_t delta) {
  MylangAtomicInt* a = (MylangAtomicInt*)ap;
  if (!a) return 0;
#ifdef _WIN32
  return (int64_t)InterlockedExchangeAdd64(&a->val, (LONG64)delta);
#else
  return __atomic_fetch_add(&a->val, delta, __ATOMIC_SEQ_CST);
#endif
}

int64_t mylang_atomic_swap(void* ap, int64_t v) {
  MylangAtomicInt* a = (MylangAtomicInt*)ap;
  if (!a) return 0;
#ifdef _WIN32
  return (int64_t)InterlockedExchange64(&a->val, (LONG64)v);
#else
  return __atomic_exchange_n(&a->val, v, __ATOMIC_SEQ_CST);
#endif
}

int32_t mylang_atomic_cas(void* ap, int64_t expected, int64_t desired) {
  MylangAtomicInt* a = (MylangAtomicInt*)ap;
  if (!a) return 0;
#ifdef _WIN32
  return InterlockedCompareExchange64(&a->val, (LONG64)desired,
                                      (LONG64)expected) == (LONG64)expected
             ? 1
             : 0;
#else
  int64_t exp = expected;
  return __atomic_compare_exchange_n(&a->val, &exp, desired, 0,
                                     __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
             ? 1
             : 0;
#endif
}

void mylang_atomic_free(void* ap) {
  if (ap) free(ap);
}

/* ---- WaitGroup ---- */

typedef struct {
  int32_t count;
#ifdef _WIN32
  SRWLOCK lock;
  CONDITION_VARIABLE cv;
#else
  pthread_mutex_t lock;
  pthread_cond_t cv;
#endif
} MylangWaitGroup;

void* mylang_wg_new(void) {
  MylangWaitGroup* wg = (MylangWaitGroup*)calloc(1, sizeof(MylangWaitGroup));
  if (!wg) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
#ifdef _WIN32
  InitializeSRWLock(&wg->lock);
  InitializeConditionVariable(&wg->cv);
#else
  pthread_mutex_init(&wg->lock, NULL);
  pthread_cond_init(&wg->cv, NULL);
#endif
  return (void*)wg;
}

void mylang_wg_add(void* wp, int32_t delta) {
  MylangWaitGroup* wg = (MylangWaitGroup*)wp;
  if (!wg) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&wg->lock);
  wg->count += delta;
  if (wg->count < 0) wg->count = 0;
  if (wg->count == 0) WakeAllConditionVariable(&wg->cv);
  ReleaseSRWLockExclusive(&wg->lock);
#else
  pthread_mutex_lock(&wg->lock);
  wg->count += delta;
  if (wg->count < 0) wg->count = 0;
  if (wg->count == 0) pthread_cond_broadcast(&wg->cv);
  pthread_mutex_unlock(&wg->lock);
#endif
}

void mylang_wg_wait(void* wp) {
  MylangWaitGroup* wg = (MylangWaitGroup*)wp;
  if (!wg) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&wg->lock);
  while (wg->count > 0) {
    SleepConditionVariableSRW(&wg->cv, &wg->lock, INFINITE, 0);
  }
  ReleaseSRWLockExclusive(&wg->lock);
#else
  pthread_mutex_lock(&wg->lock);
  while (wg->count > 0) {
    pthread_cond_wait(&wg->cv, &wg->lock);
  }
  pthread_mutex_unlock(&wg->lock);
#endif
}

int32_t mylang_wg_count(void* wp) {
  MylangWaitGroup* wg = (MylangWaitGroup*)wp;
  if (!wg) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&wg->lock);
  int32_t c = wg->count;
  ReleaseSRWLockExclusive(&wg->lock);
  return c;
#else
  pthread_mutex_lock(&wg->lock);
  int32_t c = wg->count;
  pthread_mutex_unlock(&wg->lock);
  return c;
#endif
}

void mylang_wg_free(void* wp) {
  MylangWaitGroup* wg = (MylangWaitGroup*)wp;
  if (!wg) return;
#ifndef _WIN32
  pthread_cond_destroy(&wg->cv);
  pthread_mutex_destroy(&wg->lock);
#endif
  free(wg);
}

/* ---- Thread-safe MPMC Channel ---- */

typedef struct {
  int64_t ival;
  char* sval;
} MylangChanSlot;

typedef struct {
  MylangChanSlot* buf;
  int32_t cap;
  int32_t cap_limit; /* 0 = unbounded, >0 = bounded */
  int32_t head;
  int32_t tail;
  int32_t len;
  int32_t closed;
#ifdef _WIN32
  SRWLOCK lock;
  CONDITION_VARIABLE not_empty;
  CONDITION_VARIABLE not_full;
#else
  pthread_mutex_t lock;
  pthread_cond_t not_empty;
  pthread_cond_t not_full;
#endif
} MylangChannel;

static MYLANG_TLS int32_t g_mylang_chan_last_status = 0;

static char* mylang_chan_raw_strdup(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)malloc(n + 1);
  if (!out) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* mylang_chan_to_mylang_str(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static void mylang_chan_grow_locked(MylangChannel* ch) {
  int32_t ncap = ch->cap > 0 ? (int32_t)(((int64_t)ch->cap * 1618 + 999) / 1000)
                             : 16;
  if (ncap <= ch->cap) ncap = ch->cap + 16;
  MylangChanSlot* nb = (MylangChanSlot*)calloc((size_t)ncap, sizeof(*nb));
  if (!nb) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  for (int32_t i = 0; i < ch->len; ++i) {
    nb[i] = ch->buf[(ch->head + i) % ch->cap];
  }
  free(ch->buf);
  ch->buf = nb;
  ch->cap = ncap;
  ch->head = 0;
  ch->tail = ch->len;
}

void* mylang_chan_new(int32_t capacity) {
  MylangChannel* ch = (MylangChannel*)calloc(1, sizeof(MylangChannel));
  if (!ch) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  if (capacity > 0) {
    ch->cap_limit = capacity;
    ch->cap = capacity;
    ch->buf = (MylangChanSlot*)calloc((size_t)capacity, sizeof(*ch->buf));
    if (!ch->buf) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
  }
#ifdef _WIN32
  InitializeSRWLock(&ch->lock);
  InitializeConditionVariable(&ch->not_empty);
  InitializeConditionVariable(&ch->not_full);
#else
  pthread_mutex_init(&ch->lock, NULL);
  pthread_cond_init(&ch->not_empty, NULL);
  pthread_cond_init(&ch->not_full, NULL);
#endif
  return (void*)ch;
}

static int32_t mylang_chan_send_impl(void* cp, const char* s, int64_t ival,
                                     int32_t is_str, int32_t block) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return 0;
  char* dup = is_str ? mylang_chan_raw_strdup(s) : NULL;

#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
    if (!block) {
      ReleaseSRWLockExclusive(&ch->lock);
      free(dup);
      return 0;
    }
    SleepConditionVariableSRW(&ch->not_full, &ch->lock, INFINITE, 0);
  }
  if (ch->closed) {
    ReleaseSRWLockExclusive(&ch->lock);
    free(dup);
    return 0;
  }
  if (ch->cap_limit == 0 && ch->len >= ch->cap) {
    mylang_chan_grow_locked(ch);
  }
  ch->buf[ch->tail].ival = ival;
  ch->buf[ch->tail].sval = dup;
  ch->tail = (ch->tail + 1) % ch->cap;
  ch->len += 1;
  WakeConditionVariable(&ch->not_empty);
  ReleaseSRWLockExclusive(&ch->lock);
#else
  pthread_mutex_lock(&ch->lock);
  while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
    if (!block) {
      pthread_mutex_unlock(&ch->lock);
      free(dup);
      return 0;
    }
    pthread_cond_wait(&ch->not_full, &ch->lock);
  }
  if (ch->closed) {
    pthread_mutex_unlock(&ch->lock);
    free(dup);
    return 0;
  }
  if (ch->cap_limit == 0 && ch->len >= ch->cap) {
    mylang_chan_grow_locked(ch);
  }
  ch->buf[ch->tail].ival = ival;
  ch->buf[ch->tail].sval = dup;
  ch->tail = (ch->tail + 1) % ch->cap;
  ch->len += 1;
  pthread_cond_signal(&ch->not_empty);
  pthread_mutex_unlock(&ch->lock);
#endif
  return 1;
}

int32_t mylang_chan_send_str(void* cp, const char* s) {
  return mylang_chan_send_impl(cp, s, 0, 1, 1);
}

int32_t mylang_chan_try_send_str(void* cp, const char* s) {
  return mylang_chan_send_impl(cp, s, 0, 1, 0);
}

int32_t mylang_chan_send_int(void* cp, int64_t v) {
  return mylang_chan_send_impl(cp, NULL, v, 0, 1);
}

int32_t mylang_chan_try_send_int(void* cp, int64_t v) {
  return mylang_chan_send_impl(cp, NULL, v, 0, 0);
}

static int32_t mylang_chan_pop_impl(MylangChannel* ch, int32_t timeout_ms,
                                    MylangChanSlot* out_slot) {
  out_slot->ival = 0;
  out_slot->sval = NULL;
  if (!ch) return -1;

#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  if (timeout_ms < 0) {
    while (ch->len == 0 && !ch->closed) {
      SleepConditionVariableSRW(&ch->not_empty, &ch->lock, INFINITE, 0);
    }
  } else if (timeout_ms > 0 && ch->len == 0 && !ch->closed) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)timeout_ms;
    while (ch->len == 0 && !ch->closed) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&ch->not_empty, &ch->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
  }
  int32_t status = 0;
  if (ch->len > 0) {
    *out_slot = ch->buf[ch->head];
    ch->buf[ch->head].ival = 0;
    ch->buf[ch->head].sval = NULL;
    ch->head = (ch->head + 1) % ch->cap;
    ch->len -= 1;
    status = 1;
    if (ch->cap_limit > 0) WakeConditionVariable(&ch->not_full);
  } else if (ch->closed) {
    status = -1;
  } else {
    status = 0;
  }
  g_mylang_chan_last_status = status;
  ReleaseSRWLockExclusive(&ch->lock);
  return status;
#else
  pthread_mutex_lock(&ch->lock);
  if (timeout_ms < 0) {
    while (ch->len == 0 && !ch->closed) {
      pthread_cond_wait(&ch->not_empty, &ch->lock);
    }
  } else if (timeout_ms > 0 && ch->len == 0 && !ch->closed) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(timeout_ms / 1000);
    ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
      ts.tv_sec += 1;
      ts.tv_nsec -= 1000000000L;
    }
    while (ch->len == 0 && !ch->closed) {
      int rc = pthread_cond_timedwait(&ch->not_empty, &ch->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
  }
  int32_t status = 0;
  if (ch->len > 0) {
    *out_slot = ch->buf[ch->head];
    ch->buf[ch->head].ival = 0;
    ch->buf[ch->head].sval = NULL;
    ch->head = (ch->head + 1) % ch->cap;
    ch->len -= 1;
    status = 1;
    if (ch->cap_limit > 0) pthread_cond_signal(&ch->not_full);
  } else if (ch->closed) {
    status = -1;
  } else {
    status = 0;
  }
  g_mylang_chan_last_status = status;
  pthread_mutex_unlock(&ch->lock);
  return status;
#endif
}

char* mylang_chan_recv_str(void* cp, int32_t timeout_ms) {
  MylangChanSlot slot;
  int32_t st = mylang_chan_pop_impl((MylangChannel*)cp, timeout_ms, &slot);
  if (st != 1) return mylang_chan_to_mylang_str("");
  char* out = mylang_chan_to_mylang_str(slot.sval);
  free(slot.sval);
  return out;
}

int64_t mylang_chan_recv_int(void* cp, int32_t timeout_ms) {
  MylangChanSlot slot;
  int32_t st = mylang_chan_pop_impl((MylangChannel*)cp, timeout_ms, &slot);
  if (slot.sval) free(slot.sval);
  return st == 1 ? slot.ival : 0;
}

int32_t mylang_chan_last_status(void* cp) {
  (void)cp;
  return g_mylang_chan_last_status;
}

int32_t mylang_chan_len(void* cp) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  int32_t n = ch->len;
  ReleaseSRWLockExclusive(&ch->lock);
  return n;
#else
  pthread_mutex_lock(&ch->lock);
  int32_t n = ch->len;
  pthread_mutex_unlock(&ch->lock);
  return n;
#endif
}

int32_t mylang_chan_is_closed(void* cp) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return 1;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  int32_t c = ch->closed;
  ReleaseSRWLockExclusive(&ch->lock);
  return c;
#else
  pthread_mutex_lock(&ch->lock);
  int32_t c = ch->closed;
  pthread_mutex_unlock(&ch->lock);
  return c;
#endif
}

void mylang_chan_close(void* cp) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  ch->closed = 1;
  WakeAllConditionVariable(&ch->not_empty);
  WakeAllConditionVariable(&ch->not_full);
  ReleaseSRWLockExclusive(&ch->lock);
#else
  pthread_mutex_lock(&ch->lock);
  ch->closed = 1;
  pthread_cond_broadcast(&ch->not_empty);
  pthread_cond_broadcast(&ch->not_full);
  pthread_mutex_unlock(&ch->lock);
#endif
}

void mylang_chan_free(void* cp) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return;
  for (int32_t i = 0; i < ch->len; ++i) {
    int32_t idx = (ch->head + i) % ch->cap;
    free(ch->buf[idx].sval);
  }
  free(ch->buf);
#ifndef _WIN32
  pthread_cond_destroy(&ch->not_empty);
  pthread_cond_destroy(&ch->not_full);
  pthread_mutex_destroy(&ch->lock);
#endif
  free(ch);
}
