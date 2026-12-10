/* Portable HTTP/1.1 client, server, URL, and header helpers (included by mylang_rt.c). */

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

void mylang_http_headers_set(void* hp, const char* key, const char* val) {
  MylangHttpHeaders* h = (MylangHttpHeaders*)hp;
  if (!h || !key) return;
  if (!val) val = "";
  for (int32_t i = 0; i < h->len; ++i) {
    if (http_strcasecmp(h->items[i].key, key) == 0) {
      mylang_free(h->items[i].val);
      h->items[i].val = http_strdup(val);
      return;
    }
  }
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
    http_set_err("URL missing scheme (expected http://...)");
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
  char* path = (p > path_start) ? http_strdup_n(path_start, (size_t)(p - path_start))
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
        mylang_http_headers_set(out, key, val);
        mylang_free(key);
        mylang_free(val);
      }
    }
    pos = eol + 1;
  }
}

static int http_decode_chunked(const char* raw, size_t raw_len, HttpBuf* out) {
  size_t pos = 0;
  while (pos < raw_len) {
    size_t eol = pos;
    while (eol < raw_len && raw[eol] != '\n') eol++;
    if (eol >= raw_len) return 0;
    size_t line_end = eol;
    if (line_end > pos && raw[line_end - 1] == '\r') line_end--;
    size_t chunk_sz = 0;
    int got_digit = 0;
    for (size_t i = pos; i < line_end; ++i) {
      if (raw[i] == ';') break;
      if (raw[i] == ' ' || raw[i] == '\t') continue;
      int hv = http_hex_val((unsigned char)raw[i]);
      if (hv < 0) return -1;
      chunk_sz = (chunk_sz << 4) | (size_t)hv;
      got_digit = 1;
    }
    if (!got_digit) return -1;
    pos = eol + 1;
    if (chunk_sz == 0) return 1;
    if (pos + chunk_sz > raw_len) return 0;
    hb_append(out, raw + pos, chunk_sz);
    pos += chunk_sz;
    if (pos < raw_len && raw[pos] == '\r') pos++;
    if (pos < raw_len && raw[pos] == '\n') pos++;
  }
  return 0;
}

/* ---- HTTP/1.1 Client ---- */

typedef struct {
  MylangSock sock;
  int32_t timeout_ms;
} MylangHttpConn;

typedef struct {
  int32_t status;
  char* status_text;
  char* body;
  MylangHttpHeaders* headers;
} MylangHttpResponse;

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
    snprintf(g_http_err, sizeof(g_http_err), "DNS lookup failed for '%s'", host);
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

void* mylang_http_send_start(const char* method, const char* raw_url,
                             void* headers_ptr, const char* body,
                             int32_t timeout_ms) {
  g_http_err[0] = '\0';
  if (!method || !method[0]) method = "GET";
  if (timeout_ms <= 0) timeout_ms = 10000;
  if (!body) body = "";

  MylangUrl* u = (MylangUrl*)mylang_http_parse_url(raw_url);
  if (!u) return NULL;
  if (strcmp(u->scheme, "https") == 0) {
    mylang_http_url_free(u);
    http_set_err("https is not supported (plain HTTP/1.1 only)");
    return NULL;
  }
  if (strcmp(u->scheme, "http") != 0) {
    mylang_http_url_free(u);
    http_set_err("unsupported URL scheme (expected http)");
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

  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)headers_ptr;
  if (!hdrs || !mylang_http_headers_has(hdrs, "Host")) {
    hb_append_cstr(&req, "Host: ");
    hb_append_cstr(&req, u->host);
    if (u->port != 80) {
      char pbuf[16];
      snprintf(pbuf, sizeof(pbuf), ":%d", u->port);
      hb_append_cstr(&req, pbuf);
    }
    hb_append_cstr(&req, "\r\n");
  }
  if (!hdrs || !mylang_http_headers_has(hdrs, "User-Agent")) {
    hb_append_cstr(&req, "User-Agent: mylang-http/0.18\r\n");
  }
  if (!hdrs || !mylang_http_headers_has(hdrs, "Connection")) {
    hb_append_cstr(&req, "Connection: close\r\n");
  }
  size_t body_len = strlen(body);
  if (body_len > 0 &&
      (!hdrs || !mylang_http_headers_has(hdrs, "Content-Length"))) {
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
  return conn;
}

void* mylang_http_send_finish(void* conn_ptr) {
  MylangHttpConn* conn = (MylangHttpConn*)conn_ptr;
  if (!conn) {
    http_set_err("null connection");
    return NULL;
  }
  MylangSock s = conn->sock;
  int32_t timeout_ms = conn->timeout_ms;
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
      http_set_err("socket error while reading response");
      return NULL;
    }
    if (w == 0) {
      http_close_sock(s);
      mylang_free(raw.data);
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
      http_set_err("recv failed on HTTP response");
      return NULL;
    }
    if (n == 0) break;
    hb_append(&raw, tmp, (size_t)n);
    if (!got_hdr && http_find_header_end(raw.data, raw.len, &hdr_end, &sep_len)) {
      got_hdr = 1;
      break;
    }
  }

  if (!got_hdr) {
    http_close_sock(s);
    mylang_free(raw.data);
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
  int is_chunked = (te[0] && strstr(te, "chunked") != NULL);
  int64_t content_len = cl_s[0] ? (int64_t)strtoll(cl_s, NULL, 10) : -1;

  /* Read remaining body */
  for (;;) {
    size_t have = raw.len - body_start;
    if (!is_chunked && content_len >= 0 && (int64_t)have >= content_len) break;
    if (is_chunked) {
      HttpBuf test_out = {NULL, 0, 0};
      int cr = http_decode_chunked(raw.data + body_start, have, &test_out);
      mylang_free(test_out.data);
      if (cr == 1) break;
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
  size_t have = raw.len - body_start;
  if (is_chunked) {
    HttpBuf dec = {NULL, 0, 0};
    http_decode_chunked(raw.data + body_start, have, &dec);
    body = dec.data ? dec.data : http_strdup("");
  } else if (content_len >= 0) {
    size_t take = have < (size_t)content_len ? have : (size_t)content_len;
    body = http_strdup_n(raw.data + body_start, take);
  } else {
    body = http_strdup_n(raw.data + body_start, have);
  }
  mylang_free(raw.data);

  MylangHttpResponse* resp = (MylangHttpResponse*)mylang_calloc(1, sizeof(*resp));
  if (!resp) exit(1);
  resp->status = status;
  resp->status_text = status_text;
  resp->body = body;
  resp->headers = hdrs;
  return resp;
}

void* mylang_http_request(const char* method, const char* url,
                          void* headers_ptr, const char* body,
                          int32_t timeout_ms) {
  void* conn =
      mylang_http_send_start(method, url, headers_ptr, body, timeout_ms);
  if (!conn) return NULL;
  return mylang_http_send_finish(conn);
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
void* mylang_http_res_headers(void* rp) {
  return rp ? ((MylangHttpResponse*)rp)->headers : NULL;
}
void mylang_http_res_free(void* rp) {
  MylangHttpResponse* r = (MylangHttpResponse*)rp;
  if (!r) return;
  mylang_free(r->status_text);
  mylang_free(r->body);
  mylang_http_headers_free(r->headers);
  mylang_free(r);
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
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;

  struct addrinfo* res = NULL;
  if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
    http_set_err("getaddrinfo failed for server bind");
    return NULL;
  }

  MylangSock s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (s == MYLANG_BAD_SOCK) {
    freeaddrinfo(res);
    http_set_err("socket() failed");
    return NULL;
  }
  int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));

  if (bind(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
    freeaddrinfo(res);
    http_close_sock(s);
    http_set_err("bind() failed");
    return NULL;
  }
  freeaddrinfo(res);

  if (listen(s, 16) != 0) {
    http_close_sock(s);
    http_set_err("listen() failed");
    return NULL;
  }

  struct sockaddr_in sin;
  socklen_t slen = sizeof(sin);
  int32_t bound_port = port;
  if (getsockname(s, (struct sockaddr*)&sin, &slen) == 0) {
    bound_port = (int32_t)ntohs(sin.sin_port);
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
      qmark ? http_strdup_n(qmark + 1, target_len - (size_t)(qmark - target) - 1)
            : http_strdup("");

  MylangHttpHeaders* hdrs = (MylangHttpHeaders*)mylang_http_headers_new();
  if (line_end + 1 < hdr_end) {
    http_parse_header_lines(raw.data + line_end + 1, hdr_end - (line_end + 1),
                            hdrs);
  }

  size_t body_start = hdr_end + sep_len;
  const char* cl_s = mylang_http_headers_get(hdrs, "Content-Length");
  int64_t content_len = cl_s[0] ? strtoll(cl_s, NULL, 10) : 0;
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
  char* body = http_strdup_n(raw.data + body_start, take);
  mylang_free(raw.data);

  MylangHttpIncoming* req = (MylangHttpIncoming*)mylang_calloc(1, sizeof(*req));
  if (!req) exit(1);
  req->sock = cs;
  req->method = method;
  req->path = path;
  req->query = query;
  req->body = body;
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
void* mylang_http_req_headers(void* rp) {
  return rp ? ((MylangHttpIncoming*)rp)->headers : NULL;
}

static const char* http_reason_phrase(int32_t status) {
  switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 500: return "Internal Server Error";
    default: return "OK";
  }
}

int32_t mylang_http_req_reply(void* rp, int32_t status, const char* content_type,
                              const char* body, void* extra_headers) {
  MylangHttpIncoming* req = (MylangHttpIncoming*)rp;
  if (!req || req->replied) return 0;
  if (!content_type || !content_type[0]) content_type = "text/plain; charset=utf-8";
  if (!body) body = "";
  size_t blen = strlen(body);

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

  MylangHttpHeaders* eh = (MylangHttpHeaders*)extra_headers;
  if (eh) {
    for (int32_t i = 0; i < eh->len; ++i) {
      hb_append_cstr(&resp, eh->items[i].key);
      hb_append_cstr(&resp, ": ");
      hb_append_cstr(&resp, eh->items[i].val);
      hb_append_cstr(&resp, "\r\n");
    }
  }
  hb_append_cstr(&resp, "\r\n");
  if (blen > 0) hb_append(&resp, body, blen);

  int ok = http_send_all(req->sock, resp.data, resp.len, 5000);
  mylang_free(resp.data);
  http_close_sock(req->sock);
  req->sock = MYLANG_BAD_SOCK;
  req->replied = 1;
  return ok ? 1 : 0;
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
