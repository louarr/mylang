/* RFC 5322 / MIME parser, RFC 2047 header codec, Quoted-Printable/Base64, multipart tree, and email builder (included by mylang_rt.c). */

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#if defined(_MSC_VER)
#define MYLANG_MIME_TLS_THREAD __declspec(thread)
#else
#define MYLANG_MIME_TLS_THREAD _Thread_local
#endif
#else
#define MYLANG_MIME_TLS_THREAD _Thread_local
#endif

static MYLANG_MIME_TLS_THREAD char g_mime_err[256] = {0};

static void mime_set_err(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_mime_err, sizeof(g_mime_err), fmt, ap);
  va_end(ap);
}

const char* mylang_mime_last_error(void) { return g_mime_err; }

static char* mime_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* mime_strdup(const char* s) {
  if (!s) return mime_strdup_n("", 0);
  return mime_strdup_n(s, strlen(s));
}

static int mime_strcasecmp(const char* a, const char* b) {
  if (!a) a = "";
  if (!b) b = "";
  while (*a && *b) {
    int ca = tolower((unsigned char)*a++);
    int cb = tolower((unsigned char)*b++);
    if (ca != cb) return ca - cb;
  }
  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int mime_strncasecmp(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    int ca = tolower((unsigned char)a[i]);
    int cb = tolower((unsigned char)b[i]);
    if (ca != cb || ca == 0) return ca - cb;
  }
  return 0;
}

typedef struct {
  uint8_t* data;
  size_t len;
  size_t cap;
} MimeBuf;

static void mbuf_init(MimeBuf* b, size_t cap) {
  b->cap = cap < 64 ? 64 : cap;
  b->len = 0;
  b->data = (uint8_t*)mylang_alloc(b->cap);
  if (!b->data) exit(1);
  b->data[0] = 0;
}

static void mbuf_reserve(MimeBuf* b, size_t extra) {
  if (b->len + extra + 1 <= b->cap) return;
  size_t ncap = b->cap * 2;
  while (ncap < b->len + extra + 1) ncap *= 2;
  uint8_t* nd = (uint8_t*)mylang_alloc(ncap);
  if (!nd) exit(1);
  if (b->len > 0) memcpy(nd, b->data, b->len);
  nd[b->len] = 0;
  mylang_free(b->data);
  b->data = nd;
  b->cap = ncap;
}

static void mbuf_putc(MimeBuf* b, uint8_t c) {
  mbuf_reserve(b, 1);
  b->data[b->len++] = c;
  b->data[b->len] = 0;
}

static void mbuf_putn(MimeBuf* b, const void* s, size_t n) {
  if (n == 0) return;
  mbuf_reserve(b, n);
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = 0;
}

static void mbuf_puts(MimeBuf* b, const char* s) {
  if (!s) return;
  mbuf_putn(b, s, strlen(s));
}

/* ---- Base64 & Quoted-Printable codecs ---- */

static int mime_hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

static int mime_b64_val(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
  if (c >= '0' && c <= '9') return 52 + (c - '0');
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static void mime_b64_decode_into(const char* s, size_t n, MimeBuf* out) {
  uint32_t acc = 0;
  int bits = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '=') break;
    int v = mime_b64_val(c);
    if (v < 0) continue; /* ignore whitespace / line breaks */
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      mbuf_putc(out, (uint8_t)((acc >> bits) & 0xFF));
    }
  }
}

static void mime_b64_encode_into(const uint8_t* data, size_t n, int wrap_76, MimeBuf* out) {
  static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int col = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t b0 = data[i];
    uint32_t b1 = (i + 1 < n) ? data[i + 1] : 0;
    uint32_t b2 = (i + 2 < n) ? data[i + 2] : 0;
    uint32_t tri = (b0 << 16) | (b1 << 8) | b2;
    char quad[4];
    quad[0] = kTbl[(tri >> 18) & 63];
    quad[1] = kTbl[(tri >> 12) & 63];
    quad[2] = (i + 1 < n) ? kTbl[(tri >> 6) & 63] : '=';
    quad[3] = (i + 2 < n) ? kTbl[tri & 63] : '=';
    for (int k = 0; k < 4; ++k) {
      if (wrap_76 && col >= 76) {
        mbuf_puts(out, "\r\n");
        col = 0;
      }
      mbuf_putc(out, (uint8_t)quad[k]);
      col++;
    }
  }
}

static void mime_qp_decode_into(const char* s, size_t n, int q_header_mode, MimeBuf* out) {
  size_t i = 0;
  while (i < n) {
    char c = s[i];
    if (q_header_mode && c == '_') {
      mbuf_putc(out, ' ');
      i++;
    } else if (c == '=') {
      if (!q_header_mode && i + 1 < n && s[i + 1] == '\n') {
        i += 2; /* soft line break LF */
      } else if (!q_header_mode && i + 2 < n && s[i + 1] == '\r' && s[i + 2] == '\n') {
        i += 3; /* soft line break CRLF */
      } else if (i + 2 < n && mime_hex(s[i + 1]) >= 0 && mime_hex(s[i + 2]) >= 0) {
        uint8_t byte = (uint8_t)((mime_hex(s[i + 1]) << 4) | mime_hex(s[i + 2]));
        mbuf_putc(out, byte);
        i += 3;
      } else {
        mbuf_putc(out, '=');
        i++;
      }
    } else {
      mbuf_putc(out, (uint8_t)c);
      i++;
    }
  }
}

static void mime_qp_encode_into(const uint8_t* data, size_t n, MimeBuf* out) {
  static const char kHex[] = "0123456789ABCDEF";
  int col = 0;
  for (size_t i = 0; i < n; ++i) {
    uint8_t c = data[i];
    if (c == '\r' && i + 1 < n && data[i + 1] == '\n') {
      mbuf_puts(out, "\r\n");
      col = 0;
      i++;
      continue;
    }
    if (c == '\n') {
      mbuf_puts(out, "\r\n");
      col = 0;
      continue;
    }
    int is_last_before_eol = (i + 1 == n || data[i + 1] == '\r' || data[i + 1] == '\n');
    int safe = (c >= 33 && c <= 126 && c != '=') || ((c == ' ' || c == '\t') && !is_last_before_eol);
    if (safe) {
      if (col >= 75) {
        mbuf_puts(out, "=\r\n");
        col = 0;
      }
      mbuf_putc(out, c);
      col++;
    } else {
      if (col >= 73) {
        mbuf_puts(out, "=\r\n");
        col = 0;
      }
      mbuf_putc(out, '=');
      mbuf_putc(out, (uint8_t)kHex[(c >> 4) & 0xF]);
      mbuf_putc(out, (uint8_t)kHex[c & 0xF]);
      col += 3;
    }
  }
}

void* mylang_mime_b64_decode_bytes(const char* s, int32_t* out_len) {
  if (out_len) *out_len = 0;
  if (!s) return NULL;
  MimeBuf b;
  mbuf_init(&b, strlen(s) * 3 / 4 + 8);
  mime_b64_decode_into(s, strlen(s), &b);
  if (out_len) *out_len = (int32_t)b.len;
  return b.data;
}

char* mylang_mime_b64_encode_bytes(const void* data, int32_t len, int32_t wrap_76) {
  MimeBuf b;
  mbuf_init(&b, len > 0 ? (size_t)len * 4 / 3 + 32 : 16);
  if (data && len > 0) mime_b64_encode_into((const uint8_t*)data, (size_t)len, wrap_76 ? 1 : 0, &b);
  return (char*)b.data;
}

char* mylang_mime_qp_decode(const char* s) {
  MimeBuf b;
  mbuf_init(&b, s ? strlen(s) + 8 : 8);
  if (s) mime_qp_decode_into(s, strlen(s), 0, &b);
  return (char*)b.data;
}

char* mylang_mime_qp_encode(const char* s) {
  MimeBuf b;
  mbuf_init(&b, s ? strlen(s) + 32 : 16);
  if (s) mime_qp_encode_into((const uint8_t*)s, strlen(s), &b);
  return (char*)b.data;
}

/* ---- Charset Transcoding to UTF-8 ---- */

static void mime_append_utf8_cp(MimeBuf* out, uint32_t cp) {
  if (cp < 0x80) {
    mbuf_putc(out, (uint8_t)cp);
  } else if (cp < 0x800) {
    mbuf_putc(out, (uint8_t)(0xC0 | (cp >> 6)));
    mbuf_putc(out, (uint8_t)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    mbuf_putc(out, (uint8_t)(0xE0 | (cp >> 12)));
    mbuf_putc(out, (uint8_t)(0x80 | ((cp >> 6) & 0x3F)));
    mbuf_putc(out, (uint8_t)(0x80 | (cp & 0x3F)));
  } else {
    mbuf_putc(out, (uint8_t)(0xF0 | (cp >> 18)));
    mbuf_putc(out, (uint8_t)(0x80 | ((cp >> 12) & 0x3F)));
    mbuf_putc(out, (uint8_t)(0x80 | ((cp >> 6) & 0x3F)));
    mbuf_putc(out, (uint8_t)(0x80 | (cp & 0x3F)));
  }
}

static void mime_transcode_to_utf8_into(const uint8_t* data, size_t len, const char* charset, MimeBuf* out) {
  if (!data || len == 0) return;
  if (!charset || !charset[0] ||
      mime_strcasecmp(charset, "utf-8") == 0 ||
      mime_strcasecmp(charset, "utf8") == 0 ||
      mime_strcasecmp(charset, "us-ascii") == 0 ||
      mime_strcasecmp(charset, "ascii") == 0) {
    mbuf_putn(out, data, len);
    return;
  }
  /* Portable ISO-8859-1 / Latin-1 */
  if (mime_strcasecmp(charset, "iso-8859-1") == 0 ||
      mime_strcasecmp(charset, "latin1") == 0 ||
      mime_strcasecmp(charset, "latin-1") == 0) {
    for (size_t i = 0; i < len; ++i) mime_append_utf8_cp(out, data[i]);
    return;
  }
  /* Portable Windows-1252 (CP1252) */
  if (mime_strcasecmp(charset, "windows-1252") == 0 ||
      mime_strcasecmp(charset, "cp1252") == 0) {
    static const uint16_t cp1252_hi[32] = {
      0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,
      0x02C6,0x2030,0x0160,0x2039,0x0152,0x008D,0x017D,0x008F,
      0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,
      0x02DC,0x2122,0x0161,0x203A,0x0153,0x009D,0x017E,0x0178
    };
    for (size_t i = 0; i < len; ++i) {
      uint8_t b = data[i];
      uint32_t cp = (b >= 0x80 && b <= 0x9F) ? cp1252_hi[b - 0x80] : b;
      mime_append_utf8_cp(out, cp);
    }
    return;
  }
#ifdef _WIN32
  unsigned int cp = 0;
  if (mime_strcasecmp(charset, "shift_jis") == 0 || mime_strcasecmp(charset, "shift-jis") == 0 ||
      mime_strcasecmp(charset, "sjis") == 0 || mime_strcasecmp(charset, "cp932") == 0) cp = 932;
  else if (mime_strcasecmp(charset, "iso-2022-jp") == 0) cp = 50220;
  else if (mime_strcasecmp(charset, "euc-jp") == 0) cp = 51932;
  else if (mime_strcasecmp(charset, "gbk") == 0 || mime_strcasecmp(charset, "gb2312") == 0) cp = 936;
  else if (mime_strcasecmp(charset, "gb18030") == 0) cp = 54936;
  else if (mime_strcasecmp(charset, "big5") == 0) cp = 950;
  else if (mime_strcasecmp(charset, "euc-kr") == 0 || mime_strcasecmp(charset, "ks_c_5601-1987") == 0) cp = 51949;
  else if (mime_strcasecmp(charset, "koi8-r") == 0) cp = 20866;
  else if (mime_strcasecmp(charset, "windows-1251") == 0 || mime_strcasecmp(charset, "cp1251") == 0) cp = 1251;
  else if (mime_strcasecmp(charset, "iso-8859-2") == 0) cp = 28592;
  else if (mime_strcasecmp(charset, "iso-8859-15") == 0) cp = 28605;
  if (cp != 0 && len <= 0x7FFFFFFF) {
    int wlen = MultiByteToWideChar(cp, 0, (const char*)data, (int)len, NULL, 0);
    if (wlen > 0) {
      wchar_t* wbuf = (wchar_t*)mylang_alloc((size_t)wlen * sizeof(wchar_t));
      if (!wbuf) exit(1);
      MultiByteToWideChar(cp, 0, (const char*)data, (int)len, wbuf, wlen);
      int ulen = WideCharToMultiByte(CP_UTF8, 0, wbuf, wlen, NULL, 0, NULL, NULL);
      if (ulen > 0) {
        char* ubuf = (char*)mylang_alloc((size_t)ulen);
        if (!ubuf) exit(1);
        WideCharToMultiByte(CP_UTF8, 0, wbuf, wlen, ubuf, ulen, NULL, NULL);
        mbuf_putn(out, ubuf, (size_t)ulen);
        mylang_free(ubuf);
        mylang_free(wbuf);
        return;
      }
      mylang_free(wbuf);
    }
  }
#endif
  mbuf_putn(out, data, len);
}

/* ---- RFC 2047 Encoded-Word Header Codec ---- */

char* mylang_mime_decode_header(const char* s) {
  MimeBuf out;
  mbuf_init(&out, s ? strlen(s) + 16 : 16);
  if (!s) return (char*)out.data;
  size_t n = strlen(s);
  size_t i = 0;
  int prev_was_ew = 0;

  while (i < n) {
    /* Look ahead across linear/folding whitespace to see if an encoded-word follows another encoded-word */
    size_t ws_start = i;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    if (i + 8 < n && s[i] == '=' && s[i + 1] == '?') {
      /* Parse =?charset?enc?text?= */
      size_t cs_start = i + 2;
      size_t p = cs_start;
      while (p < n && s[p] != '?' && s[p] != ' ' && s[p] != '\t') p++;
      if (p + 2 < n && s[p] == '?' && (s[p + 1] == 'B' || s[p + 1] == 'b' || s[p + 1] == 'Q' || s[p + 1] == 'q') && s[p + 2] == '?') {
        char enc = (char)toupper((unsigned char)s[p + 1]);
        size_t tstart = p + 3;
        size_t tend = tstart;
        while (tend + 1 < n && !(s[tend] == '?' && s[tend + 1] == '=')) tend++;
        if (tend + 1 < n && s[tend] == '?' && s[tend + 1] == '=') {
          if (!prev_was_ew && i > ws_start) {
            mbuf_putn(&out, s + ws_start, i - ws_start);
          }
          /* Strip optional RFC 2231 language tag after '*' in charset */
          size_t cs_len = p - cs_start;
          const char* star = (const char*)memchr(s + cs_start, '*', cs_len);
          if (star) cs_len = (size_t)(star - (s + cs_start));
          char* cs = mime_strdup_n(s + cs_start, cs_len);

          MimeBuf raw_dec;
          mbuf_init(&raw_dec, tend - tstart + 8);
          if (enc == 'B') {
            mime_b64_decode_into(s + tstart, tend - tstart, &raw_dec);
          } else {
            mime_qp_decode_into(s + tstart, tend - tstart, 1, &raw_dec);
          }
          mime_transcode_to_utf8_into(raw_dec.data, raw_dec.len, cs, &out);
          mylang_free(raw_dec.data);
          mylang_free(cs);

          i = tend + 2;
          prev_was_ew = 1;
          continue;
        }
      }
    }
    /* Not an encoded-word; emit skipped whitespace + current char */
    if (i > ws_start) mbuf_putn(&out, s + ws_start, i - ws_start);
    if (i < n) {
      mbuf_putc(&out, (uint8_t)s[i++]);
      prev_was_ew = 0;
    }
  }
  return (char*)out.data;
}

char* mylang_mime_encode_header(const char* s) {
  if (!s) return mime_strdup("");
  size_t n = strlen(s);
  int needs_enc = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x20 || c >= 0x7F) { needs_enc = 1; break; }
  }
  if (!needs_enc) return mime_strdup(s);
  MimeBuf out;
  mbuf_init(&out, n * 2 + 32);
  /* RFC 2047 §2: each encoded-word <= 75 chars; 36 raw bytes -> 48 b64 + 12 framing = 60 chars */
  size_t pos = 0;
  int first = 1;
  while (pos < n) {
    size_t chunk = n - pos;
    if (chunk > 36) {
      chunk = 36;
      /* Do not split in the middle of a UTF-8 multi-byte sequence */
      while (chunk > 1 && ((unsigned char)s[pos + chunk] & 0xC0) == 0x80) chunk--;
    }
    if (!first) mbuf_puts(&out, "\r\n ");
    mbuf_puts(&out, "=?UTF-8?B?");
    mime_b64_encode_into((const uint8_t*)(s + pos), chunk, 0, &out);
    mbuf_puts(&out, "?=");
    pos += chunk;
    first = 0;
  }
  return (char*)out.data;
}

/* Split comma-separated RFC 5322 address list into '\n'-delimited trimmed addresses */
char* mylang_mime_split_addresses(const char* hdr) {
  MimeBuf out;
  mbuf_init(&out, hdr ? strlen(hdr) + 16 : 16);
  if (!hdr) return (char*)out.data;
  size_t n = strlen(hdr);
  size_t start = 0;
  int in_quote = 0;
  int paren_depth = 0;
  int count = 0;

  for (size_t i = 0; i <= n; ++i) {
    char c = (i < n) ? hdr[i] : ',';
    if (i < n) {
      if (c == '\\' && in_quote && i + 1 < n) { i++; continue; }
      if (c == '"' && paren_depth == 0) { in_quote = !in_quote; continue; }
      if (!in_quote && c == '(') { paren_depth++; continue; }
      if (!in_quote && c == ')' && paren_depth > 0) { paren_depth--; continue; }
    }
    if (i == n || (!in_quote && paren_depth == 0 && c == ',')) {
      size_t a = start;
      size_t b = i;
      while (a < b && (hdr[a] == ' ' || hdr[a] == '\t' || hdr[a] == '\r' || hdr[a] == '\n')) a++;
      while (b > a && (hdr[b - 1] == ' ' || hdr[b - 1] == '\t' || hdr[b - 1] == '\r' || hdr[b - 1] == '\n')) b--;
      if (b > a) {
        if (count > 0) mbuf_putc(&out, '\n');
        mbuf_putn(&out, hdr + a, b - a);
        count++;
      }
      start = i + 1;
    }
  }
  return (char*)out.data;
}

/* Encode an address-list header (From/To/Cc/Bcc/Reply-To) keeping <addr@domain> raw ASCII */
static char* mime_encode_address_header(const char* hdr) {
  if (!hdr || !hdr[0]) return mime_strdup("");
  char* split = mylang_mime_split_addresses(hdr);
  if (!split[0]) {
    mylang_free(split);
    return mime_strdup(hdr);
  }
  MimeBuf out;
  mbuf_init(&out, strlen(hdr) * 2 + 32);
  const char* p = split;
  int first = 1;
  while (*p) {
    const char* nl = strchr(p, '\n');
    size_t alen = nl ? (size_t)(nl - p) : strlen(p);
    if (!first) mbuf_puts(&out, ", ");
    const char* lt = (const char*)memchr(p, '<', alen);
    const char* gt = lt ? (const char*)memchr(lt + 1, '>', (size_t)((p + alen) - (lt + 1))) : NULL;
    if (lt && gt) {
      size_t nlen = (size_t)(lt - p);
      while (nlen > 0 && (p[nlen - 1] == ' ' || p[nlen - 1] == '\t')) nlen--;
      const char* np = p;
      if (nlen >= 2 && np[0] == '"' && np[nlen - 1] == '"') { np++; nlen -= 2; }
      if (nlen > 0) {
        char* name_raw = mime_strdup_n(np, nlen);
        int non_ascii = 0;
        for (size_t k = 0; k < nlen; ++k) {
          if ((unsigned char)name_raw[k] < 0x20 || (unsigned char)name_raw[k] >= 0x7F) { non_ascii = 1; break; }
        }
        if (non_ascii) {
          char* enc = mylang_mime_encode_header(name_raw);
          mbuf_puts(&out, enc);
          mylang_free(enc);
        } else {
          /* Quote if display name contains RFC 5322 specials like comma or dot */
          int needs_q = 0;
          for (size_t k = 0; k < nlen; ++k) {
            char ch = name_raw[k];
            if (ch == ',' || ch == '.' || ch == ';' || ch == ':' || ch == '"' || ch == '(' || ch == ')') {
              needs_q = 1; break;
            }
          }
          if (needs_q) mbuf_putc(&out, '"');
          mbuf_putn(&out, name_raw, nlen);
          if (needs_q) mbuf_putc(&out, '"');
        }
        mylang_free(name_raw);
        mbuf_putc(&out, ' ');
      }
      mbuf_putn(&out, lt, (size_t)(gt - lt) + 1);
    } else {
      mbuf_putn(&out, p, alen);
    }
    first = 0;
    if (!nl) break;
    p = nl + 1;
  }
  mylang_free(split);
  return (char*)out.data;
}

/* ---- Address & MIME Type Helpers ---- */

char* mylang_mime_extract_email(const char* addr) {
  if (!addr) return mime_strdup("");
  const char* lt = strchr(addr, '<');
  const char* gt = lt ? strchr(lt + 1, '>') : NULL;
  if (lt && gt && gt > lt + 1) {
    const char* p = lt + 1;
    size_t n = (size_t)(gt - p);
    while (n > 0 && (*p == ' ' || *p == '\t')) { p++; n--; }
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
    return mime_strdup_n(p, n);
  }
  const char* p = addr;
  size_t n = strlen(addr);
  while (n > 0 && (*p == ' ' || *p == '\t')) { p++; n--; }
  while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
  return mime_strdup_n(p, n);
}

char* mylang_mime_extract_name(const char* addr) {
  if (!addr) return mime_strdup("");
  char* dec = mylang_mime_decode_header(addr);
  const char* lt = strchr(dec, '<');
  if (!lt) {
    mylang_free(dec);
    return mime_strdup("");
  }
  const char* p = dec;
  size_t n = (size_t)(lt - dec);
  while (n > 0 && (*p == ' ' || *p == '\t')) { p++; n--; }
  while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
  if (n >= 2 && p[0] == '"' && p[n - 1] == '"') { p++; n -= 2; }
  char* out = mime_strdup_n(p, n);
  mylang_free(dec);
  return out;
}

const char* mylang_mime_guess_type(const char* filename) {
  if (!filename) return "application/octet-stream";
  const char* dot = strrchr(filename, '.');
  if (!dot) return "application/octet-stream";
  dot++;
  if (mime_strcasecmp(dot, "txt") == 0 || mime_strcasecmp(dot, "log") == 0) return "text/plain";
  if (mime_strcasecmp(dot, "html") == 0 || mime_strcasecmp(dot, "htm") == 0) return "text/html";
  if (mime_strcasecmp(dot, "css") == 0) return "text/css";
  if (mime_strcasecmp(dot, "js") == 0) return "application/javascript";
  if (mime_strcasecmp(dot, "json") == 0) return "application/json";
  if (mime_strcasecmp(dot, "xml") == 0) return "application/xml";
  if (mime_strcasecmp(dot, "csv") == 0) return "text/csv";
  if (mime_strcasecmp(dot, "md") == 0) return "text/markdown";
  if (mime_strcasecmp(dot, "pdf") == 0) return "application/pdf";
  if (mime_strcasecmp(dot, "zip") == 0) return "application/zip";
  if (mime_strcasecmp(dot, "gz") == 0) return "application/gzip";
  if (mime_strcasecmp(dot, "png") == 0) return "image/png";
  if (mime_strcasecmp(dot, "jpg") == 0 || mime_strcasecmp(dot, "jpeg") == 0) return "image/jpeg";
  if (mime_strcasecmp(dot, "gif") == 0) return "image/gif";
  if (mime_strcasecmp(dot, "webp") == 0) return "image/webp";
  if (mime_strcasecmp(dot, "svg") == 0) return "image/svg+xml";
  if (mime_strcasecmp(dot, "mp3") == 0) return "audio/mpeg";
  if (mime_strcasecmp(dot, "mp4") == 0) return "video/mp4";
  if (mime_strcasecmp(dot, "eml") == 0) return "message/rfc822";
  return "application/octet-stream";
}

/* ---- MIME Tree DOM ---- */

typedef struct {
  char* name;
  char* val;
} MylangMimeHdr;

typedef struct MylangMimePart MylangMimePart;

struct MylangMimePart {
  MylangMimeHdr* headers;
  int32_t hdr_len;
  int32_t hdr_cap;

  char* content_type; /* lowercase, e.g. "text/plain" */
  char* charset;
  char* boundary;
  char* disposition;  /* "attachment", "inline", "" */
  char* filename;
  char* content_id;   /* stripped of <...> */

  uint8_t* body;
  size_t body_len;

  MylangMimePart** parts;
  int32_t part_len;
  int32_t part_cap;

  /* Builder fields (used when composing outgoing email) */
  char* build_text;
  char* build_html;
};

static MylangMimePart* mime_part_new(void) {
  MylangMimePart* p = (MylangMimePart*)mylang_alloc(sizeof(MylangMimePart));
  if (!p) exit(1);
  memset(p, 0, sizeof(MylangMimePart));
  return p;
}

void mylang_mime_free(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p) return;
  for (int32_t i = 0; i < p->hdr_len; ++i) {
    mylang_free(p->headers[i].name);
    mylang_free(p->headers[i].val);
  }
  if (p->headers) mylang_free(p->headers);
  if (p->content_type) mylang_free(p->content_type);
  if (p->charset) mylang_free(p->charset);
  if (p->boundary) mylang_free(p->boundary);
  if (p->disposition) mylang_free(p->disposition);
  if (p->filename) mylang_free(p->filename);
  if (p->content_id) mylang_free(p->content_id);
  if (p->body) mylang_free(p->body);
  if (p->build_text) mylang_free(p->build_text);
  if (p->build_html) mylang_free(p->build_html);
  for (int32_t i = 0; i < p->part_len; ++i) mylang_mime_free(p->parts[i]);
  if (p->parts) mylang_free(p->parts);
  mylang_free(p);
}

static void mime_add_header(MylangMimePart* p, const char* name, const char* val) {
  if (p->hdr_len >= p->hdr_cap) {
    int32_t ncap = p->hdr_cap ? p->hdr_cap * 2 : 8;
    MylangMimeHdr* nh = (MylangMimeHdr*)mylang_alloc((size_t)ncap * sizeof(MylangMimeHdr));
    if (!nh) exit(1);
    if (p->headers) {
      memcpy(nh, p->headers, (size_t)p->hdr_len * sizeof(MylangMimeHdr));
      mylang_free(p->headers);
    }
    p->headers = nh;
    p->hdr_cap = ncap;
  }
  p->headers[p->hdr_len].name = mime_strdup(name);
  p->headers[p->hdr_len].val = mime_strdup(val);
  p->hdr_len++;
}

void mylang_mime_add_header(void* mp, const char* name, const char* val) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !name || !name[0]) return;
  mime_add_header(p, name, val ? val : "");
}

void mylang_mime_set_header(void* mp, const char* name, const char* val) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !name || !name[0]) return;
  for (int32_t i = 0; i < p->hdr_len; ++i) {
    if (mime_strcasecmp(p->headers[i].name, name) == 0) {
      mylang_free(p->headers[i].val);
      p->headers[i].val = mime_strdup(val ? val : "");
      return;
    }
  }
  mime_add_header(p, name, val ? val : "");
}

static void mime_add_part(MylangMimePart* parent, MylangMimePart* child) {
  if (parent->part_len >= parent->part_cap) {
    int32_t ncap = parent->part_cap ? parent->part_cap * 2 : 4;
    MylangMimePart** np = (MylangMimePart**)mylang_alloc((size_t)ncap * sizeof(MylangMimePart*));
    if (!np) exit(1);
    if (parent->parts) {
      memcpy(np, parent->parts, (size_t)parent->part_len * sizeof(MylangMimePart*));
      mylang_free(parent->parts);
    }
    parent->parts = np;
    parent->part_cap = ncap;
  }
  parent->parts[parent->part_len++] = child;
}

const char* mylang_mime_header(void* mp, const char* name) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !name) return "";
  for (int32_t i = 0; i < p->hdr_len; ++i) {
    if (mime_strcasecmp(p->headers[i].name, name) == 0) return p->headers[i].val;
  }
  return "";
}

int32_t mylang_mime_has_header(void* mp, const char* name) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !name) return 0;
  for (int32_t i = 0; i < p->hdr_len; ++i) {
    if (mime_strcasecmp(p->headers[i].name, name) == 0) return 1;
  }
  return 0;
}

int32_t mylang_mime_header_count(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return p ? p->hdr_len : 0;
}

const char* mylang_mime_header_name_at(void* mp, int32_t idx) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || idx < 0 || idx >= p->hdr_len) return "";
  return p->headers[idx].name;
}

const char* mylang_mime_header_val_at(void* mp, int32_t idx) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || idx < 0 || idx >= p->hdr_len) return "";
  return p->headers[idx].val;
}

char* mylang_mime_header_decoded(void* mp, const char* name) {
  return mylang_mime_decode_header(mylang_mime_header(mp, name));
}

/* Extract parameter from header value like `text/plain; charset="utf-8"; name=foo.txt` */
static char* mime_extract_param(const char* hdr, const char* param_name) {
  if (!hdr || !param_name) return NULL;
  size_t pn = strlen(param_name);
  const char* p = strchr(hdr, ';');
  while (p) {
    p++;
    while (*p == ' ' || *p == '\t') p++;
    const char* eq = strchr(p, '=');
    const char* semi = strchr(p, ';');
    if (eq && (!semi || eq < semi)) {
      const char* kn = p;
      size_t klen = (size_t)(eq - p);
      while (klen > 0 && (kn[klen - 1] == ' ' || kn[klen - 1] == '\t')) klen--;
      if (klen == pn && mime_strncasecmp(kn, param_name, pn) == 0) {
        const char* v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        if (*v == '"') {
          v++;
          MimeBuf vb;
          mbuf_init(&vb, 32);
          while (*v && *v != '"') {
            if (*v == '\\' && v[1]) v++;
            mbuf_putc(&vb, (uint8_t)*v++);
          }
          return (char*)vb.data;
        } else {
          const char* vend = v;
          while (*vend && *vend != ';' && *vend != '\r' && *vend != '\n') vend++;
          size_t vl = (size_t)(vend - v);
          while (vl > 0 && (v[vl - 1] == ' ' || v[vl - 1] == '\t')) vl--;
          return mime_strdup_n(v, vl);
        }
      }
    }
    p = semi;
  }
  return NULL;
}

static char* mime_extract_main_token(const char* hdr) {
  if (!hdr || !hdr[0]) return mime_strdup("");
  while (*hdr == ' ' || *hdr == '\t') hdr++;
  const char* end = hdr;
  while (*end && *end != ';' && *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n') end++;
  size_t n = (size_t)(end - hdr);
  char* out = mime_strdup_n(hdr, n);
  for (size_t i = 0; i < n; ++i) out[i] = (char)tolower((unsigned char)out[i]);
  return out;
}

/* Decode RFC 2231 extended parameter value: charset'lang'%XX%YY... */
static int mime_hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static char* mime_decode_rfc2231(const char* raw) {
  if (!raw || !raw[0]) return NULL;
  const char* q1 = strchr(raw, '\'');
  const char* q2 = q1 ? strchr(q1 + 1, '\'') : NULL;
  char* cs = NULL;
  const char* p = raw;
  if (q1 && q2) {
    cs = mime_strdup_n(raw, (size_t)(q1 - raw));
    p = q2 + 1;
  }
  MimeBuf pct;
  mbuf_init(&pct, strlen(p) + 8);
  while (*p) {
    if (*p == '%' && p[1] && p[2]) {
      int hi = mime_hex_val(p[1]);
      int lo = mime_hex_val(p[2]);
      if (hi >= 0 && lo >= 0) {
        mbuf_putc(&pct, (uint8_t)((hi << 4) | lo));
        p += 3;
        continue;
      }
    }
    mbuf_putc(&pct, (uint8_t)*p++);
  }
  MimeBuf out;
  mbuf_init(&out, pct.len + 8);
  mime_transcode_to_utf8_into(pct.data, pct.len, cs ? cs : "utf-8", &out);
  mylang_free(pct.data);
  if (cs) mylang_free(cs);
  return (char*)out.data;
}

static char* mime_extract_filename_param(const char* hdr, const char* base) {
  if (!hdr || !hdr[0]) return NULL;
  char star_key[32];
  snprintf(star_key, sizeof(star_key), "%s*", base);
  char* ext = mime_extract_param(hdr, star_key);
  if (ext) {
    char* dec = mime_decode_rfc2231(ext);
    mylang_free(ext);
    if (dec) return dec;
  }
  /* Check RFC 2231 continuations: filename*0*= / filename*0= ... */
  char k0s[32], k0[32];
  snprintf(k0s, sizeof(k0s), "%s*0*", base);
  snprintf(k0, sizeof(k0), "%s*0", base);
  char* p0 = mime_extract_param(hdr, k0s);
  int is_ext0 = (p0 != NULL);
  if (!p0) p0 = mime_extract_param(hdr, k0);
  if (p0) {
    MimeBuf joined;
    mbuf_init(&joined, 64);
    mbuf_puts(&joined, p0);
    mylang_free(p0);
    for (int idx = 1; idx < 32; ++idx) {
      char ks[32], kp[32];
      snprintf(ks, sizeof(ks), "%s*%d*", base, idx);
      snprintf(kp, sizeof(kp), "%s*%d", base, idx);
      char* seg = mime_extract_param(hdr, ks);
      if (!seg) seg = mime_extract_param(hdr, kp);
      if (!seg) break;
      mbuf_puts(&joined, seg);
      mylang_free(seg);
    }
    char* dec = is_ext0 ? mime_decode_rfc2231((const char*)joined.data) : mylang_mime_decode_header((const char*)joined.data);
    mylang_free(joined.data);
    return dec;
  }
  char* plain = mime_extract_param(hdr, base);
  if (plain) {
    char* dec = mylang_mime_decode_header(plain);
    mylang_free(plain);
    return dec;
  }
  return NULL;
}

/* ---- Recursive RFC 5322 / MIME Parser ---- */

static MylangMimePart* mime_parse_entity(const char* data, size_t len, int depth) {
  MylangMimePart* part = mime_part_new();
  if (depth > 32) return part;

  /* Split headers and body at first blank line (\r\n\r\n or \n\n) */
  size_t pos = 0;
  size_t body_start = len;
  char* cur_name = NULL;
  MimeBuf cur_val;
  int has_cur = 0;

  while (pos < len) {
    size_t lstart = pos;
    while (pos < len && data[pos] != '\n') pos++;
    size_t lend = pos;
    if (lend > lstart && data[lend - 1] == '\r') lend--;
    if (pos < len && data[pos] == '\n') pos++;

    if (lend == lstart) {
      body_start = pos;
      break;
    }

    /* Folded header continuation */
    if ((data[lstart] == ' ' || data[lstart] == '\t') && has_cur) {
      mbuf_putc(&cur_val, ' ');
      size_t k = lstart;
      while (k < lend && (data[k] == ' ' || data[k] == '\t')) k++;
      mbuf_putn(&cur_val, data + k, lend - k);
      continue;
    }

    if (has_cur) {
      mime_add_header(part, cur_name, (const char*)cur_val.data);
      mylang_free(cur_name);
      mylang_free(cur_val.data);
      has_cur = 0;
    }

    const char* colon = (const char*)memchr(data + lstart, ':', lend - lstart);
    if (!colon) continue;
    size_t nlen = (size_t)(colon - (data + lstart));
    while (nlen > 0 && (data[lstart + nlen - 1] == ' ' || data[lstart + nlen - 1] == '\t')) nlen--;
    cur_name = mime_strdup_n(data + lstart, nlen);
    size_t vstart = (size_t)(colon - data) + 1;
    while (vstart < lend && (data[vstart] == ' ' || data[vstart] == '\t')) vstart++;
    mbuf_init(&cur_val, lend - vstart + 16);
    mbuf_putn(&cur_val, data + vstart, lend - vstart);
    has_cur = 1;
  }
  if (has_cur) {
    mime_add_header(part, cur_name, (const char*)cur_val.data);
    mylang_free(cur_name);
    mylang_free(cur_val.data);
  }

  /* Extract metadata from Content-Type, Content-Disposition, Content-ID */
  const char* ct_hdr = mylang_mime_header(part, "Content-Type");
  if (ct_hdr[0]) {
    part->content_type = mime_extract_main_token(ct_hdr);
    part->charset = mime_extract_param(ct_hdr, "charset");
    part->boundary = mime_extract_param(ct_hdr, "boundary");
  } else {
    part->content_type = mime_strdup("text/plain");
  }
  const char* cd_hdr = mylang_mime_header(part, "Content-Disposition");
  if (cd_hdr[0]) {
    part->disposition = mime_extract_main_token(cd_hdr);
    part->filename = mime_extract_filename_param(cd_hdr, "filename");
  }
  if (!part->filename && ct_hdr[0]) {
    part->filename = mime_extract_filename_param(ct_hdr, "name");
  }
  const char* cid_hdr = mylang_mime_header(part, "Content-ID");
  if (cid_hdr[0]) {
    const char* p = cid_hdr;
    size_t n = strlen(cid_hdr);
    while (n > 0 && (*p == ' ' || *p == '\t' || *p == '<')) { p++; n--; }
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '>')) n--;
    part->content_id = mime_strdup_n(p, n);
  }

  const char* body = data + body_start;
  size_t blen = (body_start < len) ? (len - body_start) : 0;

  /* Multipart splitting */
  if (strncmp(part->content_type, "multipart/", 10) == 0 && part->boundary && part->boundary[0]) {
    size_t bnd_len = strlen(part->boundary);
    size_t dash_len = bnd_len + 2;
    char* marker = (char*)mylang_alloc(dash_len + 1);
    if (!marker) exit(1);
    marker[0] = '-';
    marker[1] = '-';
    memcpy(marker + 2, part->boundary, bnd_len);
    marker[dash_len] = '\0';

    /* Scan line-by-line for --boundary and --boundary-- */
    size_t cur = 0;
    int in_part = 0;
    size_t pstart = 0;
    while (cur < blen) {
      size_t ls = cur;
      while (cur < blen && body[cur] != '\n') cur++;
      size_t le = cur;
      if (le > ls && body[le - 1] == '\r') le--;
      size_t next_cur = (cur < blen && body[cur] == '\n') ? cur + 1 : cur;

      if (le - ls >= dash_len && memcmp(body + ls, marker, dash_len) == 0) {
        int is_end = (le - ls >= dash_len + 2 && body[ls + dash_len] == '-' && body[ls + dash_len + 1] == '-');
        if (in_part) {
          size_t pend = ls;
          if (pend > pstart && body[pend - 1] == '\n') pend--;
          if (pend > pstart && body[pend - 1] == '\r') pend--;
          MylangMimePart* child = mime_parse_entity(body + pstart, pend - pstart, depth + 1);
          mime_add_part(part, child);
        }
        if (is_end) break;
        in_part = 1;
        pstart = next_cur;
      }
      cur = next_cur;
    }
    mylang_free(marker);
    return part;
  }

  /* Decode Content-Transfer-Encoding for leaf part */
  const char* cte = mylang_mime_header(part, "Content-Transfer-Encoding");
  MimeBuf decoded;
  mbuf_init(&decoded, blen + 8);
  if (mime_strcasecmp(cte, "base64") == 0) {
    mime_b64_decode_into(body, blen, &decoded);
  } else if (mime_strcasecmp(cte, "quoted-printable") == 0) {
    mime_qp_decode_into(body, blen, 0, &decoded);
  } else {
    mbuf_putn(&decoded, body, blen);
  }
  part->body = decoded.data;
  part->body_len = decoded.len;
  return part;
}

void* mylang_mime_parse(const char* raw) {
  g_mime_err[0] = '\0';
  if (!raw || !raw[0]) {
    mime_set_err("empty MIME message");
    return NULL;
  }
  return mime_parse_entity(raw, strlen(raw), 0);
}

void* mylang_mime_parse_bytes(const void* data, int32_t len) {
  g_mime_err[0] = '\0';
  if (!data || len <= 0) {
    mime_set_err("empty MIME message");
    return NULL;
  }
  return mime_parse_entity((const char*)data, (size_t)len, 0);
}

void* mylang_mime_parse_file(const char* path) {
  g_mime_err[0] = '\0';
  if (!path || !path[0]) {
    mime_set_err("empty file path");
    return NULL;
  }
  FILE* f = fopen(path, "rb");
  if (!f) {
    mime_set_err("cannot open '%s'", path);
    return NULL;
  }
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); mime_set_err("seek failed"); return NULL; }
  long sz = ftell(f);
  if (sz < 0) { fclose(f); mime_set_err("tell failed"); return NULL; }
  rewind(f);
  char* buf = (char*)mylang_alloc((size_t)sz + 1);
  if (!buf) { fclose(f); exit(1); }
  size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
  fclose(f);
  buf[got] = '\0';
  void* msg = mime_parse_entity(buf, got, 0);
  mylang_free(buf);
  return msg;
}

/* ---- Inspection & Attachment Traversal ---- */

const char* mylang_mime_content_type(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return (p && p->content_type) ? p->content_type : "";
}

const char* mylang_mime_charset(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return (p && p->charset) ? p->charset : "";
}

const char* mylang_mime_disposition(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return (p && p->disposition) ? p->disposition : "";
}

const char* mylang_mime_filename(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return (p && p->filename) ? p->filename : "";
}

const char* mylang_mime_content_id(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return (p && p->content_id) ? p->content_id : "";
}

int32_t mylang_mime_is_attachment(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p) return 0;
  if (p->disposition && strcmp(p->disposition, "attachment") == 0) return 1;
  if (p->filename && p->filename[0]) return 1;
  return 0;
}

int32_t mylang_mime_part_count(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  return p ? p->part_len : 0;
}

void* mylang_mime_part_at(void* mp, int32_t idx) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || idx < 0 || idx >= p->part_len) return NULL;
  return p->parts[idx];
}

char* mylang_mime_body_text(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !p->body || p->body_len == 0) return mime_strdup("");
  if (p->charset && p->charset[0]) {
    MimeBuf out;
    mbuf_init(&out, p->body_len + 16);
    mime_transcode_to_utf8_into(p->body, p->body_len, p->charset, &out);
    return (char*)out.data;
  }
  return mime_strdup_n((const char*)p->body, p->body_len);
}

void* mylang_mime_body_bytes(void* mp, int32_t* out_len) {
  if (out_len) *out_len = 0;
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p || !p->body || p->body_len == 0) return NULL;
  uint8_t* copy = (uint8_t*)mylang_alloc(p->body_len + 1);
  if (!copy) exit(1);
  memcpy(copy, p->body, p->body_len);
  copy[p->body_len] = 0;
  if (out_len) *out_len = (int32_t)p->body_len;
  return copy;
}

static MylangMimePart* mime_find_body_part(MylangMimePart* p, const char* want_ct) {
  if (!p) return NULL;
  if (p->part_len == 0) {
    if (!mylang_mime_is_attachment(p) && p->content_type && strcmp(p->content_type, want_ct) == 0) {
      return p;
    }
    return NULL;
  }
  for (int32_t i = 0; i < p->part_len; ++i) {
    MylangMimePart* hit = mime_find_body_part(p->parts[i], want_ct);
    if (hit) return hit;
  }
  return NULL;
}

char* mylang_mime_text_body(void* mp) {
  MylangMimePart* hit = mime_find_body_part((MylangMimePart*)mp, "text/plain");
  return hit ? mylang_mime_body_text(hit) : mime_strdup("");
}

char* mylang_mime_html_body(void* mp) {
  MylangMimePart* hit = mime_find_body_part((MylangMimePart*)mp, "text/html");
  return hit ? mylang_mime_body_text(hit) : mime_strdup("");
}

static void mime_count_attachments(MylangMimePart* p, int32_t* count) {
  if (!p) return;
  if (p->part_len == 0) {
    if (mylang_mime_is_attachment(p)) (*count)++;
    return;
  }
  for (int32_t i = 0; i < p->part_len; ++i) mime_count_attachments(p->parts[i], count);
}

static MylangMimePart* mime_get_attachment_at(MylangMimePart* p, int32_t target, int32_t* cur) {
  if (!p) return NULL;
  if (p->part_len == 0) {
    if (mylang_mime_is_attachment(p)) {
      if (*cur == target) return p;
      (*cur)++;
    }
    return NULL;
  }
  for (int32_t i = 0; i < p->part_len; ++i) {
    MylangMimePart* hit = mime_get_attachment_at(p->parts[i], target, cur);
    if (hit) return hit;
  }
  return NULL;
}

int32_t mylang_mime_attachment_count(void* mp) {
  int32_t count = 0;
  mime_count_attachments((MylangMimePart*)mp, &count);
  return count;
}

void* mylang_mime_attachment_at(void* mp, int32_t idx) {
  if (idx < 0) return NULL;
  int32_t cur = 0;
  return mime_get_attachment_at((MylangMimePart*)mp, idx, &cur);
}

/* ---- Outgoing Email / MIME Builder ---- */

void* mylang_mime_new_message(void) { return mime_part_new(); }

void mylang_mime_set_text_body(void* mp, const char* text) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p) return;
  if (p->build_text) mylang_free(p->build_text);
  p->build_text = mime_strdup(text ? text : "");
}

void mylang_mime_set_html_body(void* mp, const char* html) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p) return;
  if (p->build_html) mylang_free(p->build_html);
  p->build_html = mime_strdup(html ? html : "");
}

void mylang_mime_add_attachment(void* mp, const char* filename, const char* content_type,
                                const void* data, int32_t len, const char* content_id) {
  MylangMimePart* p = (MylangMimePart*)mp;
  if (!p) return;
  MylangMimePart* att = mime_part_new();
  const char* ct = (content_type && content_type[0]) ? content_type : mylang_mime_guess_type(filename);
  att->content_type = mime_strdup(ct);
  att->filename = mime_strdup(filename ? filename : "attachment.bin");
  if (content_id && content_id[0]) {
    att->disposition = mime_strdup("inline");
    att->content_id = mime_strdup(content_id);
  } else {
    att->disposition = mime_strdup("attachment");
  }
  if (data && len > 0) {
    att->body = (uint8_t*)mylang_alloc((size_t)len + 1);
    if (!att->body) exit(1);
    memcpy(att->body, data, (size_t)len);
    att->body[len] = 0;
    att->body_len = (size_t)len;
  }
  mime_add_part(p, att);
}

int32_t mylang_mime_add_attachment_file(void* mp, const char* path, const char* content_type, const char* content_id) {
  g_mime_err[0] = '\0';
  if (!mp || !path || !path[0]) {
    mime_set_err("invalid attachment path");
    return 0;
  }
  FILE* f = fopen(path, "rb");
  if (!f) {
    mime_set_err("cannot open '%s'", path);
    return 0;
  }
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); mime_set_err("seek failed"); return 0; }
  long sz = ftell(f);
  if (sz < 0) { fclose(f); mime_set_err("tell failed"); return 0; }
  rewind(f);
  uint8_t* buf = (uint8_t*)mylang_alloc((size_t)sz + 1);
  if (!buf) { fclose(f); exit(1); }
  size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
  fclose(f);
  const char* base = path;
  for (const char* s = path; *s; ++s) {
    if (*s == '/' || *s == '\\') base = s + 1;
  }
  mylang_mime_add_attachment(mp, base, content_type, buf, (int32_t)got, content_id);
  mylang_free(buf);
  return 1;
}

static uint64_t mime_next_nonce(void) {
  static uint64_t seq = 0;
  seq++;
  uint64_t t = (uint64_t)time(NULL);
#ifdef _WIN32
  LARGE_INTEGER li;
  QueryPerformanceCounter(&li);
  uint64_t hi = (uint64_t)li.QuadPart;
#else
  uint64_t hi = (uint64_t)clock();
#endif
  uint64_t x = (t * 0x9E3779B97F4A7C15ULL) ^ (hi * 0xBF58476D1CE4E5B9ULL) ^ (seq * 0x94D049BB133111EBULL);
  x ^= x >> 30;
  x *= 0xBF58476D1CE4E5B9ULL;
  x ^= x >> 27;
  x *= 0x94D049BB133111EBULL;
  x ^= x >> 31;
  return x;
}

char* mylang_mime_generate_message_id(const char* domain) {
  const char* dom = (domain && domain[0]) ? domain : "localhost";
  uint64_t n1 = mime_next_nonce();
  uint64_t n2 = mime_next_nonce();
  char buf[160];
  snprintf(buf, sizeof(buf), "<%08x.%08x.%08x@%s>",
           (unsigned)(n1 >> 32), (unsigned)(n1 & 0xFFFFFFFFu), (unsigned)(n2 & 0xFFFFFFFFu), dom);
  return mime_strdup(buf);
}

static void mime_gen_boundary(char* buf, size_t cap, const char* tag) {
  uint64_t n = mime_next_nonce();
  snprintf(buf, cap, "----=_Mylang_%s_%016llx", tag, (unsigned long long)n);
}

static int mime_is_address_header(const char* name) {
  return mime_strcasecmp(name, "From") == 0 ||
         mime_strcasecmp(name, "To") == 0 ||
         mime_strcasecmp(name, "Cc") == 0 ||
         mime_strcasecmp(name, "Bcc") == 0 ||
         mime_strcasecmp(name, "Reply-To") == 0 ||
         mime_strcasecmp(name, "Sender") == 0;
}

static void mime_emit_header_val(MimeBuf* out, const char* name, const char* val) {
  mbuf_puts(out, name);
  mbuf_puts(out, ": ");
  char* enc = mime_is_address_header(name) ? mime_encode_address_header(val) : mylang_mime_encode_header(val);
  mbuf_puts(out, enc);
  mylang_free(enc);
  mbuf_puts(out, "\r\n");
}

static void mime_emit_part_block(MimeBuf* out, MylangMimePart* att) {
  const char* fn = (att->filename && att->filename[0]) ? att->filename : "attachment.bin";
  char* enc_fn = mylang_mime_encode_header(fn);
  mbuf_puts(out, "Content-Type: ");
  mbuf_puts(out, att->content_type ? att->content_type : "application/octet-stream");
  mbuf_puts(out, "; name=\"");
  mbuf_puts(out, enc_fn);
  mbuf_puts(out, "\"\r\nContent-Disposition: ");
  mbuf_puts(out, att->disposition ? att->disposition : "attachment");
  mbuf_puts(out, "; filename=\"");
  mbuf_puts(out, enc_fn);
  mbuf_puts(out, "\"\r\n");
  mylang_free(enc_fn);
  if (att->content_id && att->content_id[0]) {
    mbuf_puts(out, "Content-ID: <");
    mbuf_puts(out, att->content_id);
    mbuf_puts(out, ">\r\n");
  }
  mbuf_puts(out, "Content-Transfer-Encoding: base64\r\n\r\n");
  if (att->body && att->body_len > 0) {
    mime_b64_encode_into(att->body, att->body_len, 1, out);
  }
  mbuf_puts(out, "\r\n");
}

static void mime_emit_html_or_related(MimeBuf* out, MylangMimePart* p, int has_inline) {
  if (!has_inline) {
    mbuf_puts(out, "Content-Type: text/html; charset=\"UTF-8\"\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n");
    mime_qp_encode_into((const uint8_t*)p->build_html, strlen(p->build_html), out);
    mbuf_puts(out, "\r\n");
    return;
  }
  char rel_bnd[64];
  mime_gen_boundary(rel_bnd, sizeof(rel_bnd), "Rel");
  mbuf_puts(out, "Content-Type: multipart/related; type=\"text/html\"; boundary=\"");
  mbuf_puts(out, rel_bnd);
  mbuf_puts(out, "\"\r\n\r\n");

  mbuf_puts(out, "--"); mbuf_puts(out, rel_bnd); mbuf_puts(out, "\r\n");
  mbuf_puts(out, "Content-Type: text/html; charset=\"UTF-8\"\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n");
  mime_qp_encode_into((const uint8_t*)p->build_html, strlen(p->build_html), out);
  mbuf_puts(out, "\r\n");

  for (int32_t i = 0; i < p->part_len; ++i) {
    MylangMimePart* att = p->parts[i];
    if (att->content_id && att->content_id[0]) {
      mbuf_puts(out, "--"); mbuf_puts(out, rel_bnd); mbuf_puts(out, "\r\n");
      mime_emit_part_block(out, att);
    }
  }
  mbuf_puts(out, "--"); mbuf_puts(out, rel_bnd); mbuf_puts(out, "--\r\n");
}

static void mime_emit_body_section(MimeBuf* out, MylangMimePart* p, int has_text, int has_html, int has_inline) {
  if (has_text && has_html) {
    char alt_bnd[64];
    mime_gen_boundary(alt_bnd, sizeof(alt_bnd), "Alt");
    mbuf_puts(out, "Content-Type: multipart/alternative; boundary=\"");
    mbuf_puts(out, alt_bnd);
    mbuf_puts(out, "\"\r\n\r\n");

    mbuf_puts(out, "--"); mbuf_puts(out, alt_bnd); mbuf_puts(out, "\r\n");
    mbuf_puts(out, "Content-Type: text/plain; charset=\"UTF-8\"\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n");
    mime_qp_encode_into((const uint8_t*)p->build_text, strlen(p->build_text), out);
    mbuf_puts(out, "\r\n");

    mbuf_puts(out, "--"); mbuf_puts(out, alt_bnd); mbuf_puts(out, "\r\n");
    mime_emit_html_or_related(out, p, has_inline);
    mbuf_puts(out, "--"); mbuf_puts(out, alt_bnd); mbuf_puts(out, "--\r\n");
  } else if (has_html) {
    mime_emit_html_or_related(out, p, has_inline);
  } else {
    mbuf_puts(out, "Content-Type: text/plain; charset=\"UTF-8\"\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n");
    if (has_text) mime_qp_encode_into((const uint8_t*)p->build_text, strlen(p->build_text), out);
    mbuf_puts(out, "\r\n");
  }
}

char* mylang_mime_build(void* mp) {
  MylangMimePart* p = (MylangMimePart*)mp;
  MimeBuf out;
  mbuf_init(&out, 512);
  if (!p) return (char*)out.data;

  for (int32_t i = 0; i < p->hdr_len; ++i) {
    if (mime_strcasecmp(p->headers[i].name, "MIME-Version") == 0 ||
        mime_strcasecmp(p->headers[i].name, "Content-Type") == 0 ||
        mime_strcasecmp(p->headers[i].name, "Content-Transfer-Encoding") == 0) {
      continue;
    }
    mime_emit_header_val(&out, p->headers[i].name, p->headers[i].val);
  }
  mbuf_puts(&out, "MIME-Version: 1.0\r\n");

  int has_text = (p->build_text && p->build_text[0]);
  int has_html = (p->build_html && p->build_html[0]);
  int inline_count = 0;
  int regular_count = 0;
  for (int32_t i = 0; i < p->part_len; ++i) {
    if (p->parts[i]->content_id && p->parts[i]->content_id[0]) inline_count++;
    else regular_count++;
  }
  /* Inline CID parts nest inside multipart/related when HTML is present; otherwise treat as mixed */
  int use_related = (has_html && inline_count > 0);
  int mixed_attachments = regular_count + (use_related ? 0 : inline_count);

  if (mixed_attachments == 0) {
    mime_emit_body_section(&out, p, has_text, has_html, use_related);
    return (char*)out.data;
  }

  /* multipart/mixed with body section + regular attachments */
  char mix_bnd[64];
  mime_gen_boundary(mix_bnd, sizeof(mix_bnd), "Mixed");
  mbuf_puts(&out, "Content-Type: multipart/mixed; boundary=\"");
  mbuf_puts(&out, mix_bnd);
  mbuf_puts(&out, "\"\r\n\r\n");

  if (has_text || has_html) {
    mbuf_puts(&out, "--"); mbuf_puts(&out, mix_bnd); mbuf_puts(&out, "\r\n");
    mime_emit_body_section(&out, p, has_text, has_html, use_related);
  }

  for (int32_t i = 0; i < p->part_len; ++i) {
    MylangMimePart* att = p->parts[i];
    if (use_related && att->content_id && att->content_id[0]) continue;
    mbuf_puts(&out, "--"); mbuf_puts(&out, mix_bnd); mbuf_puts(&out, "\r\n");
    mime_emit_part_block(&out, att);
  }
  mbuf_puts(&out, "--"); mbuf_puts(&out, mix_bnd); mbuf_puts(&out, "--\r\n");
  return (char*)out.data;
}
