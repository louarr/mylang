/* Portable SHA-256, HMAC-SHA256, CRC32, FNV-1a, Hex, Base64/Base64URL, CSPRNG, and UUID v4 (included by mylang_rt.c). */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

static char g_crypto_err[256] = {0};

const char* mylang_crypto_last_error(void) { return g_crypto_err; }

static void crypto_set_err(const char* msg) {
  if (!msg) msg = "crypto error";
  snprintf(g_crypto_err, sizeof(g_crypto_err), "%s", msg);
}

static char* crypto_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

/* ---- SHA-256 (FIPS 180-4) ---- */

typedef struct {
  uint32_t state[8];
  uint64_t bitlen;
  uint8_t data[64];
  size_t datalen;
} Sha256Ctx;

static inline uint32_t sha_rotr(uint32_t x, uint32_t n) {
  return (x >> n) | (x << (32 - n));
}

static void sha256_transform(Sha256Ctx* ctx, const uint8_t block[64]) {
  static const uint32_t k[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
      0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
      0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
      0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
      0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
      0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
      0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
      0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
      0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
      0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
      0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
      0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
  uint32_t m[64];
  for (int i = 0; i < 16; ++i) {
    m[i] = ((uint32_t)block[i * 4] << 24) |
           ((uint32_t)block[i * 4 + 1] << 16) |
           ((uint32_t)block[i * 4 + 2] << 8) |
           ((uint32_t)block[i * 4 + 3]);
  }
  for (int i = 16; i < 64; ++i) {
    uint32_t s0 =
        sha_rotr(m[i - 15], 7) ^ sha_rotr(m[i - 15], 18) ^ (m[i - 15] >> 3);
    uint32_t s1 =
        sha_rotr(m[i - 2], 17) ^ sha_rotr(m[i - 2], 19) ^ (m[i - 2] >> 10);
    m[i] = m[i - 16] + s0 + m[i - 7] + s1;
  }

  uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2],
           d = ctx->state[3];
  uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6],
           h = ctx->state[7];

  for (int i = 0; i < 64; ++i) {
    uint32_t S1 = sha_rotr(e, 6) ^ sha_rotr(e, 11) ^ sha_rotr(e, 25);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t temp1 = h + S1 + ch + k[i] + m[i];
    uint32_t S0 = sha_rotr(a, 2) ^ sha_rotr(a, 13) ^ sha_rotr(a, 22);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t temp2 = S0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + temp1;
    d = c;
    c = b;
    b = a;
    a = temp1 + temp2;
  }

  ctx->state[0] += a;
  ctx->state[1] += b;
  ctx->state[2] += c;
  ctx->state[3] += d;
  ctx->state[4] += e;
  ctx->state[5] += f;
  ctx->state[6] += g;
  ctx->state[7] += h;
}

static void sha256_init(Sha256Ctx* ctx) {
  ctx->datalen = 0;
  ctx->bitlen = 0;
  ctx->state[0] = 0x6a09e667u;
  ctx->state[1] = 0xbb67ae85u;
  ctx->state[2] = 0x3c6ef372u;
  ctx->state[3] = 0xa54ff53au;
  ctx->state[4] = 0x510e527fu;
  ctx->state[5] = 0x9b05688cu;
  ctx->state[6] = 0x1f83d9abu;
  ctx->state[7] = 0x5be0cd19u;
}

static void sha256_update(Sha256Ctx* ctx, const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    ctx->data[ctx->datalen++] = data[i];
    if (ctx->datalen == 64) {
      sha256_transform(ctx, ctx->data);
      ctx->bitlen += 512;
      ctx->datalen = 0;
    }
  }
}

static void sha256_final(Sha256Ctx* ctx, uint8_t hash[32]) {
  size_t i = ctx->datalen;
  if (ctx->datalen < 56) {
    ctx->data[i++] = 0x80;
    while (i < 56) ctx->data[i++] = 0x00;
  } else {
    ctx->data[i++] = 0x80;
    while (i < 64) ctx->data[i++] = 0x00;
    sha256_transform(ctx, ctx->data);
    memset(ctx->data, 0, 56);
  }
  ctx->bitlen += (uint64_t)ctx->datalen * 8ULL;
  for (int j = 0; j < 8; ++j) {
    ctx->data[63 - j] = (uint8_t)((ctx->bitlen >> (j * 8)) & 0xFFu);
  }
  sha256_transform(ctx, ctx->data);
  for (int j = 0; j < 8; ++j) {
    hash[j * 4] = (uint8_t)((ctx->state[j] >> 24) & 0xFFu);
    hash[j * 4 + 1] = (uint8_t)((ctx->state[j] >> 16) & 0xFFu);
    hash[j * 4 + 2] = (uint8_t)((ctx->state[j] >> 8) & 0xFFu);
    hash[j * 4 + 3] = (uint8_t)(ctx->state[j] & 0xFFu);
  }
}

static char* bytes_to_hex_lower(const uint8_t* bytes, size_t len) {
  static const char hex[] = "0123456789abcdef";
  char* out = (char*)mylang_alloc(len * 2 + 1);
  if (!out) exit(1);
  for (size_t i = 0; i < len; ++i) {
    out[i * 2] = hex[(bytes[i] >> 4) & 0xF];
    out[i * 2 + 1] = hex[bytes[i] & 0xF];
  }
  out[len * 2] = '\0';
  return out;
}

char* mylang_crypto_sha256(const char* s) {
  if (!s) s = "";
  Sha256Ctx ctx;
  uint8_t digest[32];
  sha256_init(&ctx);
  sha256_update(&ctx, (const uint8_t*)s, strlen(s));
  sha256_final(&ctx, digest);
  return bytes_to_hex_lower(digest, 32);
}

char* mylang_crypto_sha256_file(const char* path) {
  g_crypto_err[0] = '\0';
  if (!path || !path[0]) {
    crypto_set_err("empty file path");
    return NULL;
  }
  FILE* fp = fopen(path, "rb");
  if (!fp) {
    snprintf(g_crypto_err, sizeof(g_crypto_err), "cannot open '%s': %s", path,
             strerror(errno));
    return NULL;
  }
  Sha256Ctx ctx;
  sha256_init(&ctx);
  uint8_t buf[8192];
  for (;;) {
    size_t got = fread(buf, 1, sizeof(buf), fp);
    if (got > 0) sha256_update(&ctx, buf, got);
    if (got < sizeof(buf)) {
      if (ferror(fp)) {
        snprintf(g_crypto_err, sizeof(g_crypto_err), "read error on '%s'", path);
        fclose(fp);
        return NULL;
      }
      break;
    }
  }
  fclose(fp);
  uint8_t digest[32];
  sha256_final(&ctx, digest);
  return bytes_to_hex_lower(digest, 32);
}

char* mylang_crypto_hmac_sha256(const char* key, const char* data) {
  if (!key) key = "";
  if (!data) data = "";
  size_t klen = strlen(key);
  uint8_t kblock[64];
  memset(kblock, 0, sizeof(kblock));
  if (klen > 64) {
    Sha256Ctx kctx;
    sha256_init(&kctx);
    sha256_update(&kctx, (const uint8_t*)key, klen);
    sha256_final(&kctx, kblock);
  } else {
    memcpy(kblock, key, klen);
  }

  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; ++i) {
    ipad[i] = kblock[i] ^ 0x36u;
    opad[i] = kblock[i] ^ 0x5cu;
  }

  uint8_t inner[32], outer[32];
  Sha256Ctx ctx;
  sha256_init(&ctx);
  sha256_update(&ctx, ipad, 64);
  sha256_update(&ctx, (const uint8_t*)data, strlen(data));
  sha256_final(&ctx, inner);

  sha256_init(&ctx);
  sha256_update(&ctx, opad, 64);
  sha256_update(&ctx, inner, 32);
  sha256_final(&ctx, outer);
  return bytes_to_hex_lower(outer, 32);
}

/* ---- CRC32 & FNV-1a ---- */

int64_t mylang_crypto_crc32(const char* s) {
  if (!s) s = "";
  uint32_t crc = 0xFFFFFFFFu;
  for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
    crc ^= (uint32_t)(*p);
    for (int b = 0; b < 8; ++b) {
      uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
      crc = (crc >> 1) ^ (0xEDB88320u & mask);
    }
  }
  return (int64_t)(~crc);
}

int64_t mylang_crypto_fnv1a64(const char* s) {
  if (!s) s = "";
  uint64_t h = 14695981039346656037ULL;
  for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
    h ^= (uint64_t)(*p);
    h *= 1099511628211ULL;
  }
  return (int64_t)h;
}

int32_t mylang_crypto_constant_time_eq(const char* a, const char* b) {
  if (!a) a = "";
  if (!b) b = "";
  size_t la = strlen(a);
  size_t lb = strlen(b);
  size_t maxl = la > lb ? la : lb;
  uint8_t diff = (uint8_t)(la ^ lb);
  for (size_t i = 0; i < maxl; ++i) {
    uint8_t ca = (i < la) ? (uint8_t)a[i] : 0;
    uint8_t cb = (i < lb) ? (uint8_t)b[i] : 0;
    diff |= (uint8_t)(ca ^ cb);
  }
  return diff == 0 ? 1 : 0;
}

/* ---- Hex & Base64 / Base64URL ---- */

char* mylang_crypto_hex_encode(const char* s) {
  if (!s) s = "";
  return bytes_to_hex_lower((const uint8_t*)s, strlen(s));
}

static int crypto_hex_val(unsigned char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

char* mylang_crypto_hex_decode(const char* hex) {
  g_crypto_err[0] = '\0';
  if (!hex) hex = "";
  size_t n = strlen(hex);
  if ((n & 1u) != 0) {
    crypto_set_err("hex string must have even length");
    return NULL;
  }
  char* out = (char*)mylang_alloc(n / 2 + 1);
  if (!out) exit(1);
  for (size_t i = 0; i < n / 2; ++i) {
    int hi = crypto_hex_val((unsigned char)hex[i * 2]);
    int lo = crypto_hex_val((unsigned char)hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) {
      mylang_free(out);
      crypto_set_err("invalid hex character");
      return NULL;
    }
    out[i] = (char)((hi << 4) | lo);
  }
  out[n / 2] = '\0';
  return out;
}

static char* b64_encode_impl(const uint8_t* data, size_t len, const char* alpha,
                             int pad) {
  size_t out_cap = ((len + 2) / 3) * 4 + 1;
  char* out = (char*)mylang_alloc(out_cap);
  if (!out) exit(1);
  size_t j = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t b0 = data[i];
    uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0;
    uint32_t b2 = (i + 2 < len) ? data[i + 2] : 0;
    uint32_t v = (b0 << 16) | (b1 << 8) | b2;
    out[j++] = alpha[(v >> 18) & 0x3F];
    out[j++] = alpha[(v >> 12) & 0x3F];
    if (i + 1 < len)
      out[j++] = alpha[(v >> 6) & 0x3F];
    else if (pad)
      out[j++] = '=';
    if (i + 2 < len)
      out[j++] = alpha[v & 0x3F];
    else if (pad)
      out[j++] = '=';
  }
  out[j] = '\0';
  return out;
}

char* mylang_crypto_base64_encode(const char* s) {
  if (!s) s = "";
  static const char kStd[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  return b64_encode_impl((const uint8_t*)s, strlen(s), kStd, 1);
}

char* mylang_crypto_base64url_encode(const char* s) {
  if (!s) s = "";
  static const char kUrl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  return b64_encode_impl((const uint8_t*)s, strlen(s), kUrl, 0);
}

static int b64_val(unsigned char c, int url_safe) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (!url_safe) {
    if (c == '+') return 62;
    if (c == '/') return 63;
  } else {
    if (c == '-') return 62;
    if (c == '_') return 63;
  }
  return -1;
}

static char* b64_decode_impl(const char* s, int url_safe) {
  g_crypto_err[0] = '\0';
  if (!s) s = "";
  size_t n = strlen(s);
  while (n > 0 && s[n - 1] == '=') n--;
  if ((n % 4) == 1) {
    crypto_set_err("invalid base64 length");
    return NULL;
  }
  size_t out_cap = (n * 3) / 4 + 4;
  char* out = (char*)mylang_alloc(out_cap);
  if (!out) exit(1);
  size_t i = 0, j = 0;
  while (i + 4 <= n) {
    int a = b64_val((unsigned char)s[i], url_safe);
    int b = b64_val((unsigned char)s[i + 1], url_safe);
    int c = b64_val((unsigned char)s[i + 2], url_safe);
    int d = b64_val((unsigned char)s[i + 3], url_safe);
    if (a < 0 || b < 0 || c < 0 || d < 0) {
      mylang_free(out);
      crypto_set_err("invalid base64 character");
      return NULL;
    }
    uint32_t v =
        ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6) | (uint32_t)d;
    out[j++] = (char)((v >> 16) & 0xFF);
    out[j++] = (char)((v >> 8) & 0xFF);
    out[j++] = (char)(v & 0xFF);
    i += 4;
  }
  size_t rem = n - i;
  if (rem == 2) {
    int a = b64_val((unsigned char)s[i], url_safe);
    int b = b64_val((unsigned char)s[i + 1], url_safe);
    if (a < 0 || b < 0) {
      mylang_free(out);
      crypto_set_err("invalid base64 character");
      return NULL;
    }
    uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12);
    out[j++] = (char)((v >> 16) & 0xFF);
  } else if (rem == 3) {
    int a = b64_val((unsigned char)s[i], url_safe);
    int b = b64_val((unsigned char)s[i + 1], url_safe);
    int c = b64_val((unsigned char)s[i + 2], url_safe);
    if (a < 0 || b < 0 || c < 0) {
      mylang_free(out);
      crypto_set_err("invalid base64 character");
      return NULL;
    }
    uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6);
    out[j++] = (char)((v >> 16) & 0xFF);
    out[j++] = (char)((v >> 8) & 0xFF);
  }
  out[j] = '\0';
  return out;
}

char* mylang_crypto_base64_decode(const char* s) {
  return b64_decode_impl(s, 0);
}

char* mylang_crypto_base64url_decode(const char* s) {
  return b64_decode_impl(s, 1);
}

/* ---- OS CSPRNG & UUID v4 ---- */

static int crypto_random_bytes(uint8_t* buf, size_t n) {
  if (n == 0) return 1;
#ifdef _WIN32
  typedef BOOLEAN(WINAPI * RtlGenRandomFn)(PVOID, ULONG);
  static RtlGenRandomFn fn = NULL;
  if (!fn) {
    HMODULE mod = LoadLibraryA("advapi32.dll");
    if (mod) fn = (RtlGenRandomFn)(void*)GetProcAddress(mod, "SystemFunction036");
  }
  if (!fn || !fn((PVOID)buf, (ULONG)n)) {
    crypto_set_err("OS CSPRNG unavailable");
    return 0;
  }
  return 1;
#else
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd < 0) {
    crypto_set_err("cannot open /dev/urandom");
    return 0;
  }
  size_t off = 0;
  while (off < n) {
    ssize_t r = read(fd, buf + off, n - off);
    if (r < 0) {
      if (errno == EINTR) continue;
      close(fd);
      crypto_set_err("read failed on /dev/urandom");
      return 0;
    }
    if (r == 0) break;
    off += (size_t)r;
  }
  close(fd);
  if (off < n) {
    crypto_set_err("short read from /dev/urandom");
    return 0;
  }
  return 1;
#endif
}

char* mylang_crypto_random_hex(int32_t num_bytes) {
  if (num_bytes <= 0) return crypto_strdup_n("", 0);
  if (num_bytes > 4096) num_bytes = 4096;
  uint8_t* buf = (uint8_t*)mylang_alloc((size_t)num_bytes);
  if (!buf) exit(1);
  if (!crypto_random_bytes(buf, (size_t)num_bytes)) {
    mylang_free(buf);
    return crypto_strdup_n("", 0);
  }
  char* hex = bytes_to_hex_lower(buf, (size_t)num_bytes);
  mylang_free(buf);
  return hex;
}

char* mylang_crypto_random_token(int32_t num_bytes) {
  if (num_bytes <= 0) return crypto_strdup_n("", 0);
  if (num_bytes > 4096) num_bytes = 4096;
  uint8_t* buf = (uint8_t*)mylang_alloc((size_t)num_bytes);
  if (!buf) exit(1);
  if (!crypto_random_bytes(buf, (size_t)num_bytes)) {
    mylang_free(buf);
    return crypto_strdup_n("", 0);
  }
  static const char kUrl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  char* tok = b64_encode_impl(buf, (size_t)num_bytes, kUrl, 0);
  mylang_free(buf);
  return tok;
}

int64_t mylang_crypto_random_u64(void) {
  uint64_t v = 0;
  crypto_random_bytes((uint8_t*)&v, sizeof(v));
  return (int64_t)v;
}

char* mylang_crypto_uuid_v4(void) {
  uint8_t b[16];
  if (!crypto_random_bytes(b, sizeof(b))) {
    memset(b, 0, sizeof(b));
  }
  b[6] = (uint8_t)((b[6] & 0x0Fu) | 0x40u); /* version 4 */
  b[8] = (uint8_t)((b[8] & 0x3Fu) | 0x80u); /* variant RFC 4122 */
  char* out = (char*)mylang_alloc(37);
  if (!out) exit(1);
  snprintf(out, 37,
           "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10],
           b[11], b[12], b[13], b[14], b[15]);
  return out;
}

#ifdef _WIN32
typedef BOOL(WINAPI* FnCryptProtectData)(DATA_BLOB*, LPCWSTR, DATA_BLOB*, PVOID,
                                         CRYPTPROTECT_PROMPTSTRUCT*, DWORD,
                                         DATA_BLOB*);
typedef BOOL(WINAPI* FnCryptUnprotectData)(DATA_BLOB*, LPWSTR*, DATA_BLOB*,
                                           PVOID, CRYPTPROTECT_PROMPTSTRUCT*,
                                           DWORD, DATA_BLOB*);

static uint8_t* dpapi_b64_decode(const char* s, size_t* out_len) {
  *out_len = 0;
  if (!s) return NULL;
  size_t n = strlen(s);
  while (n > 0 && s[n - 1] == '=') n--;
  if ((n % 4) == 1) return NULL;
  size_t cap = (n * 3) / 4 + 4;
  uint8_t* out = (uint8_t*)mylang_alloc(cap);
  if (!out) exit(1);
  size_t i = 0, j = 0;
  while (i + 4 <= n) {
    int a = b64_val((unsigned char)s[i], 0);
    int b = b64_val((unsigned char)s[i + 1], 0);
    int c = b64_val((unsigned char)s[i + 2], 0);
    int d = b64_val((unsigned char)s[i + 3], 0);
    if (a < 0 || b < 0 || c < 0 || d < 0) {
      mylang_free(out);
      return NULL;
    }
    uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6) |
                 (uint32_t)d;
    out[j++] = (uint8_t)((v >> 16) & 0xFF);
    out[j++] = (uint8_t)((v >> 8) & 0xFF);
    out[j++] = (uint8_t)(v & 0xFF);
    i += 4;
  }
  size_t rem = n - i;
  if (rem == 2) {
    int a = b64_val((unsigned char)s[i], 0);
    int b = b64_val((unsigned char)s[i + 1], 0);
    if (a < 0 || b < 0) {
      mylang_free(out);
      return NULL;
    }
    uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12);
    out[j++] = (uint8_t)((v >> 16) & 0xFF);
  } else if (rem == 3) {
    int a = b64_val((unsigned char)s[i], 0);
    int b = b64_val((unsigned char)s[i + 1], 0);
    int c = b64_val((unsigned char)s[i + 2], 0);
    if (a < 0 || b < 0 || c < 0) {
      mylang_free(out);
      return NULL;
    }
    uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6);
    out[j++] = (uint8_t)((v >> 16) & 0xFF);
    out[j++] = (uint8_t)((v >> 8) & 0xFF);
  }
  *out_len = j;
  return out;
}
#endif

char* mylang_crypto_dpapi_protect(const char* s) {
  g_crypto_err[0] = '\0';
  if (!s || !s[0]) return crypto_strdup_n("", 0);
#ifdef _WIN32
  HMODULE mod = LoadLibraryA("crypt32.dll");
  if (!mod) {
    crypto_set_err("LoadLibraryA(crypt32.dll) failed");
    return crypto_strdup_n(s, strlen(s));
  }
  FnCryptProtectData fn =
      (FnCryptProtectData)(void*)GetProcAddress(mod, "CryptProtectData");
  if (!fn) {
    FreeLibrary(mod);
    crypto_set_err("CryptProtectData not found");
    return crypto_strdup_n(s, strlen(s));
  }
  DATA_BLOB in_blob;
  in_blob.pbData = (BYTE*)s;
  in_blob.cbData = (DWORD)strlen(s);
  DATA_BLOB out_blob;
  out_blob.pbData = NULL;
  out_blob.cbData = 0;
  BOOL ok = fn(&in_blob, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN,
               &out_blob);
  FreeLibrary(mod);
  if (!ok || !out_blob.pbData) {
    crypto_set_err("CryptProtectData failed");
    return crypto_strdup_n(s, strlen(s));
  }
  static const char kStd[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char* b64 = b64_encode_impl(out_blob.pbData, (size_t)out_blob.cbData, kStd, 1);
  LocalFree(out_blob.pbData);
  size_t blen = strlen(b64);
  char* res = (char*)mylang_alloc(6 + blen + 1);
  if (!res) exit(1);
  memcpy(res, "dpapi:", 6);
  memcpy(res + 6, b64, blen + 1);
  mylang_free(b64);
  return res;
#else
  return crypto_strdup_n(s, strlen(s));
#endif
}

char* mylang_crypto_dpapi_unprotect(const char* s) {
  g_crypto_err[0] = '\0';
  if (!s || !s[0]) return crypto_strdup_n("", 0);
  if (strncmp(s, "dpapi:", 6) != 0) {
    return crypto_strdup_n(s, strlen(s));
  }
#ifdef _WIN32
  size_t raw_len = 0;
  uint8_t* raw = dpapi_b64_decode(s + 6, &raw_len);
  if (!raw || raw_len == 0) {
    if (raw) mylang_free(raw);
    crypto_set_err("invalid dpapi base64 payload");
    return crypto_strdup_n("", 0);
  }
  HMODULE mod = LoadLibraryA("crypt32.dll");
  if (!mod) {
    mylang_free(raw);
    crypto_set_err("LoadLibraryA(crypt32.dll) failed");
    return crypto_strdup_n("", 0);
  }
  FnCryptUnprotectData fn =
      (FnCryptUnprotectData)(void*)GetProcAddress(mod, "CryptUnprotectData");
  if (!fn) {
    FreeLibrary(mod);
    mylang_free(raw);
    crypto_set_err("CryptUnprotectData not found");
    return crypto_strdup_n("", 0);
  }
  DATA_BLOB in_blob;
  in_blob.pbData = (BYTE*)raw;
  in_blob.cbData = (DWORD)raw_len;
  DATA_BLOB out_blob;
  out_blob.pbData = NULL;
  out_blob.cbData = 0;
  BOOL ok = fn(&in_blob, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN,
               &out_blob);
  FreeLibrary(mod);
  mylang_free(raw);
  if (!ok || !out_blob.pbData) {
    crypto_set_err("CryptUnprotectData failed");
    return crypto_strdup_n("", 0);
  }
  char* plain = crypto_strdup_n((const char*)out_blob.pbData, (size_t)out_blob.cbData);
  LocalFree(out_blob.pbData);
  return plain;
#else
  return crypto_strdup_n(s, strlen(s));
#endif
}
