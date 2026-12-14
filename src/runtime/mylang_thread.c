/* Portable multithreading, synchronization, and channels for mylang
 * (included by mylang_rt.c). Uses Win32 SRWLOCK/CONDITION_VARIABLE/CreateThread
 * on Windows and pthreads on POSIX. */

#ifndef _WIN32
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

static void mylang_cond_init(pthread_cond_t* cv) {
#if defined(CLOCK_MONOTONIC) && !defined(__APPLE__)
  pthread_condattr_t attr;
  pthread_condattr_init(&attr);
  pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
  pthread_cond_init(cv, &attr);
  pthread_condattr_destroy(&attr);
#else
  pthread_cond_init(cv, NULL);
#endif
}

static void mylang_cond_deadline(struct timespec* ts, int32_t timeout_ms) {
#if defined(CLOCK_MONOTONIC) && !defined(__APPLE__)
  clock_gettime(CLOCK_MONOTONIC, ts);
#else
  clock_gettime(CLOCK_REALTIME, ts);
#endif
  ts->tv_sec += (time_t)(timeout_ms / 1000);
  ts->tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
  if (ts->tv_nsec >= 1000000000L) {
    ts->tv_sec += 1;
    ts->tv_nsec -= 1000000000L;
  }
}
#endif

/* ---- Thread handle (generation-tagged slot table prevents UAF after join/detach) ---- */

typedef void (*MylangClosureFn)(void* env);

typedef struct {
  MylangClosureFn fn;
  void* env;
  int64_t thread_id;
  int32_t done;
  int32_t detached;
  int32_t joined;
  int32_t refs;
#ifdef _WIN32
  HANDLE handle;
  SRWLOCK lock;
  CONDITION_VARIABLE done_cv;
#else
  pthread_t tid;
  pthread_mutex_t lock;
  pthread_cond_t done_cv;
#endif
} MylangThread;

typedef struct {
  MylangThread* ptr;
  uint32_t gen;
  int32_t next_free;
} MylangThreadSlot;

static MylangThreadSlot* g_thread_slots = NULL;
static int32_t g_thread_slots_cap = 0;
static int32_t g_thread_slots_len = 0;
static int32_t g_thread_free_head = -1;
#ifdef _WIN32
static SRWLOCK g_thread_reg_lock = SRWLOCK_INIT;
#else
static pthread_mutex_t g_thread_reg_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

static void mylang_thread_destroy(MylangThread* t) {
  if (!t) return;
#ifdef _WIN32
  if (t->handle) {
    CloseHandle(t->handle);
    t->handle = NULL;
  }
#else
  pthread_cond_destroy(&t->done_cv);
  pthread_mutex_destroy(&t->lock);
#endif
  free(t);
}

static void mylang_thread_unref(MylangThread* t) {
  if (!t) return;
  int32_t rem = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  t->refs -= 1;
  rem = t->refs;
  ReleaseSRWLockExclusive(&t->lock);
#else
  pthread_mutex_lock(&t->lock);
  t->refs -= 1;
  rem = t->refs;
  pthread_mutex_unlock(&t->lock);
#endif
  if (rem <= 0) {
    mylang_thread_destroy(t);
  }
}

static void* mylang_thread_reg_alloc(MylangThread* t) {
#ifdef _WIN32
  AcquireSRWLockExclusive(&g_thread_reg_lock);
#else
  pthread_mutex_lock(&g_thread_reg_lock);
#endif
  int32_t idx = -1;
  if (g_thread_free_head >= 0) {
    idx = g_thread_free_head;
    g_thread_free_head = g_thread_slots[idx].next_free;
  } else {
    if (g_thread_slots_len >= g_thread_slots_cap) {
      int32_t ncap = g_thread_slots_cap > 0
                         ? (int32_t)(((int64_t)g_thread_slots_cap * 1618 + 999) / 1000)
                         : 16;
      if (ncap <= g_thread_slots_cap) ncap = g_thread_slots_cap + 16;
      MylangThreadSlot* ns = (MylangThreadSlot*)realloc(
          g_thread_slots, (size_t)ncap * sizeof(*ns));
      if (!ns) {
        fprintf(stderr, "out of memory\n");
        exit(1);
      }
      g_thread_slots = ns;
      g_thread_slots_cap = ncap;
    }
    idx = g_thread_slots_len++;
    g_thread_slots[idx].gen = 1;
  }
  g_thread_slots[idx].ptr = t;
  g_thread_slots[idx].next_free = -1;
  uint32_t gen = g_thread_slots[idx].gen;
#ifdef _WIN32
  ReleaseSRWLockExclusive(&g_thread_reg_lock);
#else
  pthread_mutex_unlock(&g_thread_reg_lock);
#endif
  uintptr_t packed = (((uintptr_t)gen) << 20) | (uintptr_t)(idx + 1);
  return (void*)packed;
}

static MylangThread* mylang_thread_reg_acquire(void* handle, int32_t consume) {
  if (!handle) return NULL;
  uintptr_t packed = (uintptr_t)handle;
  int32_t idx = (int32_t)(packed & 0xFFFFFu) - 1;
  uint32_t gen = (uint32_t)(packed >> 20);
  MylangThread* t = NULL;
#ifdef _WIN32
  AcquireSRWLockExclusive(&g_thread_reg_lock);
#else
  pthread_mutex_lock(&g_thread_reg_lock);
#endif
  if (idx >= 0 && idx < g_thread_slots_len && g_thread_slots[idx].gen == gen &&
      g_thread_slots[idx].ptr != NULL) {
    t = g_thread_slots[idx].ptr;
    if (consume) {
      g_thread_slots[idx].ptr = NULL;
      g_thread_slots[idx].gen += 1;
      if (g_thread_slots[idx].gen == 0) g_thread_slots[idx].gen = 1;
      g_thread_slots[idx].next_free = g_thread_free_head;
      g_thread_free_head = idx;
    } else {
#ifdef _WIN32
      AcquireSRWLockExclusive(&t->lock);
      t->refs += 1;
      ReleaseSRWLockExclusive(&t->lock);
#else
      pthread_mutex_lock(&t->lock);
      t->refs += 1;
      pthread_mutex_unlock(&t->lock);
#endif
    }
  }
#ifdef _WIN32
  ReleaseSRWLockExclusive(&g_thread_reg_lock);
#else
  pthread_mutex_unlock(&g_thread_reg_lock);
#endif
  return t;
}

int64_t mylang_thread_current_id(void);

#ifdef _WIN32
static DWORD WINAPI mylang_thread_trampoline(LPVOID arg) {
  MylangThread* t = (MylangThread*)arg;
  if (t) {
    int64_t tid = mylang_thread_current_id();
    AcquireSRWLockExclusive(&t->lock);
    t->thread_id = tid;
    ReleaseSRWLockExclusive(&t->lock);
    if (t->fn) {
      t->fn(t->env);
    }
    AcquireSRWLockExclusive(&t->lock);
    t->done = 1;
    WakeAllConditionVariable(&t->done_cv);
    ReleaseSRWLockExclusive(&t->lock);
    mylang_thread_unref(t);
  }
  return 0;
}
#else
static void* mylang_thread_trampoline(void* arg) {
  MylangThread* t = (MylangThread*)arg;
  if (t) {
    int64_t tid = mylang_thread_current_id();
    pthread_mutex_lock(&t->lock);
    t->thread_id = tid;
    pthread_mutex_unlock(&t->lock);
    if (t->fn) {
      t->fn(t->env);
    }
    pthread_mutex_lock(&t->lock);
    t->done = 1;
    pthread_cond_broadcast(&t->done_cv);
    pthread_mutex_unlock(&t->lock);
    mylang_thread_unref(t);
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
  t->refs = 2; /* 1 for trampoline, 1 for registry slot */
#ifdef _WIN32
  InitializeSRWLock(&t->lock);
  InitializeConditionVariable(&t->done_cv);
  DWORD dw_tid = 0;
  t->handle = CreateThread(NULL, 0, mylang_thread_trampoline, t, 0, &dw_tid);
  if (!t->handle) {
    mylang_thread_destroy(t);
    return NULL;
  }
  AcquireSRWLockExclusive(&t->lock);
  if (t->thread_id == 0) t->thread_id = (int64_t)dw_tid;
  ReleaseSRWLockExclusive(&t->lock);
#else
  pthread_mutex_init(&t->lock, NULL);
  mylang_cond_init(&t->done_cv);
  pthread_t pt;
  if (pthread_create(&pt, NULL, mylang_thread_trampoline, t) != 0) {
    mylang_thread_destroy(t);
    return NULL;
  }
  uint64_t pt_id = 0;
  size_t pt_n = sizeof(pt) < sizeof(pt_id) ? sizeof(pt) : sizeof(pt_id);
  memcpy(&pt_id, &pt, pt_n);
  pthread_mutex_lock(&t->lock);
  t->tid = pt;
  if (t->thread_id == 0) t->thread_id = (int64_t)pt_id;
  pthread_mutex_unlock(&t->lock);
#endif
  return mylang_thread_reg_alloc(t);
}

int32_t mylang_thread_join(void* tp) {
  MylangThread* t = mylang_thread_reg_acquire(tp, 1);
  if (!t) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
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
  t->joined = 1;
  pthread_t tid = t->tid;
  pthread_mutex_unlock(&t->lock);
  pthread_join(tid, NULL);
#endif
  mylang_thread_unref(t);
  return 1;
}

int32_t mylang_thread_join_timeout(void* tp, int32_t ms) {
  if (ms < 0) return mylang_thread_join(tp);
  MylangThread* t = mylang_thread_reg_acquire(tp, 0);
  if (!t) return 0;
  int32_t finished = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  if (t->done) {
    finished = 1;
  } else if (ms > 0) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)ms;
    while (!t->done) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&t->done_cv, &t->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
    finished = t->done ? 1 : 0;
  }
  ReleaseSRWLockExclusive(&t->lock);
#else
  pthread_mutex_lock(&t->lock);
  if (t->done) {
    finished = 1;
  } else if (ms > 0) {
    struct timespec ts;
    mylang_cond_deadline(&ts, ms);
    while (!t->done) {
      int rc = pthread_cond_timedwait(&t->done_cv, &t->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
    finished = t->done ? 1 : 0;
  }
  pthread_mutex_unlock(&t->lock);
#endif
  mylang_thread_unref(t);
  if (!finished) return 0;
  return mylang_thread_join(tp);
}

int32_t mylang_thread_detach(void* tp) {
  MylangThread* t = mylang_thread_reg_acquire(tp, 1);
  if (!t) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  t->detached = 1;
  HANDLE h = t->handle;
  t->handle = NULL;
  ReleaseSRWLockExclusive(&t->lock);
  if (h) CloseHandle(h);
#else
  pthread_mutex_lock(&t->lock);
  t->detached = 1;
  pthread_t tid = t->tid;
  pthread_mutex_unlock(&t->lock);
  pthread_detach(tid);
#endif
  mylang_thread_unref(t);
  return 1;
}

int32_t mylang_thread_is_done(void* tp) {
  MylangThread* t = mylang_thread_reg_acquire(tp, 0);
  if (!t) return 1;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  int32_t d = t->done;
  ReleaseSRWLockExclusive(&t->lock);
#else
  pthread_mutex_lock(&t->lock);
  int32_t d = t->done;
  pthread_mutex_unlock(&t->lock);
#endif
  mylang_thread_unref(t);
  return d;
}

int64_t mylang_thread_id(void* tp) {
  MylangThread* t = mylang_thread_reg_acquire(tp, 0);
  if (!t) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&t->lock);
  int64_t id = t->thread_id;
  ReleaseSRWLockExclusive(&t->lock);
#else
  pthread_mutex_lock(&t->lock);
  int64_t id = t->thread_id;
  pthread_mutex_unlock(&t->lock);
#endif
  mylang_thread_unref(t);
  return id;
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
  mylang_cond_init(&wg->cv);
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

int32_t mylang_wg_wait_timeout(void* wp, int32_t ms) {
  MylangWaitGroup* wg = (MylangWaitGroup*)wp;
  if (!wg) return 1;
  if (ms < 0) {
    mylang_wg_wait(wp);
    return 1;
  }
  int32_t done = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&wg->lock);
  if (wg->count == 0) {
    done = 1;
  } else if (ms > 0) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)ms;
    while (wg->count > 0) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&wg->cv, &wg->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
    done = (wg->count == 0) ? 1 : 0;
  }
  ReleaseSRWLockExclusive(&wg->lock);
#else
  pthread_mutex_lock(&wg->lock);
  if (wg->count == 0) {
    done = 1;
  } else if (ms > 0) {
    struct timespec ts;
    mylang_cond_deadline(&ts, ms);
    while (wg->count > 0) {
      int rc = pthread_cond_timedwait(&wg->cv, &wg->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
    done = (wg->count == 0) ? 1 : 0;
  }
  pthread_mutex_unlock(&wg->lock);
#endif
  return done;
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

/* ---- RwLock ---- */

typedef struct {
#ifdef _WIN32
  SRWLOCK lock;
#else
  pthread_rwlock_t lock;
#endif
} MylangRwLock;

void* mylang_rwlock_new(void) {
  MylangRwLock* rw = (MylangRwLock*)calloc(1, sizeof(MylangRwLock));
  if (!rw) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
#ifdef _WIN32
  InitializeSRWLock(&rw->lock);
#else
  pthread_rwlock_init(&rw->lock, NULL);
#endif
  return (void*)rw;
}

void mylang_rwlock_read_lock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return;
#ifdef _WIN32
  AcquireSRWLockShared(&rw->lock);
#else
  pthread_rwlock_rdlock(&rw->lock);
#endif
}

int32_t mylang_rwlock_try_read_lock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return 0;
#ifdef _WIN32
  return TryAcquireSRWLockShared(&rw->lock) ? 1 : 0;
#else
  return pthread_rwlock_tryrdlock(&rw->lock) == 0 ? 1 : 0;
#endif
}

void mylang_rwlock_read_unlock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return;
#ifdef _WIN32
  ReleaseSRWLockShared(&rw->lock);
#else
  pthread_rwlock_unlock(&rw->lock);
#endif
}

void mylang_rwlock_write_lock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&rw->lock);
#else
  pthread_rwlock_wrlock(&rw->lock);
#endif
}

int32_t mylang_rwlock_try_write_lock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return 0;
#ifdef _WIN32
  return TryAcquireSRWLockExclusive(&rw->lock) ? 1 : 0;
#else
  return pthread_rwlock_trywrlock(&rw->lock) == 0 ? 1 : 0;
#endif
}

void mylang_rwlock_write_unlock(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return;
#ifdef _WIN32
  ReleaseSRWLockExclusive(&rw->lock);
#else
  pthread_rwlock_unlock(&rw->lock);
#endif
}

void mylang_rwlock_free(void* rp) {
  MylangRwLock* rw = (MylangRwLock*)rp;
  if (!rw) return;
#ifndef _WIN32
  pthread_rwlock_destroy(&rw->lock);
#endif
  free(rw);
}

/* ---- Manual-reset Event ---- */

typedef struct {
  int32_t signaled;
#ifdef _WIN32
  SRWLOCK lock;
  CONDITION_VARIABLE cv;
#else
  pthread_mutex_t lock;
  pthread_cond_t cv;
#endif
} MylangEvent;

void* mylang_event_new(int32_t initial) {
  MylangEvent* ev = (MylangEvent*)calloc(1, sizeof(MylangEvent));
  if (!ev) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  ev->signaled = initial ? 1 : 0;
#ifdef _WIN32
  InitializeSRWLock(&ev->lock);
  InitializeConditionVariable(&ev->cv);
#else
  pthread_mutex_init(&ev->lock, NULL);
  mylang_cond_init(&ev->cv);
#endif
  return (void*)ev;
}

void mylang_event_set(void* ep) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ev->lock);
  ev->signaled = 1;
  WakeAllConditionVariable(&ev->cv);
  ReleaseSRWLockExclusive(&ev->lock);
#else
  pthread_mutex_lock(&ev->lock);
  ev->signaled = 1;
  pthread_cond_broadcast(&ev->cv);
  pthread_mutex_unlock(&ev->lock);
#endif
}

void mylang_event_reset(void* ep) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ev->lock);
  ev->signaled = 0;
  ReleaseSRWLockExclusive(&ev->lock);
#else
  pthread_mutex_lock(&ev->lock);
  ev->signaled = 0;
  pthread_mutex_unlock(&ev->lock);
#endif
}

int32_t mylang_event_is_set(void* ep) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ev->lock);
  int32_t s = ev->signaled;
  ReleaseSRWLockExclusive(&ev->lock);
  return s;
#else
  pthread_mutex_lock(&ev->lock);
  int32_t s = ev->signaled;
  pthread_mutex_unlock(&ev->lock);
  return s;
#endif
}

void mylang_event_wait(void* ep) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ev->lock);
  while (!ev->signaled) {
    SleepConditionVariableSRW(&ev->cv, &ev->lock, INFINITE, 0);
  }
  ReleaseSRWLockExclusive(&ev->lock);
#else
  pthread_mutex_lock(&ev->lock);
  while (!ev->signaled) {
    pthread_cond_wait(&ev->cv, &ev->lock);
  }
  pthread_mutex_unlock(&ev->lock);
#endif
}

int32_t mylang_event_wait_timeout(void* ep, int32_t ms) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return 0;
  if (ms < 0) {
    mylang_event_wait(ep);
    return 1;
  }
  int32_t ok = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&ev->lock);
  if (ev->signaled) {
    ok = 1;
  } else if (ms > 0) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)ms;
    while (!ev->signaled) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&ev->cv, &ev->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
    ok = ev->signaled ? 1 : 0;
  }
  ReleaseSRWLockExclusive(&ev->lock);
#else
  pthread_mutex_lock(&ev->lock);
  if (ev->signaled) {
    ok = 1;
  } else if (ms > 0) {
    struct timespec ts;
    mylang_cond_deadline(&ts, ms);
    while (!ev->signaled) {
      int rc = pthread_cond_timedwait(&ev->cv, &ev->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
    ok = ev->signaled ? 1 : 0;
  }
  pthread_mutex_unlock(&ev->lock);
#endif
  return ok;
}

void mylang_event_free(void* ep) {
  MylangEvent* ev = (MylangEvent*)ep;
  if (!ev) return;
#ifndef _WIN32
  pthread_cond_destroy(&ev->cv);
  pthread_mutex_destroy(&ev->lock);
#endif
  free(ev);
}

/* ---- Counting Semaphore ---- */

typedef struct {
  int32_t permits;
#ifdef _WIN32
  SRWLOCK lock;
  CONDITION_VARIABLE cv;
#else
  pthread_mutex_t lock;
  pthread_cond_t cv;
#endif
} MylangSemaphore;

void* mylang_sem_new(int32_t permits) {
  MylangSemaphore* s = (MylangSemaphore*)calloc(1, sizeof(MylangSemaphore));
  if (!s) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  s->permits = permits > 0 ? permits : 0;
#ifdef _WIN32
  InitializeSRWLock(&s->lock);
  InitializeConditionVariable(&s->cv);
#else
  pthread_mutex_init(&s->lock, NULL);
  mylang_cond_init(&s->cv);
#endif
  return (void*)s;
}

void mylang_sem_acquire(void* sp) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&s->lock);
  while (s->permits <= 0) {
    SleepConditionVariableSRW(&s->cv, &s->lock, INFINITE, 0);
  }
  s->permits -= 1;
  ReleaseSRWLockExclusive(&s->lock);
#else
  pthread_mutex_lock(&s->lock);
  while (s->permits <= 0) {
    pthread_cond_wait(&s->cv, &s->lock);
  }
  s->permits -= 1;
  pthread_mutex_unlock(&s->lock);
#endif
}

int32_t mylang_sem_try_acquire(void* sp) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s) return 0;
  int32_t ok = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&s->lock);
  if (s->permits > 0) {
    s->permits -= 1;
    ok = 1;
  }
  ReleaseSRWLockExclusive(&s->lock);
#else
  pthread_mutex_lock(&s->lock);
  if (s->permits > 0) {
    s->permits -= 1;
    ok = 1;
  }
  pthread_mutex_unlock(&s->lock);
#endif
  return ok;
}

int32_t mylang_sem_acquire_timeout(void* sp, int32_t ms) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s) return 0;
  if (ms < 0) {
    mylang_sem_acquire(sp);
    return 1;
  }
  int32_t ok = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&s->lock);
  if (s->permits > 0) {
    s->permits -= 1;
    ok = 1;
  } else if (ms > 0) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)ms;
    while (s->permits <= 0) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&s->cv, &s->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
    if (s->permits > 0) {
      s->permits -= 1;
      ok = 1;
    }
  }
  ReleaseSRWLockExclusive(&s->lock);
#else
  pthread_mutex_lock(&s->lock);
  if (s->permits > 0) {
    s->permits -= 1;
    ok = 1;
  } else if (ms > 0) {
    struct timespec ts;
    mylang_cond_deadline(&ts, ms);
    while (s->permits <= 0) {
      int rc = pthread_cond_timedwait(&s->cv, &s->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
    if (s->permits > 0) {
      s->permits -= 1;
      ok = 1;
    }
  }
  pthread_mutex_unlock(&s->lock);
#endif
  return ok;
}

void mylang_sem_release(void* sp, int32_t count) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s || count <= 0) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&s->lock);
  s->permits += count;
  if (count == 1)
    WakeConditionVariable(&s->cv);
  else
    WakeAllConditionVariable(&s->cv);
  ReleaseSRWLockExclusive(&s->lock);
#else
  pthread_mutex_lock(&s->lock);
  s->permits += count;
  if (count == 1)
    pthread_cond_signal(&s->cv);
  else
    pthread_cond_broadcast(&s->cv);
  pthread_mutex_unlock(&s->lock);
#endif
}

int32_t mylang_sem_available(void* sp) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&s->lock);
  int32_t p = s->permits;
  ReleaseSRWLockExclusive(&s->lock);
  return p;
#else
  pthread_mutex_lock(&s->lock);
  int32_t p = s->permits;
  pthread_mutex_unlock(&s->lock);
  return p;
#endif
}

void mylang_sem_free(void* sp) {
  MylangSemaphore* s = (MylangSemaphore*)sp;
  if (!s) return;
#ifndef _WIN32
  pthread_cond_destroy(&s->cv);
  pthread_mutex_destroy(&s->lock);
#endif
  free(s);
}

/* ---- Once (thread-safe one-time initialization) ---- */

typedef struct {
  int32_t state; /* 0 = init, 1 = running, 2 = done */
#ifdef _WIN32
  SRWLOCK lock;
  CONDITION_VARIABLE cv;
#else
  pthread_mutex_t lock;
  pthread_cond_t cv;
#endif
} MylangOnce;

void* mylang_once_new(void) {
  MylangOnce* o = (MylangOnce*)calloc(1, sizeof(MylangOnce));
  if (!o) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
#ifdef _WIN32
  InitializeSRWLock(&o->lock);
  InitializeConditionVariable(&o->cv);
#else
  pthread_mutex_init(&o->lock, NULL);
  mylang_cond_init(&o->cv);
#endif
  return (void*)o;
}

int32_t mylang_once_call(void* op, const void* closure_ptr) {
  MylangOnce* o = (MylangOnce*)op;
  if (!o || !closure_ptr) return 0;
  MylangClosureFn fn = NULL;
  void* env = NULL;
  const char* raw = (const char*)closure_ptr;
  memcpy(&fn, raw, sizeof(void*));
  memcpy(&env, raw + sizeof(void*), sizeof(void*));
  if (!fn) return 0;

  int32_t should_run = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&o->lock);
  while (o->state == 1) {
    SleepConditionVariableSRW(&o->cv, &o->lock, INFINITE, 0);
  }
  if (o->state == 0) {
    o->state = 1;
    should_run = 1;
  }
  ReleaseSRWLockExclusive(&o->lock);
#else
  pthread_mutex_lock(&o->lock);
  while (o->state == 1) {
    pthread_cond_wait(&o->cv, &o->lock);
  }
  if (o->state == 0) {
    o->state = 1;
    should_run = 1;
  }
  pthread_mutex_unlock(&o->lock);
#endif
  if (!should_run) return 0;

  fn(env);

#ifdef _WIN32
  AcquireSRWLockExclusive(&o->lock);
  o->state = 2;
  WakeAllConditionVariable(&o->cv);
  ReleaseSRWLockExclusive(&o->lock);
#else
  pthread_mutex_lock(&o->lock);
  o->state = 2;
  pthread_cond_broadcast(&o->cv);
  pthread_mutex_unlock(&o->lock);
#endif
  return 1;
}

int32_t mylang_once_is_done(void* op) {
  MylangOnce* o = (MylangOnce*)op;
  if (!o) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&o->lock);
  int32_t d = (o->state == 2) ? 1 : 0;
  ReleaseSRWLockExclusive(&o->lock);
  return d;
#else
  pthread_mutex_lock(&o->lock);
  int32_t d = (o->state == 2) ? 1 : 0;
  pthread_mutex_unlock(&o->lock);
  return d;
#endif
}

void mylang_once_free(void* op) {
  MylangOnce* o = (MylangOnce*)op;
  if (!o) return;
#ifndef _WIN32
  pthread_cond_destroy(&o->cv);
  pthread_mutex_destroy(&o->lock);
#endif
  free(o);
}

/* ---- ThreadPool ---- */

typedef struct {
  MylangClosureFn fn;
  void* env;
} MylangPoolTask;

typedef struct {
  MylangPoolTask* queue;
  int32_t cap;
  int32_t head;
  int32_t tail;
  int32_t len;
  int32_t active;
  int32_t closed;
  int32_t joined;
  int32_t num_workers;
#ifdef _WIN32
  HANDLE* workers;
  SRWLOCK lock;
  CONDITION_VARIABLE has_work;
  CONDITION_VARIABLE idle_cv;
#else
  pthread_t* workers;
  pthread_mutex_t lock;
  pthread_cond_t has_work;
  pthread_cond_t idle_cv;
#endif
} MylangThreadPool;

static void mylang_pool_grow_locked(MylangThreadPool* p) {
  int32_t ncap = p->cap > 0 ? (int32_t)(((int64_t)p->cap * 1618 + 999) / 1000)
                            : 16;
  if (ncap <= p->cap) ncap = p->cap + 16;
  MylangPoolTask* nb = (MylangPoolTask*)calloc((size_t)ncap, sizeof(*nb));
  if (!nb) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  for (int32_t i = 0; i < p->len; ++i) {
    nb[i] = p->queue[(p->head + i) % p->cap];
  }
  free(p->queue);
  p->queue = nb;
  p->cap = ncap;
  p->head = 0;
  p->tail = p->len;
}

#ifdef _WIN32
static DWORD WINAPI mylang_pool_worker(LPVOID arg) {
  MylangThreadPool* p = (MylangThreadPool*)arg;
  for (;;) {
    AcquireSRWLockExclusive(&p->lock);
    while (p->len == 0 && !p->closed) {
      SleepConditionVariableSRW(&p->has_work, &p->lock, INFINITE, 0);
    }
    if (p->len == 0 && p->closed) {
      ReleaseSRWLockExclusive(&p->lock);
      break;
    }
    MylangPoolTask task = p->queue[p->head];
    p->head = (p->head + 1) % p->cap;
    p->len -= 1;
    p->active += 1;
    ReleaseSRWLockExclusive(&p->lock);

    if (task.fn) task.fn(task.env);

    AcquireSRWLockExclusive(&p->lock);
    p->active -= 1;
    if (p->len == 0 && p->active == 0) {
      WakeAllConditionVariable(&p->idle_cv);
    }
    ReleaseSRWLockExclusive(&p->lock);
  }
  return 0;
}
#else
static void* mylang_pool_worker(void* arg) {
  MylangThreadPool* p = (MylangThreadPool*)arg;
  for (;;) {
    pthread_mutex_lock(&p->lock);
    while (p->len == 0 && !p->closed) {
      pthread_cond_wait(&p->has_work, &p->lock);
    }
    if (p->len == 0 && p->closed) {
      pthread_mutex_unlock(&p->lock);
      break;
    }
    MylangPoolTask task = p->queue[p->head];
    p->head = (p->head + 1) % p->cap;
    p->len -= 1;
    p->active += 1;
    pthread_mutex_unlock(&p->lock);

    if (task.fn) task.fn(task.env);

    pthread_mutex_lock(&p->lock);
    p->active -= 1;
    if (p->len == 0 && p->active == 0) {
      pthread_cond_broadcast(&p->idle_cv);
    }
    pthread_mutex_unlock(&p->lock);
  }
  return NULL;
}
#endif

void* mylang_pool_new(int32_t workers) {
  if (workers <= 0) workers = mylang_thread_cpu_count();
  if (workers < 1) workers = 1;
  MylangThreadPool* p = (MylangThreadPool*)calloc(1, sizeof(MylangThreadPool));
  if (!p) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  p->num_workers = workers;
#ifdef _WIN32
  InitializeSRWLock(&p->lock);
  InitializeConditionVariable(&p->has_work);
  InitializeConditionVariable(&p->idle_cv);
  p->workers = (HANDLE*)calloc((size_t)workers, sizeof(HANDLE));
  if (!p->workers) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  for (int32_t i = 0; i < workers; ++i) {
    p->workers[i] = CreateThread(NULL, 0, mylang_pool_worker, p, 0, NULL);
  }
#else
  pthread_mutex_init(&p->lock, NULL);
  mylang_cond_init(&p->has_work);
  mylang_cond_init(&p->idle_cv);
  p->workers = (pthread_t*)calloc((size_t)workers, sizeof(pthread_t));
  if (!p->workers) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  for (int32_t i = 0; i < workers; ++i) {
    pthread_create(&p->workers[i], NULL, mylang_pool_worker, p);
  }
#endif
  return (void*)p;
}

int32_t mylang_pool_submit(void* pp, const void* closure_ptr) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p || !closure_ptr) return 0;
  MylangClosureFn fn = NULL;
  void* env = NULL;
  const char* raw = (const char*)closure_ptr;
  memcpy(&fn, raw, sizeof(void*));
  memcpy(&env, raw + sizeof(void*), sizeof(void*));
  if (!fn) return 0;

#ifdef _WIN32
  AcquireSRWLockExclusive(&p->lock);
  if (p->closed) {
    ReleaseSRWLockExclusive(&p->lock);
    return 0;
  }
  if (p->len >= p->cap) mylang_pool_grow_locked(p);
  p->queue[p->tail].fn = fn;
  p->queue[p->tail].env = env;
  p->tail = (p->tail + 1) % p->cap;
  p->len += 1;
  WakeConditionVariable(&p->has_work);
  ReleaseSRWLockExclusive(&p->lock);
#else
  pthread_mutex_lock(&p->lock);
  if (p->closed) {
    pthread_mutex_unlock(&p->lock);
    return 0;
  }
  if (p->len >= p->cap) mylang_pool_grow_locked(p);
  p->queue[p->tail].fn = fn;
  p->queue[p->tail].env = env;
  p->tail = (p->tail + 1) % p->cap;
  p->len += 1;
  pthread_cond_signal(&p->has_work);
  pthread_mutex_unlock(&p->lock);
#endif
  return 1;
}

void mylang_pool_wait(void* pp) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p) return;
#ifdef _WIN32
  AcquireSRWLockExclusive(&p->lock);
  while (p->len > 0 || p->active > 0) {
    SleepConditionVariableSRW(&p->idle_cv, &p->lock, INFINITE, 0);
  }
  ReleaseSRWLockExclusive(&p->lock);
#else
  pthread_mutex_lock(&p->lock);
  while (p->len > 0 || p->active > 0) {
    pthread_cond_wait(&p->idle_cv, &p->lock);
  }
  pthread_mutex_unlock(&p->lock);
#endif
}

int32_t mylang_pool_wait_timeout(void* pp, int32_t ms) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p) return 1;
  if (ms < 0) {
    mylang_pool_wait(pp);
    return 1;
  }
  int32_t idle = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&p->lock);
  if (p->len == 0 && p->active == 0) {
    idle = 1;
  } else if (ms > 0) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)ms;
    while (p->len > 0 || p->active > 0) {
      ULONGLONG now = GetTickCount64();
      if (now >= deadline) break;
      DWORD rem = (DWORD)(deadline - now);
      if (!SleepConditionVariableSRW(&p->idle_cv, &p->lock, rem, 0)) {
        if (GetLastError() == ERROR_TIMEOUT) break;
      }
    }
    idle = (p->len == 0 && p->active == 0) ? 1 : 0;
  }
  ReleaseSRWLockExclusive(&p->lock);
#else
  pthread_mutex_lock(&p->lock);
  if (p->len == 0 && p->active == 0) {
    idle = 1;
  } else if (ms > 0) {
    struct timespec ts;
    mylang_cond_deadline(&ts, ms);
    while (p->len > 0 || p->active > 0) {
      int rc = pthread_cond_timedwait(&p->idle_cv, &p->lock, &ts);
      if (rc == ETIMEDOUT) break;
    }
    idle = (p->len == 0 && p->active == 0) ? 1 : 0;
  }
  pthread_mutex_unlock(&p->lock);
#endif
  return idle;
}

int32_t mylang_pool_pending(void* pp) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p) return 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&p->lock);
  int32_t n = p->len + p->active;
  ReleaseSRWLockExclusive(&p->lock);
  return n;
#else
  pthread_mutex_lock(&p->lock);
  int32_t n = p->len + p->active;
  pthread_mutex_unlock(&p->lock);
  return n;
#endif
}

int32_t mylang_pool_workers(void* pp) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  return p ? p->num_workers : 0;
}

void mylang_pool_shutdown(void* pp) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p) return;
  int32_t need_join = 0;
#ifdef _WIN32
  AcquireSRWLockExclusive(&p->lock);
  p->closed = 1;
  if (!p->joined) {
    p->joined = 1;
    need_join = 1;
  }
  WakeAllConditionVariable(&p->has_work);
  ReleaseSRWLockExclusive(&p->lock);
  if (need_join && p->workers) {
    for (int32_t i = 0; i < p->num_workers; ++i) {
      if (p->workers[i]) {
        WaitForSingleObject(p->workers[i], INFINITE);
        CloseHandle(p->workers[i]);
        p->workers[i] = NULL;
      }
    }
  }
#else
  pthread_mutex_lock(&p->lock);
  p->closed = 1;
  if (!p->joined) {
    p->joined = 1;
    need_join = 1;
  }
  pthread_cond_broadcast(&p->has_work);
  pthread_mutex_unlock(&p->lock);
  if (need_join && p->workers) {
    for (int32_t i = 0; i < p->num_workers; ++i) {
      pthread_join(p->workers[i], NULL);
    }
  }
#endif
}

void mylang_pool_free(void* pp) {
  MylangThreadPool* p = (MylangThreadPool*)pp;
  if (!p) return;
  mylang_pool_shutdown(pp);
  free(p->workers);
  free(p->queue);
#ifndef _WIN32
  pthread_cond_destroy(&p->has_work);
  pthread_cond_destroy(&p->idle_cv);
  pthread_mutex_destroy(&p->lock);
#endif
  free(p);
}

/* ---- Thread-safe MPMC Channel ---- */

typedef struct {
  int64_t ival;
  char* sval;
  void* pval;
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
  mylang_cond_init(&ch->not_empty);
  mylang_cond_init(&ch->not_full);
#endif
  return (void*)ch;
}

static int32_t mylang_chan_send_impl(void* cp, const char* s, int64_t ival,
                                     void* pval, int32_t is_str,
                                     int32_t timeout_ms) {
  MylangChannel* ch = (MylangChannel*)cp;
  if (!ch) return 0;
  char* dup = is_str ? mylang_chan_raw_strdup(s) : NULL;

#ifdef _WIN32
  AcquireSRWLockExclusive(&ch->lock);
  if (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
    if (timeout_ms == 0) {
      ReleaseSRWLockExclusive(&ch->lock);
      free(dup);
      return 0;
    } else if (timeout_ms < 0) {
      while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
        SleepConditionVariableSRW(&ch->not_full, &ch->lock, INFINITE, 0);
      }
    } else {
      ULONGLONG deadline = GetTickCount64() + (ULONGLONG)timeout_ms;
      while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) break;
        DWORD rem = (DWORD)(deadline - now);
        if (!SleepConditionVariableSRW(&ch->not_full, &ch->lock, rem, 0)) {
          if (GetLastError() == ERROR_TIMEOUT) break;
        }
      }
      if (ch->cap_limit > 0 && ch->len >= ch->cap_limit) {
        ReleaseSRWLockExclusive(&ch->lock);
        free(dup);
        return 0;
      }
    }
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
  ch->buf[ch->tail].pval = pval;
  ch->tail = (ch->tail + 1) % ch->cap;
  ch->len += 1;
  WakeConditionVariable(&ch->not_empty);
  ReleaseSRWLockExclusive(&ch->lock);
#else
  pthread_mutex_lock(&ch->lock);
  if (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
    if (timeout_ms == 0) {
      pthread_mutex_unlock(&ch->lock);
      free(dup);
      return 0;
    } else if (timeout_ms < 0) {
      while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
        pthread_cond_wait(&ch->not_full, &ch->lock);
      }
    } else {
      struct timespec ts;
      mylang_cond_deadline(&ts, timeout_ms);
      while (ch->cap_limit > 0 && ch->len >= ch->cap_limit && !ch->closed) {
        int rc = pthread_cond_timedwait(&ch->not_full, &ch->lock, &ts);
        if (rc == ETIMEDOUT) break;
      }
      if (ch->cap_limit > 0 && ch->len >= ch->cap_limit) {
        pthread_mutex_unlock(&ch->lock);
        free(dup);
        return 0;
      }
    }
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
  ch->buf[ch->tail].pval = pval;
  ch->tail = (ch->tail + 1) % ch->cap;
  ch->len += 1;
  pthread_cond_signal(&ch->not_empty);
  pthread_mutex_unlock(&ch->lock);
#endif
  return 1;
}

int32_t mylang_chan_send_str(void* cp, const char* s) {
  return mylang_chan_send_impl(cp, s, 0, NULL, 1, -1);
}

int32_t mylang_chan_try_send_str(void* cp, const char* s) {
  return mylang_chan_send_impl(cp, s, 0, NULL, 1, 0);
}

int32_t mylang_chan_send_str_timeout(void* cp, const char* s, int32_t ms) {
  return mylang_chan_send_impl(cp, s, 0, NULL, 1, ms);
}

int32_t mylang_chan_send_int(void* cp, int64_t v) {
  return mylang_chan_send_impl(cp, NULL, v, NULL, 0, -1);
}

int32_t mylang_chan_try_send_int(void* cp, int64_t v) {
  return mylang_chan_send_impl(cp, NULL, v, NULL, 0, 0);
}

int32_t mylang_chan_send_int_timeout(void* cp, int64_t v, int32_t ms) {
  return mylang_chan_send_impl(cp, NULL, v, NULL, 0, ms);
}

int32_t mylang_chan_send_ptr(void* cp, void* p) {
  return mylang_chan_send_impl(cp, NULL, 0, p, 0, -1);
}

int32_t mylang_chan_try_send_ptr(void* cp, void* p) {
  return mylang_chan_send_impl(cp, NULL, 0, p, 0, 0);
}

int32_t mylang_chan_send_ptr_timeout(void* cp, void* p, int32_t ms) {
  return mylang_chan_send_impl(cp, NULL, 0, p, 0, ms);
}

static int32_t mylang_chan_pop_impl(MylangChannel* ch, int32_t timeout_ms,
                                    MylangChanSlot* out_slot) {
  out_slot->ival = 0;
  out_slot->sval = NULL;
  out_slot->pval = NULL;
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
    ch->buf[ch->head].pval = NULL;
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
    mylang_cond_deadline(&ts, timeout_ms);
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
    ch->buf[ch->head].pval = NULL;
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

void* mylang_chan_recv_ptr(void* cp, int32_t timeout_ms) {
  MylangChanSlot slot;
  int32_t st = mylang_chan_pop_impl((MylangChannel*)cp, timeout_ms, &slot);
  if (slot.sval) free(slot.sval);
  return st == 1 ? slot.pval : NULL;
}

int32_t mylang_chan_capacity(void* cp) {
  MylangChannel* ch = (MylangChannel*)cp;
  return ch ? ch->cap_limit : 0;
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
