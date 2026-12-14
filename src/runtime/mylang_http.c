/* Portable HTTP/1.1 + HTTPS client, server, URL, and header helpers (included by mylang_rt.c). */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET MylangSock;
#define MYLANG_BAD_SOCK INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int MylangSock;
#define MYLANG_BAD_SOCK (-1)
#endif

#define MYLANG_HTTP_USER_AGENT "mylang-http/0.59"

static char g_http_err[512] = {0};

const char* mylang_http_last_error(void) { return g_http_err; }

static void http_set_err(const char* msg) {
  if (!msg) msg = "unknown http error";
  snprintf(g_http_err, sizeof(g_http_err), "%s", msg);
}

static int http_wsa_init(void) {
#ifdef _WIN32
  static int inited = 0;
  if (!inited) {
    WSADATA wsa;
    int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (rc != 0) {
      snprintf(g_http_err, sizeof(g_http_err), "WSAStartup failed (%d)", rc);
      return 0;
    }
    inited = 1;
  }
#endif
  return 1;
}

static void http_close_sock(MylangSock s) {
  if (s == MYLANG_BAD_SOCK) return;
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}

static int http_set_nonblock(MylangSock s, int nb) {
#ifdef _WIN32
  u_long mode = nb ? 1UL : 0UL;
  return ioctlsocket(s, FIONBIO, &mode) == 0;
#else
  int flags = fcntl(s, F_GETFL, 0);
  if (flags < 0) return 0;
  if (nb)
    flags |= O_NONBLOCK;
  else
    flags &= ~O_NONBLOCK;
  return fcntl(s, F_SETFL, flags) == 0;
#endif
}

static int http_wait_io(MylangSock s, int want_write, int timeout_ms) {
#ifdef _WIN32
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(s, &fds);
  struct timeval tv;
  struct timeval* ptv = NULL;
  if (timeout_ms >= 0) {
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    ptv = &tv;
  }
  int rc = select(0, want_write ? NULL : &fds, want_write ? &fds : NULL, NULL,
                  ptv);
  return rc > 0 ? 1 : (rc == 0 ? 0 : -1);
#else
  struct pollfd pfd;
  pfd.fd = s;
  pfd.events = want_write ? POLLOUT : POLLIN;
  pfd.revents = 0;
  int rc;
  do {
    rc = poll(&pfd, 1, timeout_ms);
  } while (rc < 0 && errno == EINTR);
  return rc > 0 ? 1 : (rc == 0 ? 0 : -1);
#endif
}

static int http_send_all(MylangSock s, const char* data, size_t len,
                         int timeout_ms) {
  size_t off = 0;
  while (off < len) {
    int w = http_wait_io(s, 1, timeout_ms);
    if (w <= 0) {
      http_set_err(w == 0 ? "send timed out" : "socket poll error on send");
      return 0;
    }
#ifdef _WIN32
    int sent = send(s, data + off, (int)(len - off), 0);
#else
    ssize_t sent = send(s, data + off, len - off, 0);
#endif
    if (sent <= 0) {
#ifndef _WIN32
      if (sent < 0 && errno == EINTR) continue;
#endif
      http_set_err("socket send failed");
      return 0;
    }
    off += (size_t)sent;
  }
  return 1;
}

static char* http_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static char* http_strdup(const char* s) {
  return http_strdup_n(s ? s : "", s ? strlen(s) : 0);
}

static int http_strcasecmp(const char* a, const char* b) {
  if (!a) a = "";
  if (!b) b = "";
  while (*a && *b) {
    int ca = tolower((unsigned char)*a);
    int cb = tolower((unsigned char)*b);
    if (ca != cb) return ca - cb;
    ++a;
    ++b;
  }
  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int http_strncasecmp(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    int ca = tolower((unsigned char)a[i]);
    int cb = tolower((unsigned char)b[i]);
    if (ca != cb || ca == 0) return ca - cb;
  }
  return 0;
}

static int http_strcasestr_has(const char* hay, const char* needle) {
  if (!hay || !needle || !needle[0]) return 0;
  size_t nlen = strlen(needle);
  size_t hlen = strlen(hay);
  if (nlen > hlen) return 0;
  for (size_t i = 0; i + nlen <= hlen; ++i) {
    if (http_strncasecmp(hay + i, needle, nlen) == 0) return 1;
  }
  return 0;
}

/* ---- Dynamic Byte Buffer ---- */

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} HttpBuf;

static void hb_reserve(HttpBuf* b, size_t need) {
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

static void hb_append(HttpBuf* b, const char* s, size_t n) {
  hb_reserve(b, n);
  if (n > 0) memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void hb_append_cstr(HttpBuf* b, const char* s) {
  if (s) hb_append(b, s, strlen(s));
}

static void hb_push(HttpBuf* b, char c) { hb_append(b, &c, 1); }

static void hb_append_sanitized(HttpBuf* b, const char* s) {
  if (!s) return;
  for (const char* p = s; *p; ++p) {
    if (*p != '\r' && *p != '\n') hb_push(b, *p);
  }
}

/* ---- Base64 Helper (for Basic Auth) ---- */

char* mylang_http_base64_encode(const char* s) {
  static const char tbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (!s) return http_strdup("");
  size_t n = strlen(s);
  size_t out_len = ((n + 2) / 3) * 4;
  char* out = (char*)mylang_alloc(out_len + 1);
  if (!out) exit(1);
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    unsigned int b0 = (unsigned char)s[i];
    unsigned int b1 = (i + 1 < n) ? (unsigned char)s[i + 1] : 0U;
    unsigned int b2 = (i + 2 < n) ? (unsigned char)s[i + 2] : 0U;
    unsigned int triple = (b0 << 16) | (b1 << 8) | b2;
    out[o++] = tbl[(triple >> 18) & 0x3F];
    out[o++] = tbl[(triple >> 12) & 0x3F];
    out[o++] = (i + 1 < n) ? tbl[(triple >> 6) & 0x3F] : '=';
    out[o++] = (i + 2 < n) ? tbl[triple & 0x3F] : '=';
  }
  out[o] = '\0';
  return out;
}

/* ---- Headers Bag ---- */

typedef struct {
  char* key;
  char* val;
} HttpHeaderKV;

typedef struct {
  HttpHeaderKV* items;
  int32_t len;
  int32_t cap;
} MylangHttpHeaders;

void* mylang_http_headers_new(void) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)mylang_calloc(1, sizeof(*h));
  if (!h) exit(1);
  return h;
}

void mylang_http_headers_free(void* hp) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h) return;
  for (int32_t i = 0; i < h->len; ++i) {
    mylang_free(h->items[i].key);
    mylang_free(h->items[i].val);
  }
  mylang_free(h->items);
  mylang_free(h);
}

void mylang_http_headers_add(void* hp, const char* key, const char* val) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key || !key[0]) return;
  if (!val) val = "";
  if (h->len >= h->cap) {
    int32_t ncap = h->cap == 0 ? 8 : (h->cap * 1618 + 999) / 1000;
    if (ncap <= h->cap) ncap = h->cap + 4;
    HttpHeaderKV* ni = (HttpHeaderKV*)mylang_realloc(
        h->items, (size_t)ncap * sizeof(HttpHeaderKV));
    if (!ni) exit(1);
    h->items = ni;
    h->cap = ncap;
  }
  h->items[h->len].key = http_strdup(key);
  h->items[h->len].val = http_strdup(val);
  h->len++;
}

void mylang_http_headers_set(void* hp, const char* key, const char* val) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key || !key[0]) return;
  if (!val) val = "";
  int32_t found = -1;
  for (int32_t i = 0; i < h->len; ++i) {
    if (http_strcasecmp(h->items[i].key, key) == 0) {
      if (found < 0) {
        mylang_free(h->items[i].val);
        h->items[i].val = http_strdup(val);
        found = i;
      } else {
        /* Remove duplicate entries when setting a single value */
        mylang_free(h->items[i].key);
        mylang_free(h->items[i].val);
        for (int32_t j = i; j + 1 < h->len; ++j) h->items[j] = h->items[j + 1];
        h->len--;
        i--;
      }
    }
  }
  if (found >= 0) return;
  mylang_http_headers_add(hp, key, val);
}

static void http_headers_remove(MylangHttpHeaders* h, const char* key) {
  if (!h || !key) return;
  for (int32_t i = 0; i < h->len; ++i) {
    if (http_strcasecmp(h->items[i].key, key) == 0) {
      mylang_free(h->items[i].key);
      mylang_free(h->items[i].val);
      for (int32_t j = i; j + 1 < h->len; ++j) h->items[j] = h->items[j + 1];
      h->len--;
      i--;
    }
  }
}

static MylangHttpHeaders* http_headers_clone(const MylangHttpHeaders* src) {
  MylangHttpHeaders* dst = (MylangHttpHeaders*)mylang_http_headers_new();
  if (!src) return dst;
  for (int32_t i = 0; i < src->len; ++i) {
    mylang_http_headers_add(dst, src->items[i].key, src->items[i].val);
  }
  return dst;
}

int32_t mylang_http_headers_has(void* hp, const char* key) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key) return 0;
  for (int32_t i = 0; i < h->len; ++i) {
    if (http_strcasecmp(h->items[i].key, key) == 0) return 1;
  }
  return 0;
}

const char* mylang_http_headers_get(void* hp, const char* key) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key) return "";
  for (int32_t i = 0; i < h->len; ++i) {
    if (http_strcasecmp(h->items[i].key, key) == 0) return h->items[i].val;
  }
  return "";
}

int32_t mylang_http_headers_len(void* hp) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  return h ? h->len : 0;
}

const char* mylang_http_headers_key_at(void* hp, int32_t idx) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || idx < 0 || idx >= h->len) return "";
  return h->items[idx].key;
}

const char* mylang_http_headers_val_at(void* hp, int32_t idx) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || idx < 0 || idx >= h->len) return "";
  return h->items[idx].val;
}

int32_t mylang_http_headers_key_eq(void* hp, int32_t idx, const char* key) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key || idx < 0 || idx >= h->len) return 0;
  return http_strcasecmp(h->items[idx].key, key) == 0 ? 1 : 0;
}

/* Pure string-based header serialization for value-type Request builders */
static void http_parse_header_lines(const char* block, size_t len,
                                    MylangHttpHeaders* out);

static char* http_headers_serialize(const MylangHttpHeaders* h) {
  if (!h || h->len == 0) return http_strdup("");
  HttpBuf b = {NULL, 0, 0};
  for (int32_t i = 0; i < h->len; ++i) {
    hb_append_sanitized(&b, h->items[i].key);
    hb_append_cstr(&b, ": ");
    hb_append_sanitized(&b, h->items[i].val);
    hb_append_cstr(&b, "\r\n");
  }
  return b.data ? b.data : http_strdup("");
}

char* mylang_http_raw_hdr_set(const char* raw, const char* key,
                              const char* val) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)mylang_http_headers_new();
  if (raw && raw[0]) http_parse_header_lines(raw, strlen(raw), h);
  if (key && key[0]) {
    HttpBuf bk = {NULL, 0, 0};
    HttpBuf bv = {NULL, 0, 0};
    hb_append_sanitized(&bk, key);
    hb_append_sanitized(&bv, val ? val : "");
    mylang_http_headers_set(h, bk.data ? bk.data : "", bv.data ? bv.data : "");
    mylang_free(bk.data);
    mylang_free(bv.data);
  }
  char* out = http_headers_serialize(h);
  mylang_http_headers_free(h);
  return out;
}

char* mylang_http_raw_hdr_add(const char* raw, const char* key,
                              const char* val) {
  HttpBuf b = {NULL, 0, 0};
  if (raw && raw[0]) hb_append_cstr(&b, raw);
  if (key && key[0]) {
    hb_append_sanitized(&b, key);
    hb_append_cstr(&b, ": ");
    hb_append_sanitized(&b, val ? val : "");
    hb_append_cstr(&b, "\r\n");
  }
  return b.data ? b.data : http_strdup("");
}

/* ---- URL Parsing & Percent Encoding ---- */

char* mylang_http_url_encode(const char* s) {
  static const char hex[] = "0123456789ABCDEF";
  if (!s) return http_strdup("");
  HttpBuf b = {NULL, 0, 0};
  for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
    unsigned char c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      hb_push(&b, (char)c);
    } else {
      hb_push(&b, '%');
      hb_push(&b, hex[(c >> 4) & 0xF]);
      hb_push(&b, hex[c & 0xF]);
    }
  }
  if (!b.data) return http_strdup("");
  return b.data;
}

static int http_hex_val(unsigned char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

char* mylang_http_url_decode(const char* s) {
  if (!s) return http_strdup("");
  HttpBuf b = {NULL, 0, 0};
  for (size_t i = 0; s[i]; ++i) {
    if (s[i] == '%' && s[i + 1] && s[i + 2]) {
      int hi = http_hex_val((unsigned char)s[i + 1]);
      int lo = http_hex_val((unsigned char)s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        hb_push(&b, (char)((hi << 4) | lo));
        i += 2;
        continue;
      }
    } else if (s[i] == '+') {
      hb_push(&b, ' ');
      continue;
    }
    hb_push(&b, s[i]);
  }
  if (!b.data) return http_strdup("");
  return b.data;
}

typedef struct {
  char* scheme;
  char* host;
  int32_t port;
  char* path;
  char* query;
  char* fragment;
} MylangUrl;

void* mylang_http_parse_url(const char* raw) {
  g_http_err[0] = '\0';
  if (!raw || !raw[0]) {
    http_set_err("empty URL");
    return NULL;
  }
  const char* p = raw;
  const char* sc_end = strstr(p, "://");
  if (!sc_end || sc_end == p) {
    http_set_err("URL missing scheme (expected http:// or https://)");
    return NULL;
  }
  size_t sc_len = (size_t)(sc_end - p);
  char* scheme = http_strdup_n(p, sc_len);
  for (size_t i = 0; i < sc_len; ++i)
    scheme[i] = (char)tolower((unsigned char)scheme[i]);
  p = sc_end + 3;

  const char* auth_end = p;
  while (*auth_end && *auth_end != '/' && *auth_end != '?' &&
         *auth_end != '#') {
    auth_end++;
  }
  if (auth_end == p) {
    mylang_free(scheme);
    http_set_err("URL missing host");
    return NULL;
  }

  /* Strip optional userinfo@ */
  const char* host_start = p;
  for (const char* q = p; q < auth_end; ++q) {
    if (*q == '@') {
      host_start = q + 1;
      break;
    }
  }

  char* host = NULL;
  int32_t port = (strcmp(scheme, "https") == 0) ? 443 : 80;
  if (*host_start == '[') {
    const char* rb = strchr(host_start, ']');
    if (!rb || rb >= auth_end) {
      mylang_free(scheme);
      http_set_err("unclosed '[' in IPv6 host");
      return NULL;
    }
    host = http_strdup_n(host_start + 1, (size_t)(rb - host_start - 1));
    if (rb + 1 < auth_end && rb[1] == ':') {
      port = atoi(rb + 2);
      if (port <= 0 || port > 65535) {
        mylang_free(scheme);
        mylang_free(host);
        http_set_err("invalid URL port");
        return NULL;
      }
    }
  } else {
    const char* colon = NULL;
    for (const char* q = host_start; q < auth_end; ++q) {
      if (*q == ':') {
        colon = q;
        break;
      }
    }
    if (colon) {
      host = http_strdup_n(host_start, (size_t)(colon - host_start));
      if (colon + 1 >= auth_end) {
        mylang_free(scheme);
        mylang_free(host);
        http_set_err("empty port in URL");
        return NULL;
      }
      for (const char* q = colon + 1; q < auth_end; ++q) {
        if (*q < '0' || *q > '9') {
          mylang_free(scheme);
          mylang_free(host);
          http_set_err("invalid port in URL");
          return NULL;
        }
      }
      port = atoi(colon + 1);
      if (port <= 0 || port > 65535) {
        mylang_free(scheme);
        mylang_free(host);
        http_set_err("port out of range in URL");
        return NULL;
      }
    } else {
      host = http_strdup_n(host_start, (size_t)(auth_end - host_start));
    }
  }
  if (!host[0]) {
    mylang_free(scheme);
    mylang_free(host);
    http_set_err("empty host in URL");
    return NULL;
  }

  p = auth_end;
  const char* path_start = p;
  while (*p && *p != '?' && *p != '#') p++;
  char* path = (p > path_start)
                   ? http_strdup_n(path_start, (size_t)(p - path_start))
                   : http_strdup("/");

  char* query = NULL;
  if (*p == '?') {
    p++;
    const char* q_start = p;
    while (*p && *p != '#') p++;
    query = http_strdup_n(q_start, (size_t)(p - q_start));
  } else {
    query = http_strdup("");
  }

  char* fragment = NULL;
  if (*p == '#') {
    p++;
    fragment = http_strdup(p);
  } else {
    fragment = http_strdup("");
  }

  MylangUrl* u = (MylangUrl*)mylang_calloc(1, sizeof(*u));
  if (!u) exit(1);
  u->scheme = scheme;
  u->host = host;
  u->port = port;
  u->path = path;
  u->query = query;
  u->fragment = fragment;
  return u;
}

char* mylang_http_url_scheme(void* up) {
  return http_strdup(up ? ((MylangUrl*)up)->scheme : "");
}
char* mylang_http_url_host(void* up) {
  return http_strdup(up ? ((MylangUrl*)up)->host : "");
}
int32_t mylang_http_url_port(void* up) {
  return up ? ((MylangUrl*)up)->port : 0;
}
char* mylang_http_url_path(void* up) {
  return http_strdup(up ? ((MylangUrl*)up)->path : "/");
}
char* mylang_http_url_query(void* up) {
  return http_strdup(up ? ((MylangUrl*)up)->query : "");
}
char* mylang_http_url_fragment(void* up) {
  return http_strdup(up ? ((MylangUrl*)up)->fragment : "");
}
void mylang_http_url_free(void* up) {
  MylangUrl* u = (MylangUrl*)up;
  if (!u) return;
  mylang_free(u->scheme);
  mylang_free(u->host);
  mylang_free(u->path);
  mylang_free(u->query);
  mylang_free(u->fragment);
  mylang_free(u);
}

static void hb_append_host_port(HttpBuf* b, const MylangUrl* u) {
  int is_v6 = (strchr(u->host, ':') != NULL);
  if (is_v6) hb_push(b, '[');
  hb_append_cstr(b, u->host);
  if (is_v6) hb_push(b, ']');
  int def_port = (strcmp(u->scheme, "https") == 0) ? 443 : 80;
  if (u->port != def_port) {
    char pbuf[16];
    snprintf(pbuf, sizeof(pbuf), ":%d", u->port);
    hb_append_cstr(b, pbuf);
  }
}

static char* http_resolve_redirect_url(const MylangUrl* base, const char* loc) {
  if (!loc || !loc[0]) return http_strdup("");
  if (http_strncasecmp(loc, "http://", 7) == 0 ||
      http_strncasecmp(loc, "https://", 8) == 0) {
    return http_strdup(loc);
  }
  HttpBuf out = {NULL, 0, 0};
  if (loc[0] == '/' && loc[1] == '/') {
    hb_append_cstr(&out, base->scheme);
    hb_push(&out, ':');
    hb_append_cstr(&out, loc);
    return out.data;
  }
  hb_append_cstr(&out, base->scheme);
  hb_append_cstr(&out, "://");
  hb_append_host_port(&out, base);
  if (loc[0] == '/') {
    hb_append_cstr(&out, loc);
  } else if (loc[0] == '?') {
    hb_append_cstr(&out, base->path);
    hb_append_cstr(&out, loc);
  } else {
    const char* last_slash = strrchr(base->path, '/');
    if (last_slash) {
      hb_append(&out, base->path, (size_t)(last_slash - base->path) + 1);
    } else {
      hb_push(&out, '/');
    }
    hb_append_cstr(&out, loc);
  }
  return out.data;
}

/* ---- HTTP/1.1 Parsing Helpers ---- */

static int http_find_header_end(const char* buf, size_t len, size_t* hdr_end,
                                size_t* sep_len) {
  for (size_t i = 0; i + 1 < len; ++i) {
    if (i + 3 < len && buf[i] == '\r' && buf[i + 1] == '\n' &&
        buf[i + 2] == '\r' && buf[i + 3] == '\n') {
      *hdr_end = i;
      *sep_len = 4;
      return 1;
    }
    if (buf[i] == '\n' && buf[i + 1] == '\n') {
      *hdr_end = i;
      *sep_len = 2;
      return 1;
    }
  }
  return 0;
}

static void http_parse_header_lines(const char* block, size_t len,
                                    MylangHttpHeaders* out) {
  size_t pos = 0;
  while (pos < len) {
    size_t eol = pos;
    while (eol < len && block[eol] != '\n') eol++;
    size_t line_end = eol;
    if (line_end > pos && block[line_end - 1] == '\r') line_end--;
    if (line_end > pos) {
      const char* colon = NULL;
      for (size_t i = pos; i < line_end; ++i) {
        if (block[i] == ':') {
          colon = block + i;
          break;
        }
      }
      if (colon && colon > block + pos) {
        char* key = http_strdup_n(block + pos, (size_t)(colon - (block + pos)));
        const char* vs = colon + 1;
        while (vs < block + line_end && (*vs == ' ' || *vs == '\t')) vs++;
        size_t vlen = (size_t)((block + line_end) - vs);
        while (vlen > 0 && (vs[vlen - 1] == ' ' || vs[vlen - 1] == '\t'))
          vlen--;
        char* val = http_strdup_n(vs, vlen);
        mylang_http_headers_add(out, key, val);
        mylang_free(key);
        mylang_free(val);
      }
    }
    pos = eol + 1;
  }
}

/* Incremental O(N) chunked transfer-encoding decoder */
typedef struct {
  size_t consumed;
  int done; /* 0 = need more, 1 = complete, -1 = error */
} HttpChunkState;

static int http_decode_chunked_step(const char* raw, size_t raw_len,
                                    HttpChunkState* st, HttpBuf* out) {
  if (st->done != 0) return st->done;
  size_t pos = st->consumed;
  while (pos < raw_len) {
    size_t eol = pos;
    while (eol < raw_len && raw[eol] != '\n') eol++;
    if (eol >= raw_len) {
      st->consumed = pos;
      return 0;
    }
    size_t line_end = eol;
    if (line_end > pos && raw[line_end - 1] == '\r') line_end--;
    size_t chunk_sz = 0;
    int got_digit = 0;
    for (size_t i = pos; i < line_end; ++i) {
      if (raw[i] == ';') break;
      if (raw[i] == ' ' || raw[i] == '\t') continue;
      int hv = http_hex_val((unsigned char)raw[i]);
      if (hv < 0) {
        st->done = -1;
        return -1;
      }
      chunk_sz = (chunk_sz << 4) | (size_t)hv;
      got_digit = 1;
    }
    if (!got_digit) {
      st->done = -1;
      return -1;
    }
    size_t data_pos = eol + 1;
    if (chunk_sz == 0) {
      /* Final 0-length chunk reached */
      st->consumed = data_pos;
      st->done = 1;
      return 1;
    }
    /* Wait until full chunk payload + trailing newline arrive */
    if (data_pos + chunk_sz >= raw_len) {
      /* Allow exact payload without trailing newline only if more bytes may come */
      if (data_pos + chunk_sz > raw_len) {
        st->consumed = pos;
        return 0;
      }
    }
    size_t after = data_pos + chunk_sz;
    if (after < raw_len && raw[after] == '\r') after++;
    if (after >= raw_len) {
      /* Need trailing \n before committing this chunk */
      st->consumed = pos;
      return 0;
    }
    if (raw[after] == '\n') after++;
    hb_append(out, raw + data_pos, chunk_sz);
    pos = after;
    st->consumed = pos;
  }
  return 0;
}

/* ---- HTTP/1.1 & HTTPS Client ---- */

typedef struct {
  int32_t status;
  char* status_text;
  char* body;
  size_t body_len;
  MylangHttpHeaders* headers;
  char* final_url;
} MylangHttpResponse;

typedef struct {
  MylangSock sock;
  int32_t timeout_ms;
  char* url;
  MylangHttpResponse* precomputed_resp;
} MylangHttpConn;

static MylangHttpResponse* http_make_response(int32_t status, char* status_text,
                                              char* body, size_t body_len,
                                              MylangHttpHeaders* hdrs,
                                              const char* url) {
  MylangHttpResponse* resp =
      (MylangHttpResponse*)mylang_calloc(1, sizeof(*resp));
  if (!resp) exit(1);
  resp->status = status;
  resp->status_text = status_text ? status_text : http_strdup("");
  resp->body = body ? body : http_strdup("");
  resp->body_len = body_len;
  resp->headers = hdrs ? hdrs : (MylangHttpHeaders*)mylang_http_headers_new();
  resp->final_url = http_strdup(url ? url : "");
  return resp;
}

/* ---- Windows Dynamic WinHTTP Backend for HTTPS ---- */

#ifdef _WIN32

typedef void* MylangHInternet;

typedef MylangHInternet(WINAPI* PfnWinHttpOpen)(const wchar_t*, DWORD,
                                                const wchar_t*, const wchar_t*,
                                                DWORD);
typedef MylangHInternet(WINAPI* PfnWinHttpConnect)(MylangHInternet,
                                                   const wchar_t*, WORD, DWORD);
typedef MylangHInternet(WINAPI* PfnWinHttpOpenRequest)(MylangHInternet,
                                                       const wchar_t*,
                                                       const wchar_t*,
                                                       const wchar_t*,
                                                       const wchar_t*,
                                                       const wchar_t**, DWORD);
typedef BOOL(WINAPI* PfnWinHttpSetOption)(MylangHInternet, DWORD, void*, DWORD);
typedef BOOL(WINAPI* PfnWinHttpSetTimeouts)(MylangHInternet, int, int, int,
                                            int);
typedef BOOL(WINAPI* PfnWinHttpAddRequestHeaders)(MylangHInternet,
                                                  const wchar_t*, DWORD, DWORD);
typedef BOOL(WINAPI* PfnWinHttpSendRequest)(MylangHInternet, const wchar_t*,
                                            DWORD, void*, DWORD, DWORD,
                                            uintptr_t);
typedef BOOL(WINAPI* PfnWinHttpReceiveResponse)(MylangHInternet, void*);
typedef BOOL(WINAPI* PfnWinHttpQueryHeaders)(MylangHInternet, DWORD,
                                             const wchar_t*, void*, DWORD*,
                                             DWORD*);
typedef BOOL(WINAPI* PfnWinHttpQueryDataAvailable)(MylangHInternet, DWORD*);
typedef BOOL(WINAPI* PfnWinHttpReadData)(MylangHInternet, void*, DWORD, DWORD*);
typedef BOOL(WINAPI* PfnWinHttpCloseHandle)(MylangHInternet);

typedef struct {
  int loaded;
  int ok;
  HMODULE mod;
  PfnWinHttpOpen pOpen;
  PfnWinHttpConnect pConnect;
  PfnWinHttpOpenRequest pOpenRequest;
  PfnWinHttpSetOption pSetOption;
  PfnWinHttpSetTimeouts pSetTimeouts;
  PfnWinHttpAddRequestHeaders pAddHeaders;
  PfnWinHttpSendRequest pSendRequest;
  PfnWinHttpReceiveResponse pReceiveResponse;
  PfnWinHttpQueryHeaders pQueryHeaders;
  PfnWinHttpQueryDataAvailable pQueryDataAvailable;
  PfnWinHttpReadData pReadData;
  PfnWinHttpCloseHandle pCloseHandle;
} MylangWinHttpApi;

static MylangWinHttpApi g_winhttp = {0};

static int http_load_sym(HMODULE mod, const char* name, void* dst) {
  FARPROC fp = GetProcAddress(mod, name);
  if (!fp) return 0;
  memcpy(dst, &fp, sizeof(fp));
  return 1;
}

static int http_winhttp_init(void) {
  if (g_winhttp.loaded) return g_winhttp.ok;
  g_winhttp.loaded = 1;
  HMODULE mod = LoadLibraryA("winhttp.dll");
  if (!mod) {
    http_set_err("failed to load winhttp.dll for HTTPS");
    return 0;
  }
  g_winhttp.mod = mod;
  int ok = 1;
  ok = ok && http_load_sym(mod, "WinHttpOpen", &g_winhttp.pOpen);
  ok = ok && http_load_sym(mod, "WinHttpConnect", &g_winhttp.pConnect);
  ok = ok && http_load_sym(mod, "WinHttpOpenRequest", &g_winhttp.pOpenRequest);
  ok = ok && http_load_sym(mod, "WinHttpSetOption", &g_winhttp.pSetOption);
  ok = ok && http_load_sym(mod, "WinHttpSetTimeouts", &g_winhttp.pSetTimeouts);
  ok = ok && http_load_sym(mod, "WinHttpAddRequestHeaders",
                           &g_winhttp.pAddHeaders);
  ok = ok && http_load_sym(mod, "WinHttpSendRequest", &g_winhttp.pSendRequest);
  ok = ok && http_load_sym(mod, "WinHttpReceiveResponse",
                           &g_winhttp.pReceiveResponse);
  ok = ok &&
       http_load_sym(mod, "WinHttpQueryHeaders", &g_winhttp.pQueryHeaders);
  ok = ok && http_load_sym(mod, "WinHttpQueryDataAvailable",
                           &g_winhttp.pQueryDataAvailable);
  ok = ok && http_load_sym(mod, "WinHttpReadData", &g_winhttp.pReadData);
  ok = ok && http_load_sym(mod, "WinHttpCloseHandle", &g_winhttp.pCloseHandle);
  g_winhttp.ok = ok;
  if (!ok) http_set_err("winhttp.dll missing required entry points");
  return ok;
}

static wchar_t* http_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int wlen = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (wlen <= 0) wlen = 1;
  wchar_t* w = (wchar_t*)mylang_alloc((size_t)wlen * sizeof(wchar_t));
  if (!w) exit(1);
  if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, wlen) <= 0) w[0] = L'\0';
  return w;
}

static char* http_wide_to_utf8(const wchar_t* w, int wlen) {
  if (!w) return http_strdup("");
  int n = WideCharToMultiByte(CP_UTF8, 0, w, wlen, NULL, 0, NULL, NULL);
  if (n <= 0) return http_strdup("");
  char* out = (char*)mylang_alloc((size_t)n + 1);
  if (!out) exit(1);
  WideCharToMultiByte(CP_UTF8, 0, w, wlen, out, n, NULL, NULL);
  out[n] = '\0';
  return out;
}

static MylangHttpResponse* http_https_request_once(
    const char* method, const MylangUrl* u, const MylangHttpHeaders* hdrs,
    const char* body, size_t body_len, int32_t timeout_ms,
    const char* full_url) {
  if (!http_winhttp_init()) return NULL;

  const char* ua = MYLANG_HTTP_USER_AGENT;
  if (hdrs) {
    const char* custom_ua =
        mylang_http_headers_get((void*)hdrs, "User-Agent");
    if (custom_ua && custom_ua[0]) ua = custom_ua;
  }
  wchar_t* w_ua = http_utf8_to_wide(ua);
  /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY = 4, DEFAULT_PROXY = 0 */
  MylangHInternet hSess = g_winhttp.pOpen(w_ua, 4, NULL, NULL, 0);
  if (!hSess) hSess = g_winhttp.pOpen(w_ua, 0, NULL, NULL, 0);
  mylang_free(w_ua);
  if (!hSess) {
    snprintf(g_http_err, sizeof(g_http_err), "WinHttpOpen failed (%lu)",
             (unsigned long)GetLastError());
    return NULL;
  }

  /* Enable automatic gzip/deflate decompression if supported by OS */
  DWORD decomp = 0x00000003UL; /* WINHTTP_DECOMPRESSION_FLAG_ALL */
  (void)g_winhttp.pSetOption(hSess, 118, &decomp, sizeof(decomp));

  wchar_t* w_host = http_utf8_to_wide(u->host);
  MylangHInternet hConn =
      g_winhttp.pConnect(hSess, w_host, (WORD)u->port, 0);
  mylang_free(w_host);
  if (!hConn) {
    snprintf(g_http_err, sizeof(g_http_err), "WinHttpConnect failed (%lu)",
             (unsigned long)GetLastError());
    g_winhttp.pCloseHandle(hSess);
    return NULL;
  }

  HttpBuf target = {NULL, 0, 0};
  hb_append_cstr(&target, u->path);
  if (u->query[0]) {
    hb_push(&target, '?');
    hb_append_cstr(&target, u->query);
  }
  wchar_t* w_method = http_utf8_to_wide(method);
  wchar_t* w_target = http_utf8_to_wide(target.data ? target.data : "/");
  mylang_free(target.data);

  /* WINHTTP_FLAG_SECURE = 0x00800000 */
  MylangHInternet hReq = g_winhttp.pOpenRequest(
      hConn, w_method, w_target, NULL, NULL, NULL, 0x00800000UL);
  mylang_free(w_method);
  mylang_free(w_target);
  if (!hReq) {
    snprintf(g_http_err, sizeof(g_http_err), "WinHttpOpenRequest failed (%lu)",
             (unsigned long)GetLastError());
    g_winhttp.pCloseHandle(hConn);
    g_winhttp.pCloseHandle(hSess);
    return NULL;
  }

  /* Disable WinHTTP internal redirects so our unified loop handles them */
  DWORD dis_redir = 0x00000002UL; /* WINHTTP_DISABLE_REDIRECTS */
  (void)g_winhttp.pSetOption(hReq, 63, &dis_redir, sizeof(dis_redir));
  (void)g_winhttp.pSetTimeouts(hReq, timeout_ms, timeout_ms, timeout_ms,
                               timeout_ms);

  if (hdrs && hdrs->len > 0) {
    for (int32_t i = 0; i < hdrs->len; ++i) {
      if (http_strcasecmp(hdrs->items[i].key, "User-Agent") == 0 ||
          http_strcasecmp(hdrs->items[i].key, "Host") == 0 ||
          http_strcasecmp(hdrs->items[i].key, "Content-Length") == 0 ||
          http_strcasecmp(hdrs->items[i].key, "Connection") == 0) {
        continue;
      }
      HttpBuf line = {NULL, 0, 0};
      hb_append_cstr(&line, hdrs->items[i].key);
      hb_append_cstr(&line, ": ");
      hb_append_cstr(&line, hdrs->items[i].val);
      wchar_t* w_line = http_utf8_to_wide(line.data);
      mylang_free(line.data);
      /* WINHTTP_ADDREQ_FLAG_ADD = 0x20000000 */
      (void)g_winhttp.pAddHeaders(hReq, w_line, (DWORD)-1, 0x20000000UL);
      mylang_free(w_line);
    }
  }

  BOOL ok = g_winhttp.pSendRequest(
      hReq, NULL, 0, (void*)(body_len > 0 ? body : NULL), (DWORD)body_len,
      (DWORD)body_len, 0);
  if (!ok) {
    snprintf(g_http_err, sizeof(g_http_err), "HTTPS send failed (%lu)",
             (unsigned long)GetLastError());
    g_winhttp.pCloseHandle(hReq);
    g_winhttp.pCloseHandle(hConn);
    g_winhttp.pCloseHandle(hSess);
    return NULL;
  }

  if (!g_winhttp.pReceiveResponse(hReq, NULL)) {
    snprintf(g_http_err, sizeof(g_http_err), "HTTPS receive failed (%lu)",
             (unsigned long)GetLastError());
    g_winhttp.pCloseHandle(hReq);
    g_winhttp.pCloseHandle(hConn);
    g_winhttp.pCloseHandle(hSess);
    return NULL;
  }

  /* Query raw response headers (WINHTTP_QUERY_RAW_HEADERS_CRLF = 22) */
  DWORD raw_bytes = 0;
  (void)g_winhttp.pQueryHeaders(hReq, 22, NULL, NULL, &raw_bytes, NULL);
  int32_t status = 0;
  char* status_text = http_strdup("");
  MylangHttpHeaders* resp_hdrs = (MylangHttpHeaders*)mylang_http_headers_new();

  if (raw_bytes > 0) {
    wchar_t* w_raw = (wchar_t*)mylang_alloc(raw_bytes + sizeof(wchar_t));
    if (!w_raw) exit(1);
    if (g_winhttp.pQueryHeaders(hReq, 22, NULL, w_raw, &raw_bytes, NULL)) {
      int wchars = (int)(raw_bytes / sizeof(wchar_t));
      char* utf8_hdrs = http_wide_to_utf8(w_raw, wchars);
      size_t ulen = strlen(utf8_hdrs);
      size_t line_end = 0;
      while (line_end < ulen && utf8_hdrs[line_end] != '\n') line_end++;
      size_t sl_end = line_end;
      if (sl_end > 0 && utf8_hdrs[sl_end - 1] == '\r') sl_end--;
      const char* sp = NULL;
      for (size_t i = 0; i < sl_end; ++i) {
        if (utf8_hdrs[i] == ' ') {
          sp = utf8_hdrs + i + 1;
          break;
        }
      }
      if (sp && sp < utf8_hdrs + sl_end) {
        status = atoi(sp);
        while (sp < utf8_hdrs + sl_end && *sp >= '0' && *sp <= '9') sp++;
        while (sp < utf8_hdrs + sl_end && *sp == ' ') sp++;
        mylang_free(status_text);
        status_text = http_strdup_n(sp, (size_t)((utf8_hdrs + sl_end) - sp));
      }
      if (line_end + 1 < ulen) {
        http_parse_header_lines(utf8_hdrs + line_end + 1,
                                ulen - (line_end + 1), resp_hdrs);
      }
      mylang_free(utf8_hdrs);
    }
    mylang_free(w_raw);
  }

  /* Read binary-safe response body */
  HttpBuf body_buf = {NULL, 0, 0};
  for (;;) {
    DWORD avail = 0;
    if (!g_winhttp.pQueryDataAvailable(hReq, &avail)) break;
    if (avail == 0) break;
    char* chunk = (char*)mylang_alloc((size_t)avail);
    if (!chunk) exit(1);
    DWORD got = 0;
    BOOL rok = g_winhttp.pReadData(hReq, chunk, avail, &got);
    if (rok && got > 0) hb_append(&body_buf, chunk, (size_t)got);
    mylang_free(chunk);
    if (!rok || got == 0) break;
  }

  g_winhttp.pCloseHandle(hReq);
  g_winhttp.pCloseHandle(hConn);
  g_winhttp.pCloseHandle(hSess);

  char* final_body = body_buf.data ? body_buf.data : http_strdup("");
  return http_make_response(status, status_text, final_body, body_buf.len,
                            resp_hdrs, full_url);
}

#else

static MylangHttpResponse* http_https_request_once(
    const char* method, const MylangUrl* u, const MylangHttpHeaders* hdrs,
    const char* body, size_t body_len, int32_t timeout_ms,
    const char* full_url) {
  (void)method;
  (void)u;
  (void)hdrs;
  (void)body;
  (void)body_len;
  (void)timeout_ms;
  (void)full_url;
  http_set_err("https requires Windows WinHTTP (or a TLS-enabled build)");
  return NULL;
}

#endif

/* ---- Plain HTTP/1.1 Socket Client ---- */

static MylangSock http_connect_host(const char* host, int32_t port,
                                    int32_t timeout_ms) {
  if (!http_wsa_init()) return MYLANG_BAD_SOCK;
  char port_str[16];
  snprintf(port_str, sizeof(port_str), "%d", port);

  struct addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  struct addrinfo* res = NULL;
  int rc = getaddrinfo(host, port_str, &hints, &res);
  if (rc != 0 || !res) {
    snprintf(g_http_err, sizeof(g_http_err), "DNS lookup failed for '%s'",
             host);
    return MYLANG_BAD_SOCK;
  }

  MylangSock sock = MYLANG_BAD_SOCK;
  for (struct addrinfo* ai = res; ai; ai = ai->ai_next) {
    MylangSock s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (s == MYLANG_BAD_SOCK) continue;
    http_set_nonblock(s, 1);
    int cr = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
    int ok = 0;
    if (cr == 0) {
      ok = 1;
    } else {
#ifdef _WIN32
      int err = WSAGetLastError();
      int in_prog = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
      int in_prog = (errno == EINPROGRESS);
#endif
      if (in_prog && http_wait_io(s, 1, timeout_ms) > 0) {
        int so_err = 0;
        socklen_t len = sizeof(so_err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&so_err, &len) == 0 &&
            so_err == 0) {
          ok = 1;
        }
      }
    }
    if (ok) {
      sock = s;
      break;
    }
    http_close_sock(s);
  }
  freeaddrinfo(res);
  if (sock == MYLANG_BAD_SOCK) {
    snprintf(g_http_err, sizeof(g_http_err), "failed to connect to %s:%d", host,
             port);
  }
  return sock;
}

static MylangHttpConn* http_send_start_internal(const char* method,
                                                const char* raw_url,
                                                const MylangHttpHeaders* hdrs,
                                                const char* body,
                                                size_t body_len,
                                                int32_t timeout_ms) {
  g_http_err[0] = '\0';
  if (!method || !method[0]) method = "GET";
  if (timeout_ms <= 0) timeout_ms = 10000;
  if (!body) {
    body = "";
    body_len = 0;
  }

  MylangUrl* u = (MylangUrl*)mylang_http_parse_url(raw_url);
  if (!u) return NULL;

  if (strcmp(u->scheme, "https") == 0) {
    MylangHttpResponse* resp = http_https_request_once(
        method, u, hdrs, body, body_len, timeout_ms, raw_url);
    mylang_http_url_free(u);
    if (!resp) return NULL;
    MylangHttpConn* conn = (MylangHttpConn*)mylang_calloc(1, sizeof(*conn));
    if (!conn) exit(1);
    conn->sock = MYLANG_BAD_SOCK;
    conn->timeout_ms = timeout_ms;
    conn->url = http_strdup(raw_url);
    conn->precomputed_resp = resp;
    return conn;
  }
  if (strcmp(u->scheme, "http") != 0) {
    mylang_http_url_free(u);
    http_set_err("unsupported URL scheme (expected http or https)");
    return NULL;
  }

  MylangSock s = http_connect_host(u->host, u->port, timeout_ms);
  if (s == MYLANG_BAD_SOCK) {
    mylang_http_url_free(u);
    return NULL;
  }

  HttpBuf req = {NULL, 0, 0};
  hb_append_cstr(&req, method);
  hb_push(&req, ' ');
  hb_append_cstr(&req, u->path);
  if (u->query[0]) {
    hb_push(&req, '?');
    hb_append_cstr(&req, u->query);
  }
  hb_append_cstr(&req, " HTTP/1.1\r\n");

  if (!hdrs || !mylang_http_headers_has((void*)hdrs, "Host")) {
    hb_append_cstr(&req, "Host: ");
    hb_append_host_port(&req, u);
    hb_append_cstr(&req, "\r\n");
  }
  if (!hdrs || !mylang_http_headers_has((void*)hdrs, "User-Agent")) {
    hb_append_cstr(&req, "User-Agent: " MYLANG_HTTP_USER_AGENT "\r\n");
  }
  if (!hdrs || !mylang_http_headers_has((void*)hdrs, "Connection")) {
    hb_append_cstr(&req, "Connection: close\r\n");
  }
  if (body_len > 0 &&
      (!hdrs || !mylang_http_headers_has((void*)hdrs, "Content-Length"))) {
    char cl[48];
    snprintf(cl, sizeof(cl), "Content-Length: %zu\r\n", body_len);
    hb_append_cstr(&req, cl);
  }
  if (hdrs) {
    for (int32_t i = 0; i < hdrs->len; ++i) {
      hb_append_cstr(&req, hdrs->items[i].key);
      hb_append_cstr(&req, ": ");
      hb_append_cstr(&req, hdrs->items[i].val);
      hb_append_cstr(&req, "\r\n");
    }
  }
  hb_append_cstr(&req, "\r\n");
  if (body_len > 0) hb_append(&req, body, body_len);

  int ok = http_send_all(s, req.data, req.len, timeout_ms);
  mylang_free(req.data);
  mylang_http_url_free(u);
  if (!ok) {
    http_close_sock(s);
    return NULL;
  }

  MylangHttpConn* conn = (MylangHttpConn*)mylang_calloc(1, sizeof(*conn));
  if (!conn) exit(1);
  conn->sock = s;
  conn->timeout_ms = timeout_ms;
  conn->url = http_strdup(raw_url);
  return conn;
}

void* mylang_http_send_start(const char* method, const char* raw_url,
                             void* headers_ptr, const char* body,
                             int32_t timeout_ms) {
  size_t blen = body ? strlen(body) : 0;
  return http_send_start_internal(method, raw_url,
                                  (const MylangHttpHeaders*)headers_ptr, body,
                                  blen, timeout_ms);
}

void* mylang_http_send_start_raw(const char* method, const char* raw_url,
                                 const char* headers_raw, const char* body,
                                 int32_t timeout_ms) {
  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)mylang_http_headers_new();
  if (headers_raw && headers_raw[0]) {
    http_parse_header_lines(headers_raw, strlen(headers_raw), hdrs);
  }
  size_t blen = body ? strlen(body) : 0;
  void* conn =
      http_send_start_internal(method, raw_url, hdrs, body, blen, timeout_ms);
  mylang_http_headers_free(hdrs);
  return conn;
}

void* mylang_http_send_finish(void* conn_ptr) {
  MylangHttpConn* conn = (MylangHttpConn*)conn_ptr;
  if (!conn) {
    http_set_err("null connection");
    return NULL;
  }
  if (conn->precomputed_resp) {
    MylangHttpResponse* r = conn->precomputed_resp;
    mylang_free(conn->url);
    mylang_free(conn);
    return r;
  }
  MylangSock s = conn->sock;
  int32_t timeout_ms = conn->timeout_ms;
  char* url_copy = conn->url;
  mylang_free(conn);

  HttpBuf raw = {NULL, 0, 0};
  size_t hdr_end = 0, sep_len = 0;
  int got_hdr = 0;
  char tmp[4096];

  for (;;) {
    int w = http_wait_io(s, 0, timeout_ms);
    if (w < 0) {
      http_close_sock(s);
      mylang_free(raw.data);
      mylang_free(url_copy);
      http_set_err("socket error while reading response");
      return NULL;
    }
    if (w == 0) {
      http_close_sock(s);
      mylang_free(raw.data);
      mylang_free(url_copy);
      http_set_err("timed out waiting for HTTP response");
      return NULL;
    }
#ifdef _WIN32
    int n = recv(s, tmp, sizeof(tmp), 0);
#else
    ssize_t n = recv(s, tmp, sizeof(tmp), 0);
#endif
    if (n < 0) {
#ifndef _WIN32
      if (errno == EINTR) continue;
#endif
      http_close_sock(s);
      mylang_free(raw.data);
      mylang_free(url_copy);
      http_set_err("recv failed on HTTP response");
      return NULL;
    }
    if (n == 0) break;
    hb_append(&raw, tmp, (size_t)n);
    if (!got_hdr &&
        http_find_header_end(raw.data, raw.len, &hdr_end, &sep_len)) {
      got_hdr = 1;
      break;
    }
  }

  if (!got_hdr) {
    http_close_sock(s);
    mylang_free(raw.data);
    mylang_free(url_copy);
    http_set_err("incomplete HTTP response headers");
    return NULL;
  }

  /* Parse status line */
  size_t line_end = 0;
  while (line_end < hdr_end && raw.data[line_end] != '\n') line_end++;
  size_t sl_end = line_end;
  if (sl_end > 0 && raw.data[sl_end - 1] == '\r') sl_end--;
  if (sl_end < 12 || http_strncasecmp(raw.data, "HTTP/", 5) != 0) {
    http_close_sock(s);
    mylang_free(raw.data);
    mylang_free(url_copy);
    http_set_err("invalid HTTP status line");
    return NULL;
  }
  const char* sp = NULL;
  for (size_t i = 0; i < sl_end; ++i) {
    if (raw.data[i] == ' ') {
      sp = raw.data + i + 1;
      break;
    }
  }
  if (!sp || sp >= raw.data + sl_end) {
    http_close_sock(s);
    mylang_free(raw.data);
    mylang_free(url_copy);
    http_set_err("malformed HTTP status line");
    return NULL;
  }
  int32_t status = atoi(sp);
  while (sp < raw.data + sl_end && *sp >= '0' && *sp <= '9') sp++;
  while (sp < raw.data + sl_end && *sp == ' ') sp++;
  char* status_text = http_strdup_n(sp, (size_t)((raw.data + sl_end) - sp));

  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)mylang_http_headers_new();
  if (line_end + 1 < hdr_end) {
    http_parse_header_lines(raw.data + line_end + 1, hdr_end - (line_end + 1),
                            hdrs);
  }

  size_t body_start = hdr_end + sep_len;
  const char* te = mylang_http_headers_get(hdrs, "Transfer-Encoding");
  const char* cl_s = mylang_http_headers_get(hdrs, "Content-Length");
  int is_chunked = http_strcasestr_has(te, "chunked");
  int64_t content_len = cl_s[0] ? (int64_t)strtoll(cl_s, NULL, 10) : -1;

  HttpChunkState cst = {0, 0};
  HttpBuf dec_out = {NULL, 0, 0};

  /* Read remaining body (O(N) incremental chunked decoding) */
  for (;;) {
    size_t have = raw.len - body_start;
    if (!is_chunked && content_len >= 0 && (int64_t)have >= content_len) break;
    if (is_chunked) {
      int cr =
          http_decode_chunked_step(raw.data + body_start, have, &cst, &dec_out);
      if (cr != 0) break;
    }
    int w = http_wait_io(s, 0, timeout_ms);
    if (w <= 0) break;
#ifdef _WIN32
    int n = recv(s, tmp, sizeof(tmp), 0);
#else
    ssize_t n = recv(s, tmp, sizeof(tmp), 0);
#endif
    if (n <= 0) break;
    hb_append(&raw, tmp, (size_t)n);
  }
  http_close_sock(s);

  char* body = NULL;
  size_t body_len = 0;
  size_t have = raw.len - body_start;
  if (is_chunked) {
    body = dec_out.data ? dec_out.data : http_strdup("");
    body_len = dec_out.len;
  } else if (content_len >= 0) {
    size_t take = have < (size_t)content_len ? have : (size_t)content_len;
    body = http_strdup_n(raw.data + body_start, take);
    body_len = take;
    mylang_free(dec_out.data);
  } else {
    body = http_strdup_n(raw.data + body_start, have);
    body_len = have;
    mylang_free(dec_out.data);
  }
  mylang_free(raw.data);

  MylangHttpResponse* resp =
      http_make_response(status, status_text, body, body_len, hdrs, url_copy);
  mylang_free(url_copy);
  return resp;
}

static int http_is_redirect_status(int32_t s) {
  return s == 301 || s == 302 || s == 303 || s == 307 || s == 308;
}

static void* http_request_with_redirects(const char* method, const char* url,
                                         const MylangHttpHeaders* init_hdrs,
                                         const char* body, size_t body_len,
                                         int32_t timeout_ms,
                                         int32_t max_redirects) {
  if (max_redirects < 0) max_redirects = 10;
  char* cur_method = http_strdup(method && method[0] ? method : "GET");
  char* cur_url = http_strdup(url ? url : "");
  MylangHttpHeaders* cur_hdrs = http_headers_clone(init_hdrs);
  char* cur_body = body && body_len > 0 ? http_strdup_n(body, body_len) : http_strdup("");
  size_t cur_body_len = body ? body_len : 0;

  MylangHttpResponse* resp = NULL;
  for (int32_t hop = 0;; ++hop) {
    void* conn = http_send_start_internal(cur_method, cur_url, cur_hdrs,
                                          cur_body, cur_body_len, timeout_ms);
    if (!conn) {
      resp = NULL;
      break;
    }
    resp = (MylangHttpResponse*)mylang_http_send_finish(conn);
    if (!resp) break;

    if (!http_is_redirect_status(resp->status) || max_redirects == 0) break;
    const char* loc = mylang_http_headers_get(resp->headers, "Location");
    if (!loc || !loc[0]) break;

    if (hop >= max_redirects) {
      mylang_free(resp->status_text);
      mylang_free(resp->body);
      mylang_free(resp->final_url);
      mylang_http_headers_free(resp->headers);
      mylang_free(resp);
      resp = NULL;
      http_set_err("too many redirects");
      break;
    }

    MylangUrl* base_u = (MylangUrl*)mylang_http_parse_url(cur_url);
    if (!base_u) break;
    char* next_url = http_resolve_redirect_url(base_u, loc);
    MylangUrl* next_u = (MylangUrl*)mylang_http_parse_url(next_url);
    if (next_u) {
      if (http_strcasecmp(base_u->host, next_u->host) != 0 ||
          http_strcasecmp(base_u->scheme, next_u->scheme) != 0) {
        http_headers_remove(cur_hdrs, "Authorization");
      }
      mylang_http_url_free(next_u);
    }
    mylang_http_url_free(base_u);

    int32_t st = resp->status;
    mylang_free(resp->status_text);
    mylang_free(resp->body);
    mylang_free(resp->final_url);
    mylang_http_headers_free(resp->headers);
    mylang_free(resp);
    resp = NULL;

    if (st == 303 ||
        ((st == 301 || st == 302) && http_strcasecmp(cur_method, "POST") == 0)) {
      mylang_free(cur_method);
      cur_method = http_strdup("GET");
      mylang_free(cur_body);
      cur_body = http_strdup("");
      cur_body_len = 0;
      http_headers_remove(cur_hdrs, "Content-Type");
      http_headers_remove(cur_hdrs, "Content-Length");
    }
    http_headers_remove(cur_hdrs, "Host");
    mylang_free(cur_url);
    cur_url = next_url;
  }

  mylang_free(cur_method);
  mylang_free(cur_url);
  mylang_free(cur_body);
  mylang_http_headers_free(cur_hdrs);
  return resp;
}

void* mylang_http_request(const char* method, const char* url,
                          void* headers_ptr, const char* body,
                          int32_t timeout_ms) {
  size_t blen = body ? strlen(body) : 0;
  return http_request_with_redirects(method, url,
                                     (const MylangHttpHeaders*)headers_ptr,
                                     body, blen, timeout_ms, 10);
}

void* mylang_http_request_ex(const char* method, const char* url,
                             const char* headers_raw, const char* body,
                             int32_t timeout_ms, int32_t max_redirects) {
  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)mylang_http_headers_new();
  if (headers_raw && headers_raw[0]) {
    http_parse_header_lines(headers_raw, strlen(headers_raw), hdrs);
  }
  size_t blen = body ? strlen(body) : 0;
  void* res = http_request_with_redirects(method, url, hdrs, body, blen,
                                          timeout_ms, max_redirects);
  mylang_http_headers_free(hdrs);
  return res;
}

int32_t mylang_http_res_status(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->status : 0;
}
const char* mylang_http_res_status_text(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->status_text : "";
}
const char* mylang_http_res_body(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->body : "";
}
int32_t mylang_http_res_body_len(void* rp) {
  return rp ? (int32_t)((MylangHttpResponse*)rp)->body_len : 0;
}
const char* mylang_http_res_url(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->final_url : "";
}
void* mylang_http_res_headers(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->headers : NULL;
}

int32_t mylang_http_res_save_body(void* rp, const char* path) {
  MylangHttpResponse* r = (MylangHttpResponse*)rp;
  if (!r || !path || !path[0]) {
    http_set_err("invalid response or file path");
    return 0;
  }
  FILE* f = fopen(path, "wb");
  if (!f) {
    snprintf(g_http_err, sizeof(g_http_err), "cannot open '%s' for writing",
             path);
    return 0;
  }
  int ok = 1;
  if (r->body_len > 0) {
    size_t w = fwrite(r->body, 1, r->body_len, f);
    if (w != r->body_len) {
      http_set_err("failed to write full response body to file");
      ok = 0;
    }
  }
  fclose(f);
  return ok ? 1 : 0;
}

void mylang_http_res_free(void* rp) {
  MylangHttpResponse* r = (MylangHttpResponse*)rp;
  if (!r) return;
  mylang_free(r->status_text);
  mylang_free(r->body);
  mylang_free(r->final_url);
  mylang_http_headers_free(r->headers);
  mylang_free(r);
}

int32_t mylang_http_download(const char* url, const char* dest_path,
                             const char* headers_raw, int32_t timeout_ms,
                             int32_t max_redirects) {
  void* rp = mylang_http_request_ex("GET", url, headers_raw, "", timeout_ms,
                                    max_redirects);
  if (!rp) return -1;
  MylangHttpResponse* r = (MylangHttpResponse*)rp;
  if (r->status < 200 || r->status >= 300) {
    snprintf(g_http_err, sizeof(g_http_err), "HTTP download failed (status %d)",
             r->status);
    mylang_http_res_free(rp);
    return -1;
  }
  int32_t n = (int32_t)r->body_len;
  int32_t saved = mylang_http_res_save_body(rp, dest_path);
  mylang_http_res_free(rp);
  return saved ? n : -1;
}

/* ---- HTTP/1.1 Server ---- */

typedef struct {
  MylangSock sock;
  int32_t port;
} MylangHttpServer;

typedef struct {
  MylangSock sock;
  char* method;
  char* path;
  char* query;
  char* body;
  size_t body_len;
  MylangHttpHeaders* headers;
  int replied;
} MylangHttpIncoming;

void* mylang_http_listen(const char* host, int32_t port) {
  g_http_err[0] = '\0';
  if (!http_wsa_init()) return NULL;
  if (!host || !host[0]) host = "127.0.0.1";

  char port_str[16];
  snprintf(port_str, sizeof(port_str), "%d", port);

  struct addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;

  struct addrinfo* res = NULL;
  if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
    http_set_err("getaddrinfo failed for server bind");
    return NULL;
  }

  MylangSock s = MYLANG_BAD_SOCK;
  for (struct addrinfo* ai = res; ai; ai = ai->ai_next) {
    MylangSock cand = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (cand == MYLANG_BAD_SOCK) continue;
    int yes = 1;
    setsockopt(cand, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
    if (bind(cand, ai->ai_addr, (int)ai->ai_addrlen) == 0) {
      s = cand;
      break;
    }
    http_close_sock(cand);
  }
  freeaddrinfo(res);
  if (s == MYLANG_BAD_SOCK) {
    http_set_err("bind() failed");
    return NULL;
  }

  if (listen(s, 16) != 0) {
    http_close_sock(s);
    http_set_err("listen() failed");
    return NULL;
  }

  struct sockaddr_storage ss;
  socklen_t slen = sizeof(ss);
  int32_t bound_port = port;
  if (getsockname(s, (struct sockaddr*)&ss, &slen) == 0) {
    if (ss.ss_family == AF_INET) {
      bound_port = (int32_t)ntohs(((struct sockaddr_in*)&ss)->sin_port);
    } else if (ss.ss_family == AF_INET6) {
      bound_port = (int32_t)ntohs(((struct sockaddr_in6*)&ss)->sin6_port);
    }
  }

  MylangHttpServer* srv = (MylangHttpServer*)mylang_calloc(1, sizeof(*srv));
  if (!srv) exit(1);
  srv->sock = s;
  srv->port = bound_port;
  return srv;
}

int32_t mylang_http_server_port(void* sp) {
  return sp ? ((MylangHttpServer*)sp)->port : 0;
}

void mylang_http_server_close(void* sp) {
  MylangHttpServer* srv = (MylangHttpServer*)sp;
  if (!srv) return;
  http_close_sock(srv->sock);
  mylang_free(srv);
}

void* mylang_http_accept(void* sp, int32_t timeout_ms) {
  g_http_err[0] = '\0';
  MylangHttpServer* srv = (MylangHttpServer*)sp;
  if (!srv) {
    http_set_err("null server");
    return NULL;
  }
  if (timeout_ms >= 0) {
    int w = http_wait_io(srv->sock, 0, timeout_ms);
    if (w == 0) {
      http_set_err("accept timed out");
      return NULL;
    }
    if (w < 0) {
      http_set_err("poll failed on accept");
      return NULL;
    }
  }
  MylangSock cs = accept(srv->sock, NULL, NULL);
  if (cs == MYLANG_BAD_SOCK) {
    http_set_err("accept() failed");
    return NULL;
  }

  HttpBuf raw = {NULL, 0, 0};
  size_t hdr_end = 0, sep_len = 0;
  int got_hdr = 0;
  char tmp[4096];
  int32_t io_to = timeout_ms > 0 ? timeout_ms : 5000;

  for (;;) {
    int w = http_wait_io(cs, 0, io_to);
    if (w <= 0) break;
#ifdef _WIN32
    int n = recv(cs, tmp, sizeof(tmp), 0);
#else
    ssize_t n = recv(cs, tmp, sizeof(tmp), 0);
#endif
    if (n <= 0) break;
    hb_append(&raw, tmp, (size_t)n);
    if (http_find_header_end(raw.data, raw.len, &hdr_end, &sep_len)) {
      got_hdr = 1;
      break;
    }
  }

  if (!got_hdr) {
    http_close_sock(cs);
    mylang_free(raw.data);
    http_set_err("incomplete HTTP request");
    return NULL;
  }

  size_t line_end = 0;
  while (line_end < hdr_end && raw.data[line_end] != '\n') line_end++;
  size_t rl_end = line_end;
  if (rl_end > 0 && raw.data[rl_end - 1] == '\r') rl_end--;

  const char* sp1 = NULL;
  const char* sp2 = NULL;
  for (size_t i = 0; i < rl_end; ++i) {
    if (raw.data[i] == ' ') {
      if (!sp1)
        sp1 = raw.data + i;
      else if (!sp2) {
        sp2 = raw.data + i;
        break;
      }
    }
  }
  if (!sp1 || !sp2) {
    http_close_sock(cs);
    mylang_free(raw.data);
    http_set_err("malformed HTTP request line");
    return NULL;
  }

  char* method = http_strdup_n(raw.data, (size_t)(sp1 - raw.data));
  const char* target = sp1 + 1;
  size_t target_len = (size_t)(sp2 - target);
  const char* qmark = NULL;
  for (size_t i = 0; i < target_len; ++i) {
    if (target[i] == '?') {
      qmark = target + i;
      break;
    }
  }
  char* path = qmark ? http_strdup_n(target, (size_t)(qmark - target))
                     : http_strdup_n(target, target_len);
  char* query =
      qmark
          ? http_strdup_n(qmark + 1, target_len - (size_t)(qmark - target) - 1)
          : http_strdup("");

  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)mylang_http_headers_new();
  if (line_end + 1 < hdr_end) {
    http_parse_header_lines(raw.data + line_end + 1, hdr_end - (line_end + 1),
                            hdrs);
  }

  size_t body_start = hdr_end + sep_len;
  const char* te = mylang_http_headers_get(hdrs, "Transfer-Encoding");
  const char* cl_s = mylang_http_headers_get(hdrs, "Content-Length");
  int is_chunked = http_strcasestr_has(te, "chunked");
  int64_t content_len = cl_s[0] ? (int64_t)strtoll(cl_s, NULL, 10) : 0;

  char* body = NULL;
  size_t body_len = 0;
  if (is_chunked) {
    HttpChunkState cst = {0, 0};
    HttpBuf dec_out = {NULL, 0, 0};
    for (;;) {
      size_t have = raw.len - body_start;
      int cr =
          http_decode_chunked_step(raw.data + body_start, have, &cst, &dec_out);
      if (cr != 0) break;
      int w = http_wait_io(cs, 0, io_to);
      if (w <= 0) break;
#ifdef _WIN32
      int n = recv(cs, tmp, sizeof(tmp), 0);
#else
      ssize_t n = recv(cs, tmp, sizeof(tmp), 0);
#endif
      if (n <= 0) break;
      hb_append(&raw, tmp, (size_t)n);
    }
    body = dec_out.data ? dec_out.data : http_strdup("");
    body_len = dec_out.len;
  } else {
    while (content_len > 0 && (int64_t)(raw.len - body_start) < content_len) {
      int w = http_wait_io(cs, 0, io_to);
      if (w <= 0) break;
#ifdef _WIN32
      int n = recv(cs, tmp, sizeof(tmp), 0);
#else
      ssize_t n = recv(cs, tmp, sizeof(tmp), 0);
#endif
      if (n <= 0) break;
      hb_append(&raw, tmp, (size_t)n);
    }
    size_t have = raw.len - body_start;
    size_t take = (content_len > 0 && have > (size_t)content_len)
                      ? (size_t)content_len
                      : have;
    body = http_strdup_n(raw.data + body_start, take);
    body_len = take;
  }
  mylang_free(raw.data);

  MylangHttpIncoming* req =
      (MylangHttpIncoming*)mylang_calloc(1, sizeof(*req));
  if (!req) exit(1);
  req->sock = cs;
  req->method = method;
  req->path = path;
  req->query = query;
  req->body = body;
  req->body_len = body_len;
  req->headers = hdrs;
  return req;
}

const char* mylang_http_req_method(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->method : "";
}
const char* mylang_http_req_path(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->path : "";
}
const char* mylang_http_req_query(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->query : "";
}
const char* mylang_http_req_body(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->body : "";
}
int32_t mylang_http_req_body_len(void* rp) {
  return rp ? (int32_t)((MylangHttpIncoming*)rp)->body_len : 0;
}
void* mylang_http_req_headers(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->headers : NULL;
}

static const char* http_reason_phrase(int32_t status) {
  switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 303: return "See Other";
    case 304: return "Not Modified";
    case 307: return "Temporary Redirect";
    case 308: return "Permanent Redirect";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 409: return "Conflict";
    case 410: return "Gone";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Entity";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    case 504: return "Gateway Timeout";
    default: return "Unknown";
  }
}

static int32_t http_req_reply_bytes(MylangHttpIncoming* req, int32_t status,
                                    const char* content_type, const char* body,
                                    size_t blen,
                                    const MylangHttpHeaders* eh) {
  if (!req || req->replied) return 0;
  if (!content_type || !content_type[0])
    content_type = "text/plain; charset=utf-8";

  HttpBuf resp = {NULL, 0, 0};
  char head[128];
  snprintf(head, sizeof(head), "HTTP/1.1 %d %s\r\n", status,
           http_reason_phrase(status));
  hb_append_cstr(&resp, head);
  hb_append_cstr(&resp, "Content-Type: ");
  hb_append_cstr(&resp, content_type);
  hb_append_cstr(&resp, "\r\n");
  snprintf(head, sizeof(head), "Content-Length: %zu\r\n", blen);
  hb_append_cstr(&resp, head);
  hb_append_cstr(&resp, "Connection: close\r\n");

  if (eh) {
    for (int32_t i = 0; i < eh->len; ++i) {
      hb_append_sanitized(&resp, eh->items[i].key);
      hb_append_cstr(&resp, ": ");
      hb_append_sanitized(&resp, eh->items[i].val);
      hb_append_cstr(&resp, "\r\n");
    }
  }
  hb_append_cstr(&resp, "\r\n");
  if (blen > 0 && body) hb_append(&resp, body, blen);

  int ok = http_send_all(req->sock, resp.data, resp.len, 5000);
  mylang_free(resp.data);
  http_close_sock(req->sock);
  req->sock = MYLANG_BAD_SOCK;
  req->replied = 1;
  return ok ? 1 : 0;
}

int32_t mylang_http_req_reply(void* rp, int32_t status,
                              const char* content_type, const char* body,
                              void* extra_headers) {
  size_t blen = body ? strlen(body) : 0;
  return http_req_reply_bytes((MylangHttpIncoming*)rp, status, content_type,
                              body, blen,
                              (const MylangHttpHeaders*)extra_headers);
}

int32_t mylang_http_req_reply_raw(void* rp, int32_t status,
                                  const char* content_type, const char* body,
                                  const char* extra_headers_raw) {
  MylangHttpHeaders* eh = (MylangHttpHeaders*)mylang_http_headers_new();
  if (extra_headers_raw && extra_headers_raw[0]) {
    http_parse_header_lines(extra_headers_raw, strlen(extra_headers_raw), eh);
  }
  size_t blen = body ? strlen(body) : 0;
  int32_t ok = http_req_reply_bytes((MylangHttpIncoming*)rp, status,
                                    content_type, body, blen, eh);
  mylang_http_headers_free(eh);
  return ok;
}

int32_t mylang_http_req_reply_file(void* rp, int32_t status,
                                   const char* content_type,
                                   const char* file_path,
                                   const char* extra_headers_raw) {
  if (!file_path || !file_path[0]) {
    http_set_err("empty file path for reply_file");
    return 0;
  }
  FILE* f = fopen(file_path, "rb");
  if (!f) {
    snprintf(g_http_err, sizeof(g_http_err), "cannot open file '%s'",
             file_path);
    return 0;
  }
  HttpBuf buf = {NULL, 0, 0};
  char tmp[4096];
  size_t n;
  while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) {
    hb_append(&buf, tmp, n);
  }
  fclose(f);

  MylangHttpHeaders* eh = (MylangHttpHeaders*)mylang_http_headers_new();
  if (extra_headers_raw && extra_headers_raw[0]) {
    http_parse_header_lines(extra_headers_raw, strlen(extra_headers_raw), eh);
  }
  int32_t ok = http_req_reply_bytes((MylangHttpIncoming*)rp, status,
                                    content_type, buf.data, buf.len, eh);
  mylang_free(buf.data);
  mylang_http_headers_free(eh);
  return ok;
}

void mylang_http_req_free(void* rp) {
  MylangHttpIncoming* req = (MylangHttpIncoming*)rp;
  if (!req) return;
  if (req->sock != MYLANG_BAD_SOCK) http_close_sock(req->sock);
  mylang_free(req->method);
  mylang_free(req->path);
  mylang_free(req->query);
  mylang_free(req->body);
  mylang_http_headers_free(req->headers);
  mylang_free(req);
}
