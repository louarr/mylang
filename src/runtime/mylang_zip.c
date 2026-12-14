/* Portable zero-dependency ZIP archive, RFC 1951 DEFLATE/INFLATE, and RFC 1952 GZIP
 * runtime for Mylang (included by mylang_rt.c). */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

#if defined(_MSC_VER)
static __declspec(thread) char g_zip_err[256] = {0};
#else
static _Thread_local char g_zip_err[256] = {0};
#endif

const char* mylang_zip_last_error(void) { return g_zip_err; }

static void zip_set_err(const char* msg) {
  if (!msg) msg = "zip error";
  snprintf(g_zip_err, sizeof(g_zip_err), "%s", msg);
}

static void zip_set_errf(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_zip_err, sizeof(g_zip_err), fmt, ap);
  va_end(ap);
}

static size_t zip_grow_cap(size_t cap, size_t need) {
  if (cap < 64) cap = 64;
  while (cap < need) {
    size_t next = cap + (cap >> 1) + (cap >> 3); /* ~1.625x golden growth */
    if (next <= cap) next = need;
    cap = next;
  }
  return cap;
}

static char* zip_strdup_gc(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0 && s) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* zip_strdup_heap(const char* s, size_t n) {
  char* out = (char*)malloc(n + 1);
  if (!out) return NULL;
  if (n > 0 && s) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static FILE* zip_fopen(const char* path, const char* mode) {
  if (!path || !mode) return NULL;
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  wchar_t* wm = mylang_fs_utf8_to_wide(mode);
  if (!wp || !wm) {
    free(wp);
    free(wm);
    return NULL;
  }
  FILE* f = _wfopen(wp, wm);
  free(wp);
  free(wm);
  return f;
#else
  return fopen(path, mode);
#endif
}

static int zip_mkdir_one(const char* path) {
  if (!path || !*path) return 0;
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  if (!wp) return 0;
  BOOL ok = CreateDirectoryW(wp, NULL);
  DWORD err = GetLastError();
  free(wp);
  return (ok || err == ERROR_ALREADY_EXISTS) ? 1 : 0;
#else
  if (mkdir(path, 0755) == 0) return 1;
  return (errno == EEXIST) ? 1 : 0;
#endif
}

static int zip_mkdir_p(const char* dir) {
  if (!dir || !*dir) return 1;
  size_t n = strlen(dir);
  char* tmp = (char*)malloc(n + 2);
  if (!tmp) return 0;
  memcpy(tmp, dir, n + 1);
  if (tmp[n - 1] != '/' && tmp[n - 1] != '\\') {
    tmp[n] = '/';
    tmp[n + 1] = '\0';
  }
  int ok = mylang_fs_mkdir_p_parent(tmp);
  free(tmp);
  if (!ok) return zip_mkdir_one(dir);
  return 1;
}

/* ---- Little-endian helpers ---- */
static inline uint16_t zip_rd16(const uint8_t* p) {
  return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t zip_rd32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}
static inline void zip_wr16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
}
static inline void zip_wr32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
  p[2] = (uint8_t)((v >> 16) & 0xFFu);
  p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/* ---- IEEE 802.3 CRC-32 ---- */
static uint32_t g_zip_crc_table[256];
static int g_zip_crc_init = 0;

static void zip_crc32_init(void) {
  if (g_zip_crc_init) return;
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int k = 0; k < 8; ++k) {
      c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    }
    g_zip_crc_table[i] = c;
  }
  g_zip_crc_init = 1;
}

static uint32_t zip_crc32_raw(const uint8_t* data, size_t len) {
  zip_crc32_init();
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    c = g_zip_crc_table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

int64_t mylang_zip_crc32(const uint8_t* data, size_t len) {
  if (!data && len > 0) return 0;
  return (int64_t)zip_crc32_raw(data, len);
}

int64_t mylang_zip_crc32_str(const char* s) {
  if (!s) s = "";
  return (int64_t)zip_crc32_raw((const uint8_t*)s, strlen(s));
}

/* ---- Growable byte buffer ---- */
typedef struct {
  uint8_t* data;
  size_t len;
  size_t cap;
} ZipBuf;

static int zip_buf_reserve(ZipBuf* b, size_t extra) {
  if (extra > SIZE_MAX - b->len) return 0;
  size_t need = b->len + extra;
  if (need <= b->cap) return 1;
  size_t ncap = zip_grow_cap(b->cap, need);
  uint8_t* nd = (uint8_t*)realloc(b->data, ncap);
  if (!nd) return 0;
  b->data = nd;
  b->cap = ncap;
  return 1;
}

static int zip_buf_push(ZipBuf* b, uint8_t v) {
  if (!zip_buf_reserve(b, 1)) return 0;
  b->data[b->len++] = v;
  return 1;
}

static int zip_buf_append(ZipBuf* b, const void* src, size_t n) {
  if (n == 0) return 1;
  if (!zip_buf_reserve(b, n)) return 0;
  memcpy(b->data + b->len, src, n);
  b->len += n;
  return 1;
}

static int zip_buf_put16(ZipBuf* b, uint16_t v) {
  uint8_t t[2];
  zip_wr16(t, v);
  return zip_buf_append(b, t, 2);
}

static int zip_buf_put32(ZipBuf* b, uint32_t v) {
  uint8_t t[4];
  zip_wr32(t, v);
  return zip_buf_append(b, t, 4);
}

/* ============================================================================
 * RFC 1951 INFLATE (stored, fixed Huffman, dynamic Huffman)
 * ============================================================================ */

typedef struct {
  const uint8_t* src;
  size_t len;
  size_t pos;
  uint32_t bitbuf;
  int bitcnt;
} InfBits;

typedef struct {
  uint16_t count[16];
  uint16_t symbol[288];
} InfHuff;

static int inf_read_bits(InfBits* b, int n, uint32_t* out) {
  while (b->bitcnt < n) {
    if (b->pos >= b->len) return 0;
    b->bitbuf |= ((uint32_t)b->src[b->pos++]) << b->bitcnt;
    b->bitcnt += 8;
  }
  *out = b->bitbuf & ((1u << n) - 1u);
  b->bitbuf >>= n;
  b->bitcnt -= n;
  return 1;
}

static int inf_build_huff(InfHuff* h, const uint8_t* lengths, int num_syms) {
  uint16_t offs[16];
  memset(h->count, 0, sizeof(h->count));
  for (int i = 0; i < num_syms; ++i) {
    if (lengths[i] > 15) return 0;
    h->count[lengths[i]]++;
  }
  if (h->count[0] == (uint16_t)num_syms) return 1; /* empty table allowed for dist */

  int left = 1;
  for (int len = 1; len <= 15; ++len) {
    left <<= 1;
    left -= (int)h->count[len];
    if (left < 0) return 0; /* over-subscribed */
  }

  offs[1] = 0;
  for (int len = 1; len < 15; ++len) {
    offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
  }
  for (int sym = 0; sym < num_syms; ++sym) {
    if (lengths[sym] != 0) {
      h->symbol[offs[lengths[sym]]++] = (uint16_t)sym;
    }
  }
  return 1;
}

static int inf_decode_sym(InfBits* b, const InfHuff* h, int* out_sym) {
  int code = 0;
  int first = 0;
  int index = 0;
  for (int len = 1; len <= 15; ++len) {
    uint32_t bit = 0;
    if (!inf_read_bits(b, 1, &bit)) return 0;
    code |= (int)bit;
    int cnt = (int)h->count[len];
    if (code - cnt < first) {
      *out_sym = (int)h->symbol[index + (code - first)];
      return 1;
    }
    index += cnt;
    first += cnt;
    first <<= 1;
    code <<= 1;
  }
  return 0;
}

static int inf_decode_block(InfBits* b, const InfHuff* lcode,
                            const InfHuff* dcode, ZipBuf* out, size_t max_out) {
  static const uint16_t kLenBase[29] = {
      3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                        1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                        4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t kDistBase[30] = {
      1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
      33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const uint8_t kDistExtra[30] = {0, 0, 0,  0,  1,  1,  2,  2,  3,  3,
                                         4, 4, 5,  5,  6,  6,  7,  7,  8,  8,
                                         9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

  for (;;) {
    int sym = 0;
    if (!inf_decode_sym(b, lcode, &sym)) {
      zip_set_err("inflate: invalid literal/length symbol");
      return 0;
    }
    if (sym < 256) {
      if (max_out > 0 && out->len >= max_out) {
        zip_set_err("inflate: output exceeds max size limit");
        return 0;
      }
      if (!zip_buf_push(out, (uint8_t)sym)) {
        zip_set_err("inflate: out of memory");
        return 0;
      }
    } else if (sym == 256) {
      return 1;
    } else {
      sym -= 257;
      if (sym >= 29) {
        zip_set_err("inflate: invalid length code");
        return 0;
      }
      uint32_t extra = 0;
      if (kLenExtra[sym] > 0 && !inf_read_bits(b, kLenExtra[sym], &extra)) {
        zip_set_err("inflate: truncated length extra bits");
        return 0;
      }
      size_t match_len = (size_t)kLenBase[sym] + (size_t)extra;

      int dsym = 0;
      if (!inf_decode_sym(b, dcode, &dsym) || dsym >= 30) {
        zip_set_err("inflate: invalid distance symbol");
        return 0;
      }
      uint32_t dextra = 0;
      if (kDistExtra[dsym] > 0 && !inf_read_bits(b, kDistExtra[dsym], &dextra)) {
        zip_set_err("inflate: truncated distance extra bits");
        return 0;
      }
      size_t dist = (size_t)kDistBase[dsym] + (size_t)dextra;
      if (dist == 0 || dist > out->len) {
        zip_set_err("inflate: distance beyond start of output");
        return 0;
      }
      if (max_out > 0 && (match_len > max_out || out->len + match_len > max_out)) {
        zip_set_err("inflate: output exceeds max size limit");
        return 0;
      }
      if (!zip_buf_reserve(out, match_len)) {
        zip_set_err("inflate: out of memory");
        return 0;
      }
      for (size_t i = 0; i < match_len; ++i) {
        out->data[out->len] = out->data[out->len - dist];
        out->len++;
      }
    }
  }
}

static int zip_inflate_raw(const uint8_t* src, size_t src_len, ZipBuf* out,
                           size_t max_out) {
  InfBits b;
  b.src = src;
  b.len = src_len;
  b.pos = 0;
  b.bitbuf = 0;
  b.bitcnt = 0;

  uint32_t bfinal = 0;
  do {
    uint32_t btype = 0;
    if (!inf_read_bits(&b, 1, &bfinal) || !inf_read_bits(&b, 2, &btype)) {
      zip_set_err("inflate: unexpected end of stream");
      return 0;
    }
    if (btype == 0) {
      /* Stored block: discard remaining bits in current byte */
      b.bitbuf = 0;
      b.bitcnt = 0;
      if (b.pos + 4 > b.len) {
        zip_set_err("inflate: truncated stored block header");
        return 0;
      }
      uint16_t blen = zip_rd16(b.src + b.pos);
      uint16_t bnlen = zip_rd16(b.src + b.pos + 2);
      b.pos += 4;
      if ((uint16_t)(blen ^ 0xFFFFu) != bnlen) {
        zip_set_err("inflate: stored block length mismatch");
        return 0;
      }
      if (b.pos + blen > b.len) {
        zip_set_err("inflate: truncated stored block payload");
        return 0;
      }
      if (max_out > 0 && (out->len + blen > max_out)) {
        zip_set_err("inflate: output exceeds max size limit");
        return 0;
      }
      if (!zip_buf_append(out, b.src + b.pos, blen)) {
        zip_set_err("inflate: out of memory");
        return 0;
      }
      b.pos += blen;
    } else if (btype == 1) {
      /* Fixed Huffman */
      uint8_t litlen[288];
      uint8_t distlen[32];
      int i = 0;
      for (; i < 144; ++i) litlen[i] = 8;
      for (; i < 256; ++i) litlen[i] = 9;
      for (; i < 280; ++i) litlen[i] = 7;
      for (; i < 288; ++i) litlen[i] = 8;
      for (i = 0; i < 32; ++i) distlen[i] = 5;
      InfHuff lc, dc;
      inf_build_huff(&lc, litlen, 288);
      inf_build_huff(&dc, distlen, 32);
      if (!inf_decode_block(&b, &lc, &dc, out, max_out)) return 0;
    } else if (btype == 2) {
      /* Dynamic Huffman */
      static const uint8_t kOrder[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                         11, 4,  12, 3, 13, 2, 14, 1, 15};
      uint32_t hlit = 0, hdist = 0, hclen = 0;
      if (!inf_read_bits(&b, 5, &hlit) || !inf_read_bits(&b, 5, &hdist) ||
          !inf_read_bits(&b, 4, &hclen)) {
        zip_set_err("inflate: truncated dynamic header");
        return 0;
      }
      int nlen = (int)hlit + 257;
      int ndist = (int)hdist + 1;
      int ncode = (int)hclen + 4;
      if (nlen > 286 || ndist > 30) {
        zip_set_err("inflate: invalid dynamic code counts");
        return 0;
      }
      uint8_t clen[19];
      memset(clen, 0, sizeof(clen));
      for (int i = 0; i < ncode; ++i) {
        uint32_t v = 0;
        if (!inf_read_bits(&b, 3, &v)) {
          zip_set_err("inflate: truncated code-length table");
          return 0;
        }
        clen[kOrder[i]] = (uint8_t)v;
      }
      InfHuff ch;
      if (!inf_build_huff(&ch, clen, 19)) {
        zip_set_err("inflate: invalid code-length Huffman tree");
        return 0;
      }
      uint8_t lengths[286 + 30];
      int total = nlen + ndist;
      int idx = 0;
      while (idx < total) {
        int sym = 0;
        if (!inf_decode_sym(&b, &ch, &sym)) {
          zip_set_err("inflate: invalid code-length symbol");
          return 0;
        }
        if (sym < 16) {
          lengths[idx++] = (uint8_t)sym;
        } else {
          uint8_t rep_val = 0;
          uint32_t rep_cnt = 0;
          if (sym == 16) {
            if (idx == 0 || !inf_read_bits(&b, 2, &rep_cnt)) {
              zip_set_err("inflate: invalid repeat-prev code");
              return 0;
            }
            rep_val = lengths[idx - 1];
            rep_cnt += 3;
          } else if (sym == 17) {
            if (!inf_read_bits(&b, 3, &rep_cnt)) {
              zip_set_err("inflate: truncated repeat-zero code");
              return 0;
            }
            rep_cnt += 3;
          } else if (sym == 18) {
            if (!inf_read_bits(&b, 7, &rep_cnt)) {
              zip_set_err("inflate: truncated repeat-zero-long code");
              return 0;
            }
            rep_cnt += 11;
          } else {
            zip_set_err("inflate: bad code-length symbol");
            return 0;
          }
          if (idx + (int)rep_cnt > total) {
            zip_set_err("inflate: code-length table overflow");
            return 0;
          }
          while (rep_cnt--) lengths[idx++] = rep_val;
        }
      }
      if (lengths[256] == 0) {
        zip_set_err("inflate: missing end-of-block symbol");
        return 0;
      }
      InfHuff lc, dc;
      if (!inf_build_huff(&lc, lengths, nlen) ||
          !inf_build_huff(&dc, lengths + nlen, ndist)) {
        zip_set_err("inflate: invalid dynamic Huffman tree");
        return 0;
      }
      if (!inf_decode_block(&b, &lc, &dc, out, max_out)) return 0;
    } else {
      zip_set_err("inflate: reserved block type 3");
      return 0;
    }
  } while (!bfinal);
  return 1;
}

/* ============================================================================
 * RFC 1951 DEFLATE (level 0 stored, levels 1..9 LZ77 + fixed Huffman)
 * ============================================================================ */

typedef struct {
  ZipBuf* out;
  uint32_t bitbuf;
  int bitcnt;
} DefBits;

static int def_put_bits(DefBits* d, uint32_t val, int n) {
  d->bitbuf |= (val << d->bitcnt);
  d->bitcnt += n;
  while (d->bitcnt >= 8) {
    if (!zip_buf_push(d->out, (uint8_t)(d->bitbuf & 0xFFu))) return 0;
    d->bitbuf >>= 8;
    d->bitcnt -= 8;
  }
  return 1;
}

static int def_flush_bits(DefBits* d) {
  if (d->bitcnt > 0) {
    if (!zip_buf_push(d->out, (uint8_t)(d->bitbuf & 0xFFu))) return 0;
    d->bitbuf = 0;
    d->bitcnt = 0;
  }
  return 1;
}

static uint32_t def_rev_bits(uint32_t code, int len) {
  uint32_t r = 0;
  for (int i = 0; i < len; ++i) {
    r = (r << 1) | (code & 1u);
    code >>= 1;
  }
  return r;
}

static int def_put_fixed_lit(DefBits* d, int sym) {
  uint32_t code = 0;
  int bits = 0;
  if (sym <= 143) {
    code = (uint32_t)(0x30 + sym);
    bits = 8;
  } else if (sym <= 255) {
    code = (uint32_t)(0x190 + (sym - 144));
    bits = 9;
  } else if (sym <= 279) {
    code = (uint32_t)(sym - 256);
    bits = 7;
  } else {
    code = (uint32_t)(0xC0 + (sym - 280));
    bits = 8;
  }
  return def_put_bits(d, def_rev_bits(code, bits), bits);
}

static int def_put_match(DefBits* d, int length, int dist) {
  static const uint16_t kLenBase[29] = {
      3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                        1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                        4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t kDistBase[30] = {
      1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
      33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const uint8_t kDistExtra[30] = {0, 0, 0,  0,  1,  1,  2,  2,  3,  3,
                                         4, 4, 5,  5,  6,  6,  7,  7,  8,  8,
                                         9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

  int lidx = 28;
  for (int i = 0; i < 28; ++i) {
    if (length < (int)kLenBase[i + 1]) {
      lidx = i;
      break;
    }
  }
  if (!def_put_fixed_lit(d, 257 + lidx)) return 0;
  if (kLenExtra[lidx] > 0) {
    if (!def_put_bits(d, (uint32_t)(length - (int)kLenBase[lidx]),
                      kLenExtra[lidx]))
      return 0;
  }

  int didx = 29;
  for (int i = 0; i < 29; ++i) {
    if (dist < (int)kDistBase[i + 1]) {
      didx = i;
      break;
    }
  }
  if (!def_put_bits(d, def_rev_bits((uint32_t)didx, 5), 5)) return 0;
  if (kDistExtra[didx] > 0) {
    if (!def_put_bits(d, (uint32_t)(dist - (int)kDistBase[didx]),
                      kDistExtra[didx]))
      return 0;
  }
  return 1;
}

static int zip_deflate_stored(const uint8_t* src, size_t len, ZipBuf* out) {
  size_t pos = 0;
  do {
    size_t chunk = len - pos;
    if (chunk > 65535) chunk = 65535;
    uint8_t header[5];
    header[0] = (pos + chunk >= len) ? 1 : 0; /* BFINAL | BTYPE=00 */
    zip_wr16(header + 1, (uint16_t)chunk);
    zip_wr16(header + 3, (uint16_t)(~(uint16_t)chunk));
    if (!zip_buf_append(out, header, 5)) return 0;
    if (chunk > 0 && !zip_buf_append(out, src + pos, chunk)) return 0;
    pos += chunk;
  } while (pos < len);
  return 1;
}

#define ZIP_HASH_BITS 13
#define ZIP_HASH_SIZE (1u << ZIP_HASH_BITS)
#define ZIP_WIN_SIZE 32768u
#define ZIP_WIN_MASK (ZIP_WIN_SIZE - 1u)

static inline uint32_t def_hash3(const uint8_t* p) {
  uint32_t v = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
  return ((v * 2654435761u) >> (32 - ZIP_HASH_BITS)) & (ZIP_HASH_SIZE - 1u);
}

static int zip_deflate_raw(const uint8_t* src, size_t len, int level,
                           ZipBuf* out) {
  if (level <= 0 || len < 4) {
    return zip_deflate_stored(src, len, out);
  }
  if (level > 9) level = 9;
  static const int kMaxChain[10] = {0, 4, 8, 12, 16, 24, 36, 56, 96, 160};
  int max_chain = kMaxChain[level];

  int32_t* head = (int32_t*)malloc(ZIP_HASH_SIZE * sizeof(int32_t));
  int32_t* prev = (int32_t*)malloc(ZIP_WIN_SIZE * sizeof(int32_t));
  if (!head || !prev) {
    free(head);
    free(prev);
    zip_set_err("deflate: out of memory");
    return 0;
  }
  for (size_t i = 0; i < ZIP_HASH_SIZE; ++i) head[i] = -1;
  for (size_t i = 0; i < ZIP_WIN_SIZE; ++i) prev[i] = -1;

  ZipBuf tmp = {0};
  DefBits db;
  db.out = &tmp;
  db.bitbuf = 0;
  db.bitcnt = 0;

  /* Single final fixed-Huffman block: BFINAL=1, BTYPE=01 */
  if (!def_put_bits(&db, 1, 1) || !def_put_bits(&db, 1, 2)) goto fail;

  size_t pos = 0;
  while (pos < len) {
    int best_len = 0;
    int best_dist = 0;

    if (pos + 3 <= len) {
      uint32_t h = def_hash3(src + pos);
      int32_t cur = head[h];
      int chain = max_chain;
      size_t max_l = len - pos;
      if (max_l > 258) max_l = 258;

      while (cur >= 0 && chain-- > 0) {
        size_t dist = pos - (size_t)cur;
        if (dist == 0 || dist > ZIP_WIN_SIZE) break;
        if (src[(size_t)cur + (size_t)best_len] == src[pos + (size_t)best_len] &&
            src[(size_t)cur] == src[pos] &&
            src[(size_t)cur + 1] == src[pos + 1] &&
            src[(size_t)cur + 2] == src[pos + 2]) {
          size_t mlen = 3;
          while (mlen < max_l && src[(size_t)cur + mlen] == src[pos + mlen]) {
            mlen++;
          }
          if ((int)mlen > best_len) {
            best_len = (int)mlen;
            best_dist = (int)dist;
            if (best_len >= 258) break;
          }
        }
        int32_t next = prev[(size_t)cur & ZIP_WIN_MASK];
        if (next >= cur) break;
        cur = next;
      }

      prev[pos & ZIP_WIN_MASK] = head[h];
      head[h] = (int32_t)pos;
    }

    if (best_len >= 3) {
      if (!def_put_match(&db, best_len, best_dist)) goto fail;
      /* Insert intermediate positions into hash chain for better ratios */
      size_t end_ins = pos + (size_t)best_len;
      for (size_t k = pos + 1; k < end_ins && k + 3 <= len; ++k) {
        uint32_t hk = def_hash3(src + k);
        prev[k & ZIP_WIN_MASK] = head[hk];
        head[hk] = (int32_t)k;
      }
      pos += (size_t)best_len;
    } else {
      if (!def_put_fixed_lit(&db, (int)src[pos])) goto fail;
      pos++;
    }
  }

  if (!def_put_fixed_lit(&db, 256) || !def_flush_bits(&db)) goto fail;
  free(head);
  free(prev);

  /* If incompressible (larger than stored blocks), emit stored block instead */
  size_t stored_est = len + ((len / 65535) + 1) * 5;
  if (tmp.len > stored_est) {
    free(tmp.data);
    return zip_deflate_stored(src, len, out);
  }
  int ok = zip_buf_append(out, tmp.data, tmp.len);
  free(tmp.data);
  if (!ok) zip_set_err("deflate: out of memory");
  return ok;

fail:
  free(head);
  free(prev);
  free(tmp.data);
  zip_set_err("deflate: out of memory");
  return 0;
}

/* ---- Exported raw deflate / inflate / gzip / gunzip ---- */
uint8_t* mylang_zip_deflate(const uint8_t* data, size_t len, int level,
                            size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!data && len > 0) {
    zip_set_err("deflate: null input");
    return NULL;
  }
  ZipBuf buf = {0};
  if (!zip_deflate_raw(data ? data : (const uint8_t*)"", len, level, &buf)) {
    free(buf.data);
    return NULL;
  }
  uint8_t* res = (uint8_t*)mylang_alloc(buf.len > 0 ? buf.len : 1);
  if (!res) exit(1);
  if (buf.len > 0) memcpy(res, buf.data, buf.len);
  if (out_len) *out_len = buf.len;
  free(buf.data);
  return res;
}

uint8_t* mylang_zip_inflate(const uint8_t* data, size_t len, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!data && len > 0) {
    zip_set_err("inflate: null input");
    return NULL;
  }
  ZipBuf buf = {0};
  if (!zip_inflate_raw(data ? data : (const uint8_t*)"", len, &buf,
                       256u * 1024u * 1024u)) {
    free(buf.data);
    return NULL;
  }
  uint8_t* res = (uint8_t*)mylang_alloc(buf.len + 1);
  if (!res) exit(1);
  if (buf.len > 0) memcpy(res, buf.data, buf.len);
  res[buf.len] = 0;
  if (out_len) *out_len = buf.len;
  free(buf.data);
  return res;
}

uint8_t* mylang_zip_gzip(const uint8_t* data, size_t len, int level,
                         size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!data && len > 0) {
    zip_set_err("gzip: null input");
    return NULL;
  }
  const uint8_t* src = data ? data : (const uint8_t*)"";
  ZipBuf buf = {0};
  static const uint8_t kGzipHdr[10] = {0x1Fu, 0x8Bu, 0x08u, 0x00u, 0x00u,
                                       0x00u, 0x00u, 0x00u, 0x00u, 0xFFu};
  if (!zip_buf_append(&buf, kGzipHdr, 10) ||
      !zip_deflate_raw(src, len, level, &buf)) {
    free(buf.data);
    return NULL;
  }
  uint32_t crc = zip_crc32_raw(src, len);
  uint32_t isize = (uint32_t)(len & 0xFFFFFFFFu);
  if (!zip_buf_put32(&buf, crc) || !zip_buf_put32(&buf, isize)) {
    free(buf.data);
    zip_set_err("gzip: out of memory");
    return NULL;
  }
  uint8_t* res = (uint8_t*)mylang_alloc(buf.len > 0 ? buf.len : 1);
  if (!res) exit(1);
  if (buf.len > 0) memcpy(res, buf.data, buf.len);
  if (out_len) *out_len = buf.len;
  free(buf.data);
  return res;
}

uint8_t* mylang_zip_gzip_str(const char* text, int level, size_t* out_len) {
  if (!text) text = "";
  return mylang_zip_gzip((const uint8_t*)text, strlen(text), level, out_len);
}

uint8_t* mylang_zip_gunzip(const uint8_t* data, size_t len, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!data || len < 18) {
    zip_set_err("gunzip: input too short");
    return NULL;
  }
  if (data[0] != 0x1Fu || data[1] != 0x8Bu || data[2] != 0x08u) {
    zip_set_err("gunzip: invalid gzip header");
    return NULL;
  }
  uint8_t flg = data[3];
  size_t pos = 10;
  if (flg & 0x04u) { /* FEXTRA */
    if (pos + 2 > len - 8) {
      zip_set_err("gunzip: truncated FEXTRA");
      return NULL;
    }
    uint16_t xlen = zip_rd16(data + pos);
    pos += 2 + xlen;
  }
  if (flg & 0x08u) { /* FNAME */
    while (pos < len - 8 && data[pos] != 0) pos++;
    pos++;
  }
  if (flg & 0x10u) { /* FCOMMENT */
    while (pos < len - 8 && data[pos] != 0) pos++;
    pos++;
  }
  if (flg & 0x02u) { /* FHCRC */
    pos += 2;
  }
  if (pos > len - 8) {
    zip_set_err("gunzip: corrupt header");
    return NULL;
  }
  ZipBuf buf = {0};
  if (!zip_inflate_raw(data + pos, (len - 8) - pos, &buf,
                       256u * 1024u * 1024u)) {
    free(buf.data);
    return NULL;
  }
  uint32_t expected_crc = zip_rd32(data + len - 8);
  uint32_t expected_size = zip_rd32(data + len - 4);
  uint32_t actual_crc = zip_crc32_raw(buf.data ? buf.data : (const uint8_t*)"",
                                      buf.len);
  if (actual_crc != expected_crc) {
    free(buf.data);
    zip_set_err("gunzip: CRC-32 mismatch");
    return NULL;
  }
  if ((uint32_t)(buf.len & 0xFFFFFFFFu) != expected_size) {
    free(buf.data);
    zip_set_err("gunzip: uncompressed size mismatch");
    return NULL;
  }
  uint8_t* res = (uint8_t*)mylang_alloc(buf.len + 1);
  if (!res) exit(1);
  if (buf.len > 0) memcpy(res, buf.data, buf.len);
  res[buf.len] = 0;
  if (out_len) *out_len = buf.len;
  free(buf.data);
  return res;
}

/* ============================================================================
 * DOS date/time <-> Unix timestamp
 * ============================================================================ */

static int64_t zip_dos_to_unix(uint16_t dos_time, uint16_t dos_date) {
  if (dos_date == 0 && dos_time == 0) return 0;
  struct tm t;
  memset(&t, 0, sizeof(t));
  t.tm_sec = (dos_time & 0x1Fu) * 2;
  t.tm_min = (dos_time >> 5) & 0x3Fu;
  t.tm_hour = (dos_time >> 11) & 0x1Fu;
  t.tm_mday = (dos_date & 0x1Fu);
  if (t.tm_mday < 1) t.tm_mday = 1;
  t.tm_mon = ((dos_date >> 5) & 0x0Fu) - 1;
  if (t.tm_mon < 0) t.tm_mon = 0;
  t.tm_year = ((dos_date >> 9) & 0x7Fu) + 80;
  t.tm_isdst = -1;
  time_t ts = mktime(&t);
  return (ts == (time_t)-1) ? 0 : (int64_t)ts;
}

static void zip_unix_to_dos(int64_t ts, uint16_t* dos_time, uint16_t* dos_date) {
  time_t tt = (ts > 0) ? (time_t)ts : time(NULL);
  struct tm t;
#ifdef _WIN32
  if (localtime_s(&t, &tt) != 0) {
    *dos_time = 0;
    *dos_date = (uint16_t)((1u << 5) | 1u);
    return;
  }
#else
  if (!localtime_r(&tt, &t)) {
    *dos_time = 0;
    *dos_date = (uint16_t)((1u << 5) | 1u);
    return;
  }
#endif
  int yr = t.tm_year - 80;
  if (yr < 0) yr = 0;
  if (yr > 127) yr = 127;
  *dos_time = (uint16_t)(((t.tm_hour & 0x1F) << 11) |
                         ((t.tm_min & 0x3F) << 5) | ((t.tm_sec / 2) & 0x1F));
  *dos_date = (uint16_t)(((yr & 0x7F) << 9) | (((t.tm_mon + 1) & 0x0F) << 5) |
                         (t.tm_mday & 0x1F));
}

/* ============================================================================
 * Path normalization & Zip-Slip safety
 * ============================================================================ */

static char* zip_norm_entry_name(const char* name) {
  if (!name) return NULL;
  size_t n = strlen(name);
  char* out = (char*)malloc(n + 1);
  if (!out) return NULL;
  size_t j = 0;
  for (size_t i = 0; i < n; ++i) {
    char c = name[i];
    if (c == '\\') c = '/';
    if (j == 0 && c == '/') continue;
    if (c == '/' && j > 0 && out[j - 1] == '/') continue;
    out[j++] = c;
  }
  out[j] = '\0';
  /* Strip leading "./" */
  size_t start = 0;
  while (out[start] == '.' && out[start + 1] == '/') start += 2;
  if (start > 0) memmove(out, out + start, j - start + 1);
  return out;
}

static int zip_is_safe_rel_path(const char* name) {
  if (!name || !*name) return 0;
  if (name[0] == '/' || name[0] == '\\') return 0;
  /* Reject Windows drive prefix like C:... */
  if (((name[0] >= 'A' && name[0] <= 'Z') ||
       (name[0] >= 'a' && name[0] <= 'z')) &&
      name[1] == ':') {
    return 0;
  }
  const char* p = name;
  while (*p) {
    const char* seg = p;
    while (*p && *p != '/' && *p != '\\') p++;
    size_t slen = (size_t)(p - seg);
    if (slen == 2 && seg[0] == '.' && seg[1] == '.') return 0;
    if (*p) p++;
  }
  return 1;
}

/* ============================================================================
 * ZIP Reader (MylangZipArchive)
 * ============================================================================ */

typedef struct {
  char* name;
  char* comment;
  uint16_t method;
  uint16_t flags;
  uint16_t dos_time;
  uint16_t dos_date;
  uint32_t crc32;
  uint32_t comp_size;
  uint32_t uncomp_size;
  uint32_t local_off;
  uint32_t ext_attr;
  int is_dir;
  int64_t mtime;
} ZipCdEntry;

typedef struct {
  uint8_t* raw;
  size_t raw_len;
  ZipCdEntry* entries;
  int count;
  char* comment;
  size_t max_entry_size;
} MylangZipArchive;

void mylang_zip_free(void* p) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a) return;
  for (int i = 0; i < a->count; ++i) {
    free(a->entries[i].name);
    free(a->entries[i].comment);
  }
  free(a->entries);
  free(a->comment);
  free(a->raw);
  free(a);
}

static MylangZipArchive* zip_parse_buffer(uint8_t* raw, size_t raw_len) {
  if (!raw || raw_len < 22) {
    zip_set_err("zip: file too small to be a valid ZIP archive");
    free(raw);
    return NULL;
  }
  /* Reverse scan for End of Central Directory (PK\x05\x06) */
  size_t max_back = raw_len < (65535u + 22u) ? raw_len : (65535u + 22u);
  size_t eocd_off = SIZE_MAX;
  for (size_t back = 22; back <= max_back; ++back) {
    size_t off = raw_len - back;
    if (zip_rd32(raw + off) == 0x06054B50u) {
      uint16_t clen = zip_rd16(raw + off + 20);
      if (off + 22 + clen == raw_len) {
        eocd_off = off;
        break;
      }
    }
  }
  if (eocd_off == SIZE_MAX) {
    zip_set_err("zip: End of Central Directory record not found");
    free(raw);
    return NULL;
  }

  uint16_t total_entries = zip_rd16(raw + eocd_off + 10);
  uint32_t cd_size = zip_rd32(raw + eocd_off + 12);
  uint32_t cd_off = zip_rd32(raw + eocd_off + 16);
  uint16_t comment_len = zip_rd16(raw + eocd_off + 20);

  if ((size_t)cd_off + (size_t)cd_size > eocd_off) {
    zip_set_err("zip: Central Directory out of bounds");
    free(raw);
    return NULL;
  }

  MylangZipArchive* a = (MylangZipArchive*)calloc(1, sizeof(MylangZipArchive));
  if (!a) {
    free(raw);
    zip_set_err("zip: out of memory");
    return NULL;
  }
  a->raw = raw;
  a->raw_len = raw_len;
  a->max_entry_size = 256u * 1024u * 1024u;
  a->comment = zip_strdup_heap((const char*)(raw + eocd_off + 22), comment_len);
  if (total_entries > 0) {
    a->entries = (ZipCdEntry*)calloc((size_t)total_entries, sizeof(ZipCdEntry));
    if (!a->entries) {
      mylang_zip_free(a);
      zip_set_err("zip: out of memory");
      return NULL;
    }
  }

  size_t pos = (size_t)cd_off;
  for (int i = 0; i < (int)total_entries; ++i) {
    if (pos + 46 > (size_t)cd_off + (size_t)cd_size) {
      mylang_zip_free(a);
      zip_set_err("zip: truncated Central Directory header");
      return NULL;
    }
    if (zip_rd32(raw + pos) != 0x02014B50u) {
      mylang_zip_free(a);
      zip_set_err("zip: invalid Central Directory signature");
      return NULL;
    }
    ZipCdEntry* e = &a->entries[i];
    e->flags = zip_rd16(raw + pos + 8);
    e->method = zip_rd16(raw + pos + 10);
    e->dos_time = zip_rd16(raw + pos + 12);
    e->dos_date = zip_rd16(raw + pos + 14);
    e->crc32 = zip_rd32(raw + pos + 16);
    e->comp_size = zip_rd32(raw + pos + 20);
    e->uncomp_size = zip_rd32(raw + pos + 24);
    uint16_t name_len = zip_rd16(raw + pos + 28);
    uint16_t extra_len = zip_rd16(raw + pos + 30);
    uint16_t ecomment_len = zip_rd16(raw + pos + 32);
    e->ext_attr = zip_rd32(raw + pos + 38);
    e->local_off = zip_rd32(raw + pos + 42);
    pos += 46;

    if (pos + name_len + extra_len + ecomment_len >
        (size_t)cd_off + (size_t)cd_size) {
      mylang_zip_free(a);
      zip_set_err("zip: Central Directory entry exceeds bounds");
      return NULL;
    }
    e->name = zip_strdup_heap((const char*)(raw + pos), name_len);
    pos += name_len + extra_len;
    e->comment = zip_strdup_heap((const char*)(raw + pos), ecomment_len);
    pos += ecomment_len;

    e->is_dir = ((name_len > 0 && e->name[name_len - 1] == '/') ||
                 ((e->ext_attr & 0x10u) != 0 && e->uncomp_size == 0))
                    ? 1
                    : 0;
    e->mtime = zip_dos_to_unix(e->dos_time, e->dos_date);
    a->count++;
  }

  return a;
}

void* mylang_zip_open(const char* path) {
  if (!path || !*path) {
    zip_set_err("zip: empty path");
    return NULL;
  }
  FILE* f = zip_fopen(path, "rb");
  if (!f) {
    zip_set_errf("zip: cannot open '%s'", path);
    return NULL;
  }
  if (mylang_fseek64(f, 0, SEEK_END) != 0) {
    fclose(f);
    zip_set_err("zip: seek failed");
    return NULL;
  }
  int64_t fsz = mylang_ftell64(f);
  if (fsz < 0 || mylang_fseek64(f, 0, SEEK_SET) != 0) {
    fclose(f);
    zip_set_err("zip: tell/seek failed");
    return NULL;
  }
  size_t len = (size_t)fsz;
  uint8_t* buf = (uint8_t*)malloc(len > 0 ? len : 1);
  if (!buf) {
    fclose(f);
    zip_set_err("zip: out of memory");
    return NULL;
  }
  if (len > 0 && fread(buf, 1, len, f) != len) {
    fclose(f);
    free(buf);
    zip_set_errf("zip: failed reading '%s'", path);
    return NULL;
  }
  fclose(f);
  return zip_parse_buffer(buf, len);
}

void* mylang_zip_from_bytes(const uint8_t* data, size_t len) {
  if (!data || len < 22) {
    zip_set_err("zip: buffer too small to be a valid ZIP archive");
    return NULL;
  }
  uint8_t* copy = (uint8_t*)malloc(len);
  if (!copy) {
    zip_set_err("zip: out of memory");
    return NULL;
  }
  memcpy(copy, data, len);
  return zip_parse_buffer(copy, len);
}

int mylang_zip_is_zip(const char* path) {
  if (!path || !*path) return 0;
  FILE* f = zip_fopen(path, "rb");
  if (!f) return 0;
  uint8_t sig[4] = {0};
  size_t got = fread(sig, 1, 4, f);
  fclose(f);
  if (got < 4) return 0;
  uint32_t v = zip_rd32(sig);
  return (v == 0x04034B50u || v == 0x06054B50u) ? 1 : 0;
}

void mylang_zip_set_max_entry_size(void* p, int64_t max_bytes) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a) return;
  a->max_entry_size = (max_bytes > 0) ? (size_t)max_bytes : 0;
}

int mylang_zip_count(void* p) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  return a ? a->count : 0;
}

const char* mylang_zip_comment(void* p) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || !a->comment) return zip_strdup_gc("", 0);
  return zip_strdup_gc(a->comment, strlen(a->comment));
}

int mylang_zip_find(void* p, const char* name) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || !name) return -1;
  char* norm = zip_norm_entry_name(name);
  if (!norm) return -1;
  int found = -1;
  for (int i = 0; i < a->count; ++i) {
    if (strcmp(a->entries[i].name, name) == 0 ||
        strcmp(a->entries[i].name, norm) == 0) {
      found = i;
      break;
    }
  }
  free(norm);
  return found;
}

const char* mylang_zip_entry_name(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return zip_strdup_gc("", 0);
  return zip_strdup_gc(a->entries[idx].name, strlen(a->entries[idx].name));
}

const char* mylang_zip_entry_comment(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count || !a->entries[idx].comment)
    return zip_strdup_gc("", 0);
  return zip_strdup_gc(a->entries[idx].comment,
                       strlen(a->entries[idx].comment));
}

int64_t mylang_zip_entry_size(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return (int64_t)a->entries[idx].uncomp_size;
}

int64_t mylang_zip_entry_comp_size(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return (int64_t)a->entries[idx].comp_size;
}

int64_t mylang_zip_entry_crc32(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return (int64_t)a->entries[idx].crc32;
}

int mylang_zip_entry_method(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return (int)a->entries[idx].method;
}

int mylang_zip_entry_is_dir(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return a->entries[idx].is_dir;
}

int64_t mylang_zip_entry_mtime(void* p, int idx) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count) return 0;
  return a->entries[idx].mtime;
}

static int zip_locate_payload(const MylangZipArchive* a, const ZipCdEntry* e,
                              const uint8_t** out_ptr) {
  size_t off = (size_t)e->local_off;
  if (off + 30 > a->raw_len) {
    zip_set_err("zip: local file header out of bounds");
    return 0;
  }
  if (zip_rd32(a->raw + off) != 0x04034B50u) {
    zip_set_err("zip: invalid local file header signature");
    return 0;
  }
  uint16_t nlen = zip_rd16(a->raw + off + 26);
  uint16_t xlen = zip_rd16(a->raw + off + 28);
  size_t data_off = off + 30 + (size_t)nlen + (size_t)xlen;
  if (data_off + (size_t)e->comp_size > a->raw_len) {
    zip_set_err("zip: entry payload out of bounds");
    return 0;
  }
  *out_ptr = a->raw + data_off;
  return 1;
}

static uint8_t* zip_decompress_entry_heap(const MylangZipArchive* a, int idx,
                                          size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!a || idx < 0 || idx >= a->count) {
    zip_set_err("zip: entry index out of range");
    return NULL;
  }
  const ZipCdEntry* e = &a->entries[idx];
  if (e->flags & 0x0001u) {
    zip_set_errf("zip: encrypted entry '%s' is not supported", e->name);
    return NULL;
  }
  if (a->max_entry_size > 0 && (size_t)e->uncomp_size > a->max_entry_size) {
    zip_set_errf("zip: entry '%s' exceeds max size limit", e->name);
    return NULL;
  }
  const uint8_t* payload = NULL;
  if (!zip_locate_payload(a, e, &payload)) return NULL;

  uint8_t* res = NULL;
  size_t rlen = 0;
  if (e->method == 0) {
    rlen = (size_t)e->uncomp_size;
    if (e->comp_size != e->uncomp_size) {
      zip_set_err("zip: stored entry size mismatch");
      return NULL;
    }
    res = (uint8_t*)malloc(rlen + 1);
    if (!res) {
      zip_set_err("zip: out of memory");
      return NULL;
    }
    if (rlen > 0) memcpy(res, payload, rlen);
    res[rlen] = 0;
  } else if (e->method == 8) {
    ZipBuf buf = {0};
    if (e->uncomp_size > 0) zip_buf_reserve(&buf, (size_t)e->uncomp_size + 1);
    if (!zip_inflate_raw(payload, (size_t)e->comp_size, &buf,
                         a->max_entry_size)) {
      free(buf.data);
      return NULL;
    }
    if (buf.len != (size_t)e->uncomp_size) {
      free(buf.data);
      zip_set_errf("zip: uncompressed size mismatch for '%s'", e->name);
      return NULL;
    }
    if (!zip_buf_push(&buf, 0)) {
      free(buf.data);
      zip_set_err("zip: out of memory");
      return NULL;
    }
    res = buf.data;
    rlen = buf.len - 1;
  } else {
    zip_set_errf("zip: unsupported compression method %u for '%s'",
                 (unsigned)e->method, e->name);
    return NULL;
  }

  uint32_t actual_crc = zip_crc32_raw(res, rlen);
  if (actual_crc != e->crc32) {
    free(res);
    zip_set_errf("zip: CRC-32 mismatch for '%s'", e->name);
    return NULL;
  }
  if (out_len) *out_len = rlen;
  return res;
}

uint8_t* mylang_zip_read_entry(void* p, int idx, size_t* out_len) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  size_t len = 0;
  uint8_t* tmp = zip_decompress_entry_heap(a, idx, &len);
  if (!tmp) return NULL;
  uint8_t* gc = (uint8_t*)mylang_alloc(len + 1);
  if (!gc) exit(1);
  if (len > 0) memcpy(gc, tmp, len);
  gc[len] = 0;
  free(tmp);
  if (out_len) *out_len = len;
  return gc;
}

int mylang_zip_extract_entry(void* p, int idx, const char* dest_path) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || idx < 0 || idx >= a->count || !dest_path || !*dest_path) {
    zip_set_err("zip: invalid extract_entry arguments");
    return 0;
  }
  if (a->entries[idx].is_dir) {
    if (!zip_mkdir_p(dest_path)) {
      zip_set_errf("zip: failed creating directory '%s'", dest_path);
      return 0;
    }
    return 1;
  }
  size_t len = 0;
  uint8_t* data = zip_decompress_entry_heap(a, idx, &len);
  if (!data) return 0;
  mylang_fs_mkdir_p_parent(dest_path);
  FILE* f = zip_fopen(dest_path, "wb");
  if (!f) {
    free(data);
    zip_set_errf("zip: cannot write '%s'", dest_path);
    return 0;
  }
  int ok = (len == 0 || fwrite(data, 1, len, f) == len) ? 1 : 0;
  fclose(f);
  free(data);
  if (!ok) zip_set_errf("zip: write failed for '%s'", dest_path);
  return ok;
}

int mylang_zip_extract_all(void* p, const char* dest_dir, const char* prefix) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a || !dest_dir || !*dest_dir) {
    zip_set_err("zip: invalid extract_all arguments");
    return -1;
  }
  if (!zip_mkdir_p(dest_dir)) {
    zip_set_errf("zip: cannot create destination directory '%s'", dest_dir);
    return -1;
  }
  size_t plen = prefix ? strlen(prefix) : 0;
  size_t dlen = strlen(dest_dir);
  int extracted = 0;

  for (int i = 0; i < a->count; ++i) {
    const char* name = a->entries[i].name;
    if (plen > 0) {
      if (strncmp(name, prefix, plen) != 0) continue;
    }
    if (!zip_is_safe_rel_path(name)) {
      zip_set_errf("zip: unsafe entry path rejected (Zip-Slip): '%s'", name);
      return -1;
    }
    size_t nlen = strlen(name);
    char* full = (char*)malloc(dlen + 1 + nlen + 2);
    if (!full) {
      zip_set_err("zip: out of memory");
      return -1;
    }
    memcpy(full, dest_dir, dlen);
    size_t pos = dlen;
    if (pos > 0 && full[pos - 1] != '/' && full[pos - 1] != '\\') {
      full[pos++] = '/';
    }
    memcpy(full + pos, name, nlen + 1);

    int ok = mylang_zip_extract_entry(a, i, full);
    free(full);
    if (!ok) return -1;
    if (!a->entries[i].is_dir) extracted++;
  }
  return extracted;
}

int mylang_zip_verify(void* p) {
  MylangZipArchive* a = (MylangZipArchive*)p;
  if (!a) {
    zip_set_err("zip: null archive");
    return 0;
  }
  for (int i = 0; i < a->count; ++i) {
    if (a->entries[i].is_dir) continue;
    size_t len = 0;
    uint8_t* data = zip_decompress_entry_heap(a, i, &len);
    if (!data) return 0;
    free(data);
  }
  return 1;
}

/* ============================================================================
 * ZIP Writer (MylangZipWriter)
 * ============================================================================ */

typedef struct {
  char* name;
  char* comment;
  uint8_t* comp_data;
  uint32_t comp_size;
  uint32_t uncomp_size;
  uint32_t crc32;
  uint16_t method;
  uint16_t dos_time;
  uint16_t dos_date;
  uint32_t ext_attr;
  int is_dir;
} ZipWEntry;

typedef struct {
  ZipWEntry* entries;
  int count;
  int cap;
  int level;
  char* comment;
} MylangZipWriter;

void* mylang_zip_writer_new(void) {
  MylangZipWriter* w = (MylangZipWriter*)calloc(1, sizeof(MylangZipWriter));
  if (!w) return NULL;
  w->level = 6;
  return w;
}

static void zip_wentry_free(ZipWEntry* e) {
  free(e->name);
  free(e->comment);
  free(e->comp_data);
  memset(e, 0, sizeof(*e));
}

void mylang_zip_writer_free(void* p) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w) return;
  for (int i = 0; i < w->count; ++i) zip_wentry_free(&w->entries[i]);
  free(w->entries);
  free(w->comment);
  free(w);
}

void mylang_zip_writer_set_level(void* p, int level) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w) return;
  if (level < 0) level = 0;
  if (level > 9) level = 9;
  w->level = level;
}

void mylang_zip_writer_set_comment(void* p, const char* comment) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w) return;
  free(w->comment);
  w->comment = comment ? zip_strdup_heap(comment, strlen(comment)) : NULL;
}

int mylang_zip_writer_count(void* p) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  return w ? w->count : 0;
}

static int zip_writer_find(MylangZipWriter* w, const char* norm) {
  for (int i = 0; i < w->count; ++i) {
    if (strcmp(w->entries[i].name, norm) == 0) return i;
  }
  return -1;
}

int mylang_zip_writer_has(void* p, const char* name) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w || !name) return 0;
  char* norm = zip_norm_entry_name(name);
  if (!norm) return 0;
  int idx = zip_writer_find(w, norm);
  free(norm);
  return idx >= 0 ? 1 : 0;
}

static ZipWEntry* zip_writer_upsert_slot(MylangZipWriter* w, char* norm) {
  int idx = zip_writer_find(w, norm);
  if (idx >= 0) {
    zip_wentry_free(&w->entries[idx]);
    w->entries[idx].name = norm;
    return &w->entries[idx];
  }
  if (w->count >= w->cap) {
    int ncap = (int)zip_grow_cap((size_t)w->cap, (size_t)w->count + 1);
    ZipWEntry* ne =
        (ZipWEntry*)realloc(w->entries, (size_t)ncap * sizeof(ZipWEntry));
    if (!ne) {
      free(norm);
      return NULL;
    }
    w->entries = ne;
    w->cap = ncap;
  }
  ZipWEntry* e = &w->entries[w->count++];
  memset(e, 0, sizeof(*e));
  e->name = norm;
  return e;
}

int mylang_zip_writer_add_bytes(void* p, const char* name, const uint8_t* data,
                                size_t len, int64_t mtime) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w || !name || !*name) {
    zip_set_err("zip: invalid entry name");
    return 0;
  }
  if (len > 0xFFFFFFFFu) {
    zip_set_err("zip: entry exceeds 4 GiB standard ZIP limit");
    return 0;
  }
  char* norm = zip_norm_entry_name(name);
  if (!norm || !*norm || !zip_is_safe_rel_path(norm)) {
    free(norm);
    zip_set_errf("zip: invalid or unsafe entry name '%s'", name);
    return 0;
  }
  const uint8_t* src = data ? data : (const uint8_t*)"";
  uint32_t crc = zip_crc32_raw(src, len);
  uint16_t method = 0;
  uint8_t* cdata = NULL;
  size_t clen = 0;

  if (w->level > 0 && len >= 16) {
    ZipBuf comp = {0};
    if (zip_deflate_raw(src, len, w->level, &comp) && comp.len < len) {
      method = 8;
      cdata = comp.data;
      clen = comp.len;
    } else {
      free(comp.data);
    }
  }
  if (!cdata) {
    method = 0;
    clen = len;
    if (len > 0) {
      cdata = (uint8_t*)malloc(len);
      if (!cdata) {
        free(norm);
        zip_set_err("zip: out of memory");
        return 0;
      }
      memcpy(cdata, src, len);
    }
  }

  ZipWEntry* e = zip_writer_upsert_slot(w, norm);
  if (!e) {
    free(cdata);
    zip_set_err("zip: out of memory");
    return 0;
  }
  e->comp_data = cdata;
  e->comp_size = (uint32_t)clen;
  e->uncomp_size = (uint32_t)len;
  e->crc32 = crc;
  e->method = method;
  e->is_dir = 0;
  e->ext_attr = 0;
  zip_unix_to_dos(mtime, &e->dos_time, &e->dos_date);
  return 1;
}

int mylang_zip_writer_add_text(void* p, const char* name, const char* text,
                               int64_t mtime) {
  if (!text) text = "";
  return mylang_zip_writer_add_bytes(p, name, (const uint8_t*)text, strlen(text),
                                     mtime);
}

int mylang_zip_writer_add_dir_entry(void* p, const char* name, int64_t mtime) {
  MylangZipWriter* w = (MylangZipWriter*)p;
  if (!w || !name || !*name) {
    zip_set_err("zip: invalid directory entry name");
    return 0;
  }
  char* norm = zip_norm_entry_name(name);
  if (!norm || !*norm || !zip_is_safe_rel_path(norm)) {
    free(norm);
    zip_set_errf("zip: invalid or unsafe directory name '%s'", name);
    return 0;
  }
  size_t nlen = strlen(norm);
  if (norm[nlen - 1] != '/') {
    char* with_slash = (char*)malloc(nlen + 2);
    if (!with_slash) {
      free(norm);
      zip_set_err("zip: out of memory");
      return 0;
    }
    memcpy(with_slash, norm, nlen);
    with_slash[nlen] = '/';
    with_slash[nlen + 1] = '\0';
    free(norm);
    norm = with_slash;
  }
  ZipWEntry* e = zip_writer_upsert_slot(w, norm);
  if (!e) {
    zip_set_err("zip: out of memory");
    return 0;
  }
  e->is_dir = 1;
  e->ext_attr = 0x10u; /* DOS directory attribute */
  zip_unix_to_dos(mtime, &e->dos_time, &e->dos_date);
  return 1;
}

static int64_t zip_file_mtime(const char* path) {
#ifdef _WIN32
  wchar_t* wp = mylang_fs_utf8_to_wide(path);
  if (!wp) return 0;
  WIN32_FILE_ATTRIBUTE_DATA fad;
  int64_t ts = 0;
  if (GetFileAttributesExW(wp, GetFileExInfoStandard, &fad)) {
    ULARGE_INTEGER ui;
    ui.LowPart = fad.ftLastWriteTime.dwLowDateTime;
    ui.HighPart = fad.ftLastWriteTime.dwHighDateTime;
    if (ui.QuadPart > 116444736000000000ULL) {
      ts = (int64_t)((ui.QuadPart - 116444736000000000ULL) / 10000000ULL);
    }
  }
  free(wp);
  return ts;
#else
  struct stat st;
  if (stat(path, &st) == 0) return (int64_t)st.st_mtime;
  return 0;
#endif
}

int mylang_zip_writer_add_file(void* p, const char* archive_name,
                               const char* disk_path) {
  if (!p || !archive_name || !disk_path) {
    zip_set_err("zip: invalid add_file arguments");
    return 0;
  }
  FILE* f = zip_fopen(disk_path, "rb");
  if (!f) {
    zip_set_errf("zip: cannot open '%s'", disk_path);
    return 0;
  }
  if (mylang_fseek64(f, 0, SEEK_END) != 0) {
    fclose(f);
    zip_set_err("zip: seek failed");
    return 0;
  }
  int64_t sz = mylang_ftell64(f);
  if (sz < 0 || mylang_fseek64(f, 0, SEEK_SET) != 0) {
    fclose(f);
    zip_set_err("zip: tell/seek failed");
    return 0;
  }
  size_t len = (size_t)sz;
  uint8_t* buf = (uint8_t*)malloc(len > 0 ? len : 1);
  if (!buf) {
    fclose(f);
    zip_set_err("zip: out of memory");
    return 0;
  }
  if (len > 0 && fread(buf, 1, len, f) != len) {
    fclose(f);
    free(buf);
    zip_set_errf("zip: failed reading '%s'", disk_path);
    return 0;
  }
  fclose(f);
  int64_t mt = zip_file_mtime(disk_path);
  int ok = mylang_zip_writer_add_bytes(p, archive_name, buf, len, mt);
  free(buf);
  return ok;
}

static int zip_add_dir_rec(void* w, const char* dir_path, const char* prefix,
                           int* added) {
  size_t dlen = strlen(dir_path);
  size_t plen = prefix ? strlen(prefix) : 0;

#ifdef _WIN32
  size_t pat_len = dlen + 4;
  char* pat = (char*)malloc(pat_len);
  if (!pat) return 0;
  snprintf(pat, pat_len, "%s/*", dir_path);
  wchar_t* wpat = mylang_fs_utf8_to_wide(pat);
  free(pat);
  if (!wpat) return 0;

  WIN32_FIND_DATAW ffd;
  HANDLE h = FindFirstFileW(wpat, &ffd);
  free(wpat);
  if (h == INVALID_HANDLE_VALUE) {
    zip_set_errf("zip: cannot list directory '%s'", dir_path);
    return 0;
  }
  int ok = 1;
  do {
    if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0)
      continue;
    char* ename = mylang_fs_wide_to_utf8(ffd.cFileName);
    if (!ename) {
      ok = 0;
      break;
    }
    size_t elen = strlen(ename);
    char* child_disk = (char*)malloc(dlen + 1 + elen + 2);
    char* child_arc = (char*)malloc(plen + 1 + elen + 2);
    if (!child_disk || !child_arc) {
      free(child_disk);
      free(child_arc);
      ok = 0;
      break;
    }
    snprintf(child_disk, dlen + 1 + elen + 2, "%s/%s", dir_path, ename);
    if (plen > 0) {
      if (prefix[plen - 1] == '/')
        snprintf(child_arc, plen + 1 + elen + 2, "%s%s", prefix, ename);
      else
        snprintf(child_arc, plen + 1 + elen + 2, "%s/%s", prefix, ename);
    } else {
      memcpy(child_arc, ename, elen + 1);
    }

    if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      if (!zip_add_dir_rec(w, child_disk, child_arc, added)) ok = 0;
    } else {
      if (!mylang_zip_writer_add_file(w, child_arc, child_disk))
        ok = 0;
      else
        (*added)++;
    }
    free(child_disk);
    free(child_arc);
  } while (ok && FindNextFileW(h, &ffd));
  FindClose(h);
  return ok;
#else
  DIR* d = opendir(dir_path);
  if (!d) {
    zip_set_errf("zip: cannot open directory '%s'", dir_path);
    return 0;
  }
  int ok = 1;
  struct dirent* de;
  while (ok && (de = readdir(d)) != NULL) {
    if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
    size_t elen = strlen(de->d_name);
    char* child_disk = (char*)malloc(dlen + 1 + elen + 2);
    char* child_arc = (char*)malloc(plen + 1 + elen + 2);
    if (!child_disk || !child_arc) {
      free(child_disk);
      free(child_arc);
      ok = 0;
      break;
    }
    snprintf(child_disk, dlen + 1 + elen + 2, "%s/%s", dir_path, de->d_name);
    if (plen > 0) {
      if (prefix[plen - 1] == '/')
        snprintf(child_arc, plen + 1 + elen + 2, "%s%s", prefix, de->d_name);
      else
        snprintf(child_arc, plen + 1 + elen + 2, "%s/%s", prefix, de->d_name);
    } else {
      memcpy(child_arc, de->d_name, elen + 1);
    }
    struct stat st;
    if (stat(child_disk, &st) == 0 && S_ISDIR(st.st_mode)) {
      if (!zip_add_dir_rec(w, child_disk, child_arc, added)) ok = 0;
    } else {
      if (!mylang_zip_writer_add_file(w, child_arc, child_disk))
        ok = 0;
      else
        (*added)++;
    }
    free(child_disk);
    free(child_arc);
  }
  closedir(d);
  return ok;
#endif
}

int mylang_zip_writer_add_dir(void* p, const char* dir_path,
                              const char* prefix) {
  if (!p || !dir_path || !*dir_path) {
    zip_set_err("zip: invalid add_dir arguments");
    return -1;
  }
  int added = 0;
  if (!zip_add_dir_rec(p, dir_path, prefix ? prefix : "", &added)) return -1;
  return added;
}

int mylang_zip_writer_copy_from(void* wp, void* ap, const char* exclude_name) {
  MylangZipWriter* w = (MylangZipWriter*)wp;
  MylangZipArchive* a = (MylangZipArchive*)ap;
  if (!w || !a) {
    zip_set_err("zip: null writer or archive");
    return -1;
  }
  char* ex_norm =
      (exclude_name && *exclude_name) ? zip_norm_entry_name(exclude_name) : NULL;
  int copied = 0;
  for (int i = 0; i < a->count; ++i) {
    const ZipCdEntry* src = &a->entries[i];
    if (ex_norm && strcmp(src->name, ex_norm) == 0) continue;
    const uint8_t* payload = NULL;
    if (!zip_locate_payload(a, src, &payload)) {
      free(ex_norm);
      return -1;
    }
    char* nm = zip_strdup_heap(src->name, strlen(src->name));
    if (!nm) {
      free(ex_norm);
      zip_set_err("zip: out of memory");
      return -1;
    }
    uint8_t* ccopy = NULL;
    if (src->comp_size > 0) {
      ccopy = (uint8_t*)malloc((size_t)src->comp_size);
      if (!ccopy) {
        free(nm);
        free(ex_norm);
        zip_set_err("zip: out of memory");
        return -1;
      }
      memcpy(ccopy, payload, (size_t)src->comp_size);
    }
    ZipWEntry* dst = zip_writer_upsert_slot(w, nm);
    if (!dst) {
      free(ccopy);
      free(ex_norm);
      zip_set_err("zip: out of memory");
      return -1;
    }
    dst->comp_data = ccopy;
    dst->comp_size = src->comp_size;
    dst->uncomp_size = src->uncomp_size;
    dst->crc32 = src->crc32;
    dst->method = src->method;
    dst->dos_time = src->dos_time;
    dst->dos_date = src->dos_date;
    dst->ext_attr = src->ext_attr;
    dst->is_dir = src->is_dir;
    if (src->comment && *src->comment) {
      dst->comment = zip_strdup_heap(src->comment, strlen(src->comment));
    }
    copied++;
  }
  free(ex_norm);
  return copied;
}

static int zip_writer_serialize(MylangZipWriter* w, ZipBuf* out) {
  if (!w) {
    zip_set_err("zip: null writer");
    return 0;
  }
  uint32_t* offsets = NULL;
  if (w->count > 0) {
    offsets = (uint32_t*)calloc((size_t)w->count, sizeof(uint32_t));
    if (!offsets) {
      zip_set_err("zip: out of memory");
      return 0;
    }
  }

  /* 1. Local File Headers + compressed payloads */
  for (int i = 0; i < w->count; ++i) {
    const ZipWEntry* e = &w->entries[i];
    offsets[i] = (uint32_t)out->len;
    size_t nlen = strlen(e->name);
    if (!zip_buf_put32(out, 0x04034B50u) ||   /* signature */
        !zip_buf_put16(out, 20) ||            /* version needed 2.0 */
        !zip_buf_put16(out, 0x0800u) ||       /* UTF-8 flag (bit 11) */
        !zip_buf_put16(out, e->method) ||     /* compression method */
        !zip_buf_put16(out, e->dos_time) ||   /* mod time */
        !zip_buf_put16(out, e->dos_date) ||   /* mod date */
        !zip_buf_put32(out, e->crc32) ||      /* CRC-32 */
        !zip_buf_put32(out, e->comp_size) ||  /* compressed size */
        !zip_buf_put32(out, e->uncomp_size) ||/* uncompressed size */
        !zip_buf_put16(out, (uint16_t)nlen) ||/* filename length */
        !zip_buf_put16(out, 0) ||             /* extra length */
        !zip_buf_append(out, e->name, nlen) ||
        !zip_buf_append(out, e->comp_data, (size_t)e->comp_size)) {
      free(offsets);
      zip_set_err("zip: out of memory");
      return 0;
    }
  }

  /* 2. Central Directory */
  uint32_t cd_start = (uint32_t)out->len;
  for (int i = 0; i < w->count; ++i) {
    const ZipWEntry* e = &w->entries[i];
    size_t nlen = strlen(e->name);
    size_t clen = e->comment ? strlen(e->comment) : 0;
    if (!zip_buf_put32(out, 0x02014B50u) ||   /* signature */
        !zip_buf_put16(out, 20) ||            /* version made by */
        !zip_buf_put16(out, 20) ||            /* version needed */
        !zip_buf_put16(out, 0x0800u) ||       /* UTF-8 flag */
        !zip_buf_put16(out, e->method) ||
        !zip_buf_put16(out, e->dos_time) ||
        !zip_buf_put16(out, e->dos_date) ||
        !zip_buf_put32(out, e->crc32) ||
        !zip_buf_put32(out, e->comp_size) ||
        !zip_buf_put32(out, e->uncomp_size) ||
        !zip_buf_put16(out, (uint16_t)nlen) ||
        !zip_buf_put16(out, 0) ||             /* extra length */
        !zip_buf_put16(out, (uint16_t)clen) ||/* comment length */
        !zip_buf_put16(out, 0) ||             /* disk number */
        !zip_buf_put16(out, 0) ||             /* internal attrs */
        !zip_buf_put32(out, e->ext_attr) ||   /* external attrs */
        !zip_buf_put32(out, offsets[i]) ||    /* local header offset */
        !zip_buf_append(out, e->name, nlen) ||
        (clen > 0 && !zip_buf_append(out, e->comment, clen))) {
      free(offsets);
      zip_set_err("zip: out of memory");
      return 0;
    }
  }
  uint32_t cd_size = (uint32_t)out->len - cd_start;
  free(offsets);

  /* 3. End of Central Directory */
  size_t acomment_len = w->comment ? strlen(w->comment) : 0;
  if (acomment_len > 65535) acomment_len = 65535;
  if (!zip_buf_put32(out, 0x06054B50u) ||
      !zip_buf_put16(out, 0) ||
      !zip_buf_put16(out, 0) ||
      !zip_buf_put16(out, (uint16_t)w->count) ||
      !zip_buf_put16(out, (uint16_t)w->count) ||
      !zip_buf_put32(out, cd_size) ||
      !zip_buf_put32(out, cd_start) ||
      !zip_buf_put16(out, (uint16_t)acomment_len) ||
      (acomment_len > 0 && !zip_buf_append(out, w->comment, acomment_len))) {
    zip_set_err("zip: out of memory");
    return 0;
  }
  return 1;
}

uint8_t* mylang_zip_writer_to_bytes(void* p, size_t* out_len) {
  if (out_len) *out_len = 0;
  MylangZipWriter* w = (MylangZipWriter*)p;
  ZipBuf buf = {0};
  if (!zip_writer_serialize(w, &buf)) {
    free(buf.data);
    return NULL;
  }
  uint8_t* res = (uint8_t*)mylang_alloc(buf.len > 0 ? buf.len : 1);
  if (!res) exit(1);
  if (buf.len > 0) memcpy(res, buf.data, buf.len);
  if (out_len) *out_len = buf.len;
  free(buf.data);
  return res;
}

const char* mylang_zip_substr(const char* s, int start, int end_i) {
  if (!s) return zip_strdup_gc("", 0);
  int n = (int)strlen(s);
  if (start < 0) start = 0;
  if (end_i > n) end_i = n;
  if (end_i <= start) return zip_strdup_gc("", 0);
  return zip_strdup_gc(s + start, (size_t)(end_i - start));
}

int mylang_zip_writer_save(void* p, const char* path) {
  if (!p || !path || !*path) {
    zip_set_err("zip: invalid save path");
    return 0;
  }
  MylangZipWriter* w = (MylangZipWriter*)p;
  ZipBuf buf = {0};
  if (!zip_writer_serialize(w, &buf)) {
    free(buf.data);
    return 0;
  }
  mylang_fs_mkdir_p_parent(path);
  FILE* f = zip_fopen(path, "wb");
  if (!f) {
    free(buf.data);
    zip_set_errf("zip: cannot write '%s'", path);
    return 0;
  }
  int ok = (buf.len == 0 || fwrite(buf.data, 1, buf.len, f) == buf.len) ? 1 : 0;
  fclose(f);
  free(buf.data);
  if (!ok) zip_set_errf("zip: write failed for '%s'", path);
  return ok;
}
