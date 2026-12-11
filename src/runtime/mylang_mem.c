/* Scoped arena + tracked heap allocator for mylang (included by mylang_rt.c). */

#define MYLANG_HDR_HEAP  0x4D594C4845415031ULL /* "MYLHEAP1" */
#define MYLANG_HDR_ARENA 0x4D594C41524E4131ULL /* "MYLARNA1" */
#define MYLANG_ARENA_MAX_DEPTH 64
#define MYLANG_ARENA_INIT_CAP  ((size_t)65536)

typedef struct {
  uint64_t magic;
  uint64_t size;
} MylangAllocHdr;

typedef struct MylangArenaBlock {
  struct MylangArenaBlock* next;
  size_t cap;
  size_t used;
  size_t _pad; /* keeps payload 16-byte aligned */
} MylangArenaBlock;

typedef struct {
  MylangArenaBlock* head;
  MylangArenaBlock* cur;
  size_t total_used;
} MylangArena;

#if defined(_MSC_VER) && !defined(__clang__)
#define MYLANG_TLS __declspec(thread)
#else
#define MYLANG_TLS _Thread_local
#endif

static MYLANG_TLS MylangArena g_mylang_arenas[MYLANG_ARENA_MAX_DEPTH];
static MYLANG_TLS int32_t g_mylang_arena_depth = 0;

#ifdef _WIN32
static volatile LONG64 g_mylang_live_allocs = 0;
static volatile LONG64 g_mylang_live_bytes = 0;
static volatile LONG64 g_mylang_total_allocs = 0;
static int64_t mylang_mem_atomic_add64(volatile LONG64* p, int64_t d) {
  return (int64_t)InterlockedExchangeAdd64(p, (LONG64)d);
}
static int64_t mylang_mem_atomic_load64(volatile LONG64* p) {
  return (int64_t)InterlockedOr64(p, 0);
}
#else
static int64_t g_mylang_live_allocs = 0;
static int64_t g_mylang_live_bytes = 0;
static int64_t g_mylang_total_allocs = 0;
static int64_t mylang_mem_atomic_add64(int64_t* p, int64_t d) {
  return __atomic_fetch_add(p, d, __ATOMIC_RELAXED);
}
static int64_t mylang_mem_atomic_load64(int64_t* p) {
  return __atomic_load_n(p, __ATOMIC_RELAXED);
}
#endif

static size_t mylang_align16(size_t n) {
  return (n + 15u) & ~(size_t)15u;
}

static MylangArenaBlock* mylang_arena_new_block(size_t min_cap) {
  size_t cap = MYLANG_ARENA_INIT_CAP;
  while (cap < min_cap) {
    size_t next = (cap * 1618u + 999u) / 1000u;
    if (next <= cap) next = min_cap;
    cap = next;
  }
  cap = mylang_align16(cap);
  MylangArenaBlock* blk =
      (MylangArenaBlock*)malloc(sizeof(MylangArenaBlock) + cap);
  if (!blk) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  blk->next = NULL;
  blk->cap = cap;
  blk->used = 0;
  blk->_pad = 0;
  return blk;
}

static void* mylang_alloc_in(int32_t depth, size_t n) {
  size_t req = n > 0 ? n : 1u;
  mylang_mem_atomic_add64(&g_mylang_total_allocs, 1);
  if (depth > 0) {
    MylangArena* a = &g_mylang_arenas[depth - 1];
    size_t total = mylang_align16(sizeof(MylangAllocHdr) + req);
    if (!a->cur || a->cur->used + total > a->cur->cap) {
      size_t min_cap = total;
      if (a->cur) {
        size_t grown = (a->cur->cap * 1618u + 999u) / 1000u;
        if (grown > min_cap) min_cap = grown;
      }
      MylangArenaBlock* blk = mylang_arena_new_block(min_cap);
      if (a->cur)
        a->cur->next = blk;
      else
        a->head = blk;
      a->cur = blk;
    }
    char* base = (char*)(a->cur + 1) + a->cur->used;
    a->cur->used += total;
    a->total_used += total;
    MylangAllocHdr* hdr = (MylangAllocHdr*)base;
    hdr->magic = MYLANG_HDR_ARENA;
    hdr->size = (uint64_t)req;
    return (void*)(hdr + 1);
  }
  MylangAllocHdr* hdr = (MylangAllocHdr*)malloc(sizeof(MylangAllocHdr) + req);
  if (!hdr) {
    fprintf(stderr, "out of memory\n");
    exit(1);
  }
  hdr->magic = MYLANG_HDR_HEAP;
  hdr->size = (uint64_t)req;
  mylang_mem_atomic_add64(&g_mylang_live_allocs, 1);
  mylang_mem_atomic_add64(&g_mylang_live_bytes, (int64_t)req);
  return (void*)(hdr + 1);
}

void* mylang_alloc(size_t n) {
  return mylang_alloc_in(g_mylang_arena_depth, n);
}

void* mylang_calloc(size_t count, size_t sz) {
  size_t total = count * sz;
  void* p = mylang_alloc(total);
  if (p && total > 0) memset(p, 0, total);
  return p;
}

void* mylang_realloc(void* p, size_t new_sz) {
  if (!p) return mylang_alloc(new_sz);
  size_t req = new_sz > 0 ? new_sz : 1u;
  MylangAllocHdr* hdr = ((MylangAllocHdr*)p) - 1;
  if (hdr->magic == MYLANG_HDR_ARENA) {
    void* np = mylang_alloc(req);
    size_t copy_n = hdr->size < req ? (size_t)hdr->size : req;
    if (copy_n > 0) memcpy(np, p, copy_n);
    return np;
  }
  if (hdr->magic == MYLANG_HDR_HEAP) {
    uint64_t old_sz = hdr->size;
    MylangAllocHdr* nhdr =
        (MylangAllocHdr*)realloc(hdr, sizeof(MylangAllocHdr) + req);
    if (!nhdr) {
      fprintf(stderr, "out of memory\n");
      exit(1);
    }
    nhdr->size = (uint64_t)req;
    mylang_mem_atomic_add64(&g_mylang_live_bytes,
                            (int64_t)req - (int64_t)old_sz);
    return (void*)(nhdr + 1);
  }
  fprintf(stderr, "memory error: invalid realloc pointer\n");
  exit(1);
}

void mylang_free(void* p) {
  if (!p) return;
  MylangAllocHdr* hdr = ((MylangAllocHdr*)p) - 1;
  if (hdr->magic == MYLANG_HDR_ARENA) return;
  if (hdr->magic == MYLANG_HDR_HEAP) {
    mylang_mem_atomic_add64(&g_mylang_live_allocs, -1);
    mylang_mem_atomic_add64(&g_mylang_live_bytes, -(int64_t)hdr->size);
    hdr->magic = 0;
    hdr->size = 0;
    free(hdr);
    return;
  }
  fprintf(stderr, "memory error: invalid or double free\n");
  exit(1);
}

void mylang_arena_push(void) {
  if (g_mylang_arena_depth >= MYLANG_ARENA_MAX_DEPTH) {
    fprintf(stderr, "memory error: arena stack overflow\n");
    exit(1);
  }
  MylangArena* a = &g_mylang_arenas[g_mylang_arena_depth++];
  a->head = NULL;
  a->cur = NULL;
  a->total_used = 0;
}

void mylang_arena_pop(void) {
  if (g_mylang_arena_depth <= 0) {
    fprintf(stderr, "memory error: arena stack underflow\n");
    exit(1);
  }
  MylangArena* a = &g_mylang_arenas[--g_mylang_arena_depth];
  MylangArenaBlock* blk = a->head;
  while (blk) {
    MylangArenaBlock* next = blk->next;
    free(blk);
    blk = next;
  }
  a->head = NULL;
  a->cur = NULL;
  a->total_used = 0;
}

void mylang_arena_reset(void) {
  if (g_mylang_arena_depth <= 0) return;
  MylangArena* a = &g_mylang_arenas[g_mylang_arena_depth - 1];
  if (!a->head) {
    a->total_used = 0;
    return;
  }
  MylangArenaBlock* blk = a->head->next;
  while (blk) {
    MylangArenaBlock* next = blk->next;
    free(blk);
    blk = next;
  }
  a->head->next = NULL;
  a->head->used = 0;
  a->cur = a->head;
  a->total_used = 0;
}

char* mylang_persist_str(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  int32_t parent_depth = g_mylang_arena_depth > 0 ? g_mylang_arena_depth - 1 : 0;
  char* out = (char*)mylang_alloc_in(parent_depth, n + 1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

int64_t mylang_mem_live_allocs(void) {
  return mylang_mem_atomic_load64(&g_mylang_live_allocs);
}
int64_t mylang_mem_live_bytes(void) {
  return mylang_mem_atomic_load64(&g_mylang_live_bytes);
}
int64_t mylang_mem_total_allocs(void) {
  return mylang_mem_atomic_load64(&g_mylang_total_allocs);
}

int64_t mylang_mem_arena_used(void) {
  if (g_mylang_arena_depth <= 0) return 0;
  return (int64_t)g_mylang_arenas[g_mylang_arena_depth - 1].total_used;
}

int32_t mylang_mem_arena_depth(void) { return g_mylang_arena_depth; }
