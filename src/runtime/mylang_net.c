/* Portable TCP client/server, DNS lookup, binary I/O, and Win32 SChannel TLS (implicit + STARTTLS) (included by mylang_rt.c). */

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <schannel.h>
#include <security.h>
#if defined(_MSC_VER)
#define MYLANG_NET_TLS_THREAD __declspec(thread)
#else
#define MYLANG_NET_TLS_THREAD _Thread_local
#endif
#else
#include <netinet/tcp.h>
#define MYLANG_NET_TLS_THREAD _Thread_local
#endif

static MYLANG_NET_TLS_THREAD char g_net_err[512] = {0};

static void net_set_err(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_net_err, sizeof(g_net_err), fmt, ap);
  va_end(ap);
}

const char* mylang_net_last_error(void) { return g_net_err; }

static int net_wsa_init(void) {
#ifdef _WIN32
  static int inited = 0;
  if (!inited) {
    WSADATA wsa;
    int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (rc != 0) {
      net_set_err("WSAStartup failed (%d)", rc);
      return 0;
    }
    inited = 1;
  }
#endif
  return 1;
}

static void net_close_sock(MylangSock s) {
  if (s == MYLANG_BAD_SOCK) return;
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}

static void net_set_sock_timeout(MylangSock s, int32_t timeout_ms) {
  if (s == MYLANG_BAD_SOCK || timeout_ms < 0) return;
#ifdef _WIN32
  DWORD tv = (DWORD)timeout_ms;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv));
#else
  struct timeval tv;
  tv.tv_sec = timeout_ms / 1000;
  tv.tv_usec = (timeout_ms % 1000) * 1000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

static int net_set_nonblock(MylangSock s, int nb) {
#ifdef _WIN32
  u_long mode = nb ? 1UL : 0UL;
  return ioctlsocket(s, FIONBIO, &mode) == 0 ? 1 : 0;
#else
  int flags = fcntl(s, F_GETFL, 0);
  if (flags < 0) return 0;
  if (nb) flags |= O_NONBLOCK;
  else flags &= ~O_NONBLOCK;
  return fcntl(s, F_SETFL, flags) == 0 ? 1 : 0;
#endif
}

static int net_wait_sock(MylangSock s, int for_write, int32_t timeout_ms) {
#ifdef _WIN32
  WSAPOLLFD pfd;
  pfd.fd = s;
  pfd.events = for_write ? POLLOUT : POLLIN;
  pfd.revents = 0;
  int rc = WSAPoll(&pfd, 1, timeout_ms);
  return rc > 0 ? 1 : (rc == 0 ? 0 : -1);
#else
  struct pollfd pfd;
  pfd.fd = s;
  pfd.events = for_write ? POLLOUT : POLLIN;
  pfd.revents = 0;
  int rc = poll(&pfd, 1, timeout_ms);
  return rc > 0 ? 1 : (rc == 0 ? 0 : -1);
#endif
}

/* ---- Dynamic SChannel loader (zero link-time dependency on secur32.lib) ---- */

#ifdef _WIN32
typedef PSecurityFunctionTableW(SEC_ENTRY* MylangInitSecIfWFn)(void);

static struct {
  int loaded;
  int ok;
  HMODULE mod;
  PSecurityFunctionTableW sspi;
} g_schannel = {0, 0, NULL, NULL};

static int net_schannel_init(void) {
  if (g_schannel.loaded) return g_schannel.ok;
  g_schannel.loaded = 1;
  HMODULE mod = LoadLibraryA("secur32.dll");
  if (!mod) {
    net_set_err("failed to load secur32.dll for TLS");
    return 0;
  }
  MylangInitSecIfWFn init_fn = (MylangInitSecIfWFn)(void*)GetProcAddress(mod, "InitSecurityInterfaceW");
  if (!init_fn) {
    net_set_err("secur32.dll missing InitSecurityInterfaceW");
    return 0;
  }
  PSecurityFunctionTableW tbl = init_fn();
  if (!tbl || !tbl->AcquireCredentialsHandleW || !tbl->InitializeSecurityContextW ||
      !tbl->EncryptMessage || !tbl->DecryptMessage || !tbl->QueryContextAttributesW ||
      !tbl->DeleteSecurityContext || !tbl->FreeCredentialsHandle || !tbl->FreeContextBuffer) {
    net_set_err("secur32.dll returned incomplete SSPI function table");
    return 0;
  }
  g_schannel.mod = mod;
  g_schannel.sspi = tbl;
  g_schannel.ok = 1;
  return 1;
}
#endif

/* ---- Stream & Listener structs ---- */

enum {
  MYLANG_NET_STATUS_OK = 0,
  MYLANG_NET_STATUS_EOF = 1,
  MYLANG_NET_STATUS_TIMEOUT = 2,
  MYLANG_NET_STATUS_ERR = 3
};

typedef struct {
  MylangSock sock;
  int32_t timeout_ms;
  int32_t is_tls;
  int32_t eof;
  int32_t timed_out;
  int32_t last_status;
  char peer_addr[64];
  int32_t peer_port;

  /* Plaintext read buffer (used for both plain TCP and TLS) */
  uint8_t* dec_buf;
  size_t dec_pos;
  size_t dec_len;
  size_t dec_cap;

#ifdef _WIN32
  CredHandle cred;
  CtxtHandle ctxt;
  int32_t has_cred;
  int32_t has_ctxt;
  char tls_host[256];
  SecPkgContext_StreamSizes sizes;
  uint8_t* enc_buf;
  size_t enc_len;
  size_t enc_cap;
#endif
} MylangNetStream;

typedef struct {
  MylangSock sock;
  int32_t local_port;
} MylangNetListener;

static void net_dec_ensure(MylangNetStream* st, size_t extra) {
  if (st->dec_pos > 0) {
    if (st->dec_len > st->dec_pos) {
      memmove(st->dec_buf, st->dec_buf + st->dec_pos, st->dec_len - st->dec_pos);
      st->dec_len -= st->dec_pos;
    } else {
      st->dec_len = 0;
    }
    st->dec_pos = 0;
  }
  if (st->dec_len + extra <= st->dec_cap) return;
  size_t ncap = st->dec_cap ? st->dec_cap * 2 : 4096;
  while (ncap < st->dec_len + extra) ncap *= 2;
  uint8_t* nb = (uint8_t*)mylang_alloc(ncap);
  if (!nb) exit(1);
  if (st->dec_len > 0 && st->dec_buf) memcpy(nb, st->dec_buf, st->dec_len);
  if (st->dec_buf) mylang_free(st->dec_buf);
  st->dec_buf = nb;
  st->dec_cap = ncap;
}

static void net_dec_append(MylangNetStream* st, const void* data, size_t n) {
  if (n == 0) return;
  net_dec_ensure(st, n);
  memcpy(st->dec_buf + st->dec_len, data, n);
  st->dec_len += n;
}

#ifdef _WIN32
static void net_enc_ensure(MylangNetStream* st, size_t extra) {
  if (st->enc_len + extra <= st->enc_cap) return;
  size_t ncap = st->enc_cap ? st->enc_cap * 2 : 16384;
  while (ncap < st->enc_len + extra) ncap *= 2;
  uint8_t* nb = (uint8_t*)mylang_alloc(ncap);
  if (!nb) exit(1);
  if (st->enc_len > 0 && st->enc_buf) memcpy(nb, st->enc_buf, st->enc_len);
  if (st->enc_buf) mylang_free(st->enc_buf);
  st->enc_buf = nb;
  st->enc_cap = ncap;
}
#endif

static int net_send_all_raw(MylangSock s, const uint8_t* data, size_t len) {
  size_t sent = 0;
  while (sent < len) {
#ifdef _WIN32
    int chunk = (len - sent > 0x3FFFFFFF) ? 0x3FFFFFFF : (int)(len - sent);
    int n = send(s, (const char*)(data + sent), chunk, 0);
    if (n <= 0) {
      net_set_err("socket send failed (WSA %d)", WSAGetLastError());
      return 0;
    }
#else
    ssize_t n = send(s, data + sent, len - sent, 0);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      net_set_err("socket send failed (%d)", errno);
      return 0;
    }
#endif
    sent += (size_t)n;
  }
  return 1;
}

/* ---- Win32 SChannel Handshake, Renegotiate, Encrypt, Decrypt, Shutdown ---- */

#ifdef _WIN32
static int net_tls_handshake_loop(MylangNetStream* st, wchar_t* whost, SECURITY_STATUS sc) {
  PSecurityFunctionTableW sspi = g_schannel.sspi;
  DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
  DWORD out_flags = 0;
  TimeStamp ts;

  while (sc == SEC_I_CONTINUE_NEEDED || sc == SEC_E_INCOMPLETE_MESSAGE || sc == SEC_I_INCOMPLETE_CREDENTIALS) {
    int need_creds_retry = (sc == SEC_I_INCOMPLETE_CREDENTIALS);
    if (!need_creds_retry && (st->enc_len == 0 || sc == SEC_E_INCOMPLETE_MESSAGE)) {
      net_enc_ensure(st, 8192);
      int n = recv(st->sock, (char*)(st->enc_buf + st->enc_len), (int)(st->enc_cap - st->enc_len), 0);
      if (n <= 0) {
        net_set_err("TLS handshake interrupted (recv=%d, WSA=%d)", n, WSAGetLastError());
        return 0;
      }
      st->enc_len += (size_t)n;
    }

    SecBuffer in_bufs[2];
    in_bufs[0].pvBuffer = st->enc_buf;
    in_bufs[0].cbBuffer = (unsigned long)st->enc_len;
    in_bufs[0].BufferType = SECBUFFER_TOKEN;
    in_bufs[1].pvBuffer = NULL;
    in_bufs[1].cbBuffer = 0;
    in_bufs[1].BufferType = SECBUFFER_EMPTY;
    SecBufferDesc in_desc = {SECBUFFER_VERSION, 2, in_bufs};

    SecBuffer out_bufs[1];
    out_bufs[0].pvBuffer = NULL;
    out_bufs[0].BufferType = SECBUFFER_TOKEN;
    out_bufs[0].cbBuffer = 0;
    SecBufferDesc out_desc = {SECBUFFER_VERSION, 1, out_bufs};

    sc = sspi->InitializeSecurityContextW(
        &st->cred, &st->ctxt, whost[0] ? whost : NULL, flags, 0, 0,
        need_creds_retry ? NULL : &in_desc, 0,
        NULL, &out_desc, &out_flags, &ts);

    if (sc == SEC_E_OK || sc == SEC_I_CONTINUE_NEEDED || sc == SEC_I_INCOMPLETE_CREDENTIALS ||
        (FAILED(sc) && (out_flags & ISC_RET_EXTENDED_ERROR))) {
      if (out_bufs[0].cbBuffer > 0 && out_bufs[0].pvBuffer) {
        int ok = net_send_all_raw(st->sock, (const uint8_t*)out_bufs[0].pvBuffer, out_bufs[0].cbBuffer);
        sspi->FreeContextBuffer(out_bufs[0].pvBuffer);
        if (!ok) return 0;
      }
    } else if (out_bufs[0].pvBuffer) {
      sspi->FreeContextBuffer(out_bufs[0].pvBuffer);
    }

    if (sc == SEC_E_INCOMPLETE_MESSAGE) continue;

    if (sc == SEC_E_OK || sc == SEC_I_CONTINUE_NEEDED || sc == SEC_I_INCOMPLETE_CREDENTIALS) {
      if (!need_creds_retry) {
        if (in_bufs[1].BufferType == SECBUFFER_EXTRA && in_bufs[1].cbBuffer > 0) {
          size_t extra = in_bufs[1].cbBuffer;
          memmove(st->enc_buf, st->enc_buf + (st->enc_len - extra), extra);
          st->enc_len = extra;
        } else {
          st->enc_len = 0;
        }
      }
      if (sc == SEC_E_OK) break;
    } else {
      net_set_err("TLS handshake failed (0x%08lx)", (unsigned long)sc);
      return 0;
    }
  }

  sc = sspi->QueryContextAttributesW(&st->ctxt, SECPKG_ATTR_STREAM_SIZES, &st->sizes);
  if (sc != SEC_E_OK) {
    net_set_err("TLS QueryContextAttributes failed (0x%08lx)", (unsigned long)sc);
    return 0;
  }
  return 1;
}

static int net_tls_handshake(MylangNetStream* st, const char* host, int32_t verify) {
  if (!net_schannel_init()) return 0;
  PSecurityFunctionTableW sspi = g_schannel.sspi;

  if (host && host[0]) {
    snprintf(st->tls_host, sizeof(st->tls_host), "%s", host);
  } else {
    st->tls_host[0] = '\0';
  }

  wchar_t whost[512];
  whost[0] = 0;
  if (st->tls_host[0]) {
    MultiByteToWideChar(CP_UTF8, 0, st->tls_host, -1, whost, (int)(sizeof(whost) / sizeof(whost[0])));
  }

  SCHANNEL_CRED cred_cfg;
  memset(&cred_cfg, 0, sizeof(cred_cfg));
  cred_cfg.dwVersion = SCHANNEL_CRED_VERSION;
  cred_cfg.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO;
  if (verify) {
    cred_cfg.dwFlags |= SCH_CRED_AUTO_CRED_VALIDATION;
  } else {
    cred_cfg.dwFlags |= SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_SERVERNAME_CHECK;
  }

  TimeStamp ts;
  SECURITY_STATUS sc = sspi->AcquireCredentialsHandleW(
      NULL, (SEC_WCHAR*)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &cred_cfg, NULL, NULL,
      &st->cred, &ts);
  if (sc != SEC_E_OK) {
    net_set_err("TLS AcquireCredentialsHandle failed (0x%08lx)", (unsigned long)sc);
    return 0;
  }
  st->has_cred = 1;

  DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
  DWORD out_flags = 0;

  SecBuffer out_bufs[1];
  out_bufs[0].pvBuffer = NULL;
  out_bufs[0].BufferType = SECBUFFER_TOKEN;
  out_bufs[0].cbBuffer = 0;
  SecBufferDesc out_desc = {SECBUFFER_VERSION, 1, out_bufs};

  sc = sspi->InitializeSecurityContextW(
      &st->cred, NULL, whost[0] ? whost : NULL, flags, 0, 0, NULL, 0,
      &st->ctxt, &out_desc, &out_flags, &ts);
  if (sc != SEC_I_CONTINUE_NEEDED && sc != SEC_E_OK) {
    net_set_err("TLS ClientHello failed (0x%08lx)", (unsigned long)sc);
    return 0;
  }
  st->has_ctxt = 1;

  if (out_bufs[0].cbBuffer > 0 && out_bufs[0].pvBuffer) {
    int ok = net_send_all_raw(st->sock, (const uint8_t*)out_bufs[0].pvBuffer, out_bufs[0].cbBuffer);
    sspi->FreeContextBuffer(out_bufs[0].pvBuffer);
    if (!ok) return 0;
  }

  /* Move any unread plaintext buffer bytes into enc_buf in case of STARTTLS */
  if (st->dec_len > st->dec_pos) {
    size_t rem = st->dec_len - st->dec_pos;
    net_enc_ensure(st, rem);
    memcpy(st->enc_buf + st->enc_len, st->dec_buf + st->dec_pos, rem);
    st->enc_len += rem;
    st->dec_pos = 0;
    st->dec_len = 0;
  }

  if (!net_tls_handshake_loop(st, whost, sc)) return 0;
  st->is_tls = 1;
  return 1;
}

static int net_tls_write(MylangNetStream* st, const uint8_t* data, size_t len) {
  PSecurityFunctionTableW sspi = g_schannel.sspi;
  size_t max_msg = st->sizes.cbMaximumMessage;
  if (max_msg == 0) max_msg = 16384;
  size_t buf_sz = (size_t)st->sizes.cbHeader + max_msg + (size_t)st->sizes.cbTrailer;
  uint8_t* work = (uint8_t*)mylang_alloc(buf_sz);
  if (!work) exit(1);

  size_t off = 0;
  int ok = 1;
  while (off < len) {
    size_t chunk = len - off;
    if (chunk > max_msg) chunk = max_msg;
    memcpy(work + st->sizes.cbHeader, data + off, chunk);

    SecBuffer bufs[4];
    bufs[0].pvBuffer = work;
    bufs[0].cbBuffer = st->sizes.cbHeader;
    bufs[0].BufferType = SECBUFFER_STREAM_HEADER;
    bufs[1].pvBuffer = work + st->sizes.cbHeader;
    bufs[1].cbBuffer = (unsigned long)chunk;
    bufs[1].BufferType = SECBUFFER_DATA;
    bufs[2].pvBuffer = work + st->sizes.cbHeader + chunk;
    bufs[2].cbBuffer = st->sizes.cbTrailer;
    bufs[2].BufferType = SECBUFFER_STREAM_TRAILER;
    bufs[3].pvBuffer = NULL;
    bufs[3].cbBuffer = 0;
    bufs[3].BufferType = SECBUFFER_EMPTY;

    SecBufferDesc desc = {SECBUFFER_VERSION, 4, bufs};
    SECURITY_STATUS sc = sspi->EncryptMessage(&st->ctxt, 0, &desc, 0);
    if (sc != SEC_E_OK) {
      net_set_err("TLS EncryptMessage failed (0x%08lx)", (unsigned long)sc);
      ok = 0;
      break;
    }
    size_t total = (size_t)bufs[0].cbBuffer + (size_t)bufs[1].cbBuffer + (size_t)bufs[2].cbBuffer;
    if (!net_send_all_raw(st->sock, work, total)) {
      ok = 0;
      break;
    }
    off += chunk;
  }
  mylang_free(work);
  return ok;
}

static int net_tls_fill_dec(MylangNetStream* st) {
  PSecurityFunctionTableW sspi = g_schannel.sspi;
  for (;;) {
    if (st->enc_len > 0) {
      SecBuffer bufs[4];
      bufs[0].pvBuffer = st->enc_buf;
      bufs[0].cbBuffer = (unsigned long)st->enc_len;
      bufs[0].BufferType = SECBUFFER_DATA;
      bufs[1].pvBuffer = NULL; bufs[1].cbBuffer = 0; bufs[1].BufferType = SECBUFFER_EMPTY;
      bufs[2].pvBuffer = NULL; bufs[2].cbBuffer = 0; bufs[2].BufferType = SECBUFFER_EMPTY;
      bufs[3].pvBuffer = NULL; bufs[3].cbBuffer = 0; bufs[3].BufferType = SECBUFFER_EMPTY;
      SecBufferDesc desc = {SECBUFFER_VERSION, 4, bufs};

      SECURITY_STATUS sc = sspi->DecryptMessage(&st->ctxt, &desc, 0, NULL);
      if (sc == SEC_E_OK || sc == SEC_I_CONTEXT_EXPIRED || sc == SEC_I_RENEGOTIATE) {
        SecBuffer* data_buf = NULL;
        SecBuffer* extra_buf = NULL;
        for (int i = 0; i < 4; ++i) {
          if (bufs[i].BufferType == SECBUFFER_DATA) data_buf = &bufs[i];
          else if (bufs[i].BufferType == SECBUFFER_EXTRA) extra_buf = &bufs[i];
        }
        if (data_buf && data_buf->cbBuffer > 0) {
          net_dec_append(st, data_buf->pvBuffer, data_buf->cbBuffer);
        }
        if (extra_buf && extra_buf->cbBuffer > 0) {
          memmove(st->enc_buf, extra_buf->pvBuffer, extra_buf->cbBuffer);
          st->enc_len = extra_buf->cbBuffer;
        } else {
          st->enc_len = 0;
        }
        if (sc == SEC_I_CONTEXT_EXPIRED) {
          st->eof = 1;
          st->last_status = MYLANG_NET_STATUS_EOF;
          return st->dec_len > st->dec_pos ? 1 : 0;
        }
        if (sc == SEC_I_RENEGOTIATE) {
          wchar_t whost[512];
          whost[0] = 0;
          if (st->tls_host[0]) {
            MultiByteToWideChar(CP_UTF8, 0, st->tls_host, -1, whost, (int)(sizeof(whost) / sizeof(whost[0])));
          }
          if (!net_tls_handshake_loop(st, whost, SEC_I_CONTINUE_NEEDED)) {
            st->last_status = MYLANG_NET_STATUS_ERR;
            st->eof = 1;
            return -1;
          }
          if (st->dec_len > st->dec_pos) return 1;
          continue;
        }
        if (st->dec_len > st->dec_pos) return 1;
        continue;
      } else if (sc == SEC_E_INCOMPLETE_MESSAGE) {
        /* Need more encrypted bytes */
      } else {
        net_set_err("TLS DecryptMessage failed (0x%08lx)", (unsigned long)sc);
        st->last_status = MYLANG_NET_STATUS_ERR;
        st->eof = 1;
        return -1;
      }
    }

    net_enc_ensure(st, 8192);
    int n = recv(st->sock, (char*)(st->enc_buf + st->enc_len), (int)(st->enc_cap - st->enc_len), 0);
    if (n == 0) {
      st->eof = 1;
      st->last_status = MYLANG_NET_STATUS_EOF;
      return 0;
    }
    if (n < 0) {
      int werr = WSAGetLastError();
      if (werr == WSAETIMEDOUT || werr == WSAEWOULDBLOCK) {
        st->timed_out = 1;
        st->last_status = MYLANG_NET_STATUS_TIMEOUT;
        net_set_err("TLS read timed out");
        return -2;
      }
      net_set_err("TLS recv failed (WSA %d)", werr);
      st->last_status = MYLANG_NET_STATUS_ERR;
      st->eof = 1;
      return -1;
    }
    st->enc_len += (size_t)n;
  }
}

static void net_tls_shutdown(MylangNetStream* st) {
  if (!st->is_tls) return;
  PSecurityFunctionTableW sspi = g_schannel.sspi;
  if (sspi && st->has_ctxt && st->sock != MYLANG_BAD_SOCK && sspi->ApplyControlToken) {
    DWORD shutdown_tok = SCHANNEL_SHUTDOWN;
    SecBuffer tok = {sizeof(shutdown_tok), SECBUFFER_TOKEN, &shutdown_tok};
    SecBufferDesc desc = {SECBUFFER_VERSION, 1, &tok};
    if (sspi->ApplyControlToken(&st->ctxt, &desc) == SEC_E_OK) {
      SecBuffer out_b = {0, SECBUFFER_TOKEN, NULL};
      SecBufferDesc out_d = {SECBUFFER_VERSION, 1, &out_b};
      DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                    ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
      DWORD oflags = 0;
      TimeStamp ts;
      if (sspi->InitializeSecurityContextW(&st->cred, &st->ctxt, NULL, flags, 0, 0, NULL, 0,
                                           NULL, &out_d, &oflags, &ts) == SEC_E_OK ||
          out_b.cbBuffer > 0) {
        if (out_b.pvBuffer && out_b.cbBuffer > 0) {
          net_send_all_raw(st->sock, (const uint8_t*)out_b.pvBuffer, out_b.cbBuffer);
        }
        if (out_b.pvBuffer) sspi->FreeContextBuffer(out_b.pvBuffer);
      }
    }
  }
  if (sspi && st->has_ctxt) { sspi->DeleteSecurityContext(&st->ctxt); st->has_ctxt = 0; }
  if (sspi && st->has_cred) { sspi->FreeCredentialsHandle(&st->cred); st->has_cred = 0; }
  st->is_tls = 0;
}
#endif

static int net_fill_dec(MylangNetStream* st) {
  if (st->sock == MYLANG_BAD_SOCK) {
    st->eof = 1;
    st->last_status = MYLANG_NET_STATUS_EOF;
    return 0;
  }
#ifdef _WIN32
  if (st->is_tls) return net_tls_fill_dec(st);
#endif
  net_dec_ensure(st, 4096);
#ifdef _WIN32
  int n = recv(st->sock, (char*)(st->dec_buf + st->dec_len), (int)(st->dec_cap - st->dec_len), 0);
  if (n == 0) {
    st->eof = 1;
    st->last_status = MYLANG_NET_STATUS_EOF;
    return 0;
  }
  if (n < 0) {
    int werr = WSAGetLastError();
    if (werr == WSAETIMEDOUT || werr == WSAEWOULDBLOCK) {
      st->timed_out = 1;
      st->last_status = MYLANG_NET_STATUS_TIMEOUT;
      net_set_err("socket read timed out");
      return -2;
    }
    net_set_err("socket recv failed (WSA %d)", werr);
    st->last_status = MYLANG_NET_STATUS_ERR;
    st->eof = 1;
    return -1;
  }
#else
  ssize_t n;
  do {
    n = recv(st->sock, st->dec_buf + st->dec_len, st->dec_cap - st->dec_len, 0);
  } while (n < 0 && errno == EINTR);
  if (n == 0) {
    st->eof = 1;
    st->last_status = MYLANG_NET_STATUS_EOF;
    return 0;
  }
  if (n < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      st->timed_out = 1;
      st->last_status = MYLANG_NET_STATUS_TIMEOUT;
      net_set_err("socket read timed out");
      return -2;
    }
    net_set_err("socket recv failed (%d)", errno);
    st->last_status = MYLANG_NET_STATUS_ERR;
    st->eof = 1;
    return -1;
  }
#endif
  st->dec_len += (size_t)n;
  return 1;
}

/* ---- Public TCP / TLS / Listener / DNS API ---- */

static MylangNetStream* net_stream_alloc(MylangSock s, int32_t timeout_ms) {
  MylangNetStream* st = (MylangNetStream*)mylang_alloc(sizeof(MylangNetStream));
  if (!st) exit(1);
  memset(st, 0, sizeof(MylangNetStream));
  st->sock = s;
  st->timeout_ms = timeout_ms;
  if (timeout_ms > 0) net_set_sock_timeout(s, timeout_ms);
  return st;
}

static void net_fill_peer(MylangNetStream* st, const struct sockaddr* sa) {
  if (!sa) return;
  if (sa->sa_family == AF_INET) {
    const struct sockaddr_in* in = (const struct sockaddr_in*)sa;
    inet_ntop(AF_INET, (void*)&in->sin_addr, st->peer_addr, sizeof(st->peer_addr));
    st->peer_port = (int32_t)ntohs(in->sin_port);
  } else if (sa->sa_family == AF_INET6) {
    const struct sockaddr_in6* in6 = (const struct sockaddr_in6*)sa;
    inet_ntop(AF_INET6, (void*)&in6->sin6_addr, st->peer_addr, sizeof(st->peer_addr));
    st->peer_port = (int32_t)ntohs(in6->sin6_port);
  }
}

void* mylang_net_tcp_connect(const char* host, int32_t port, int32_t timeout_ms) {
  g_net_err[0] = '\0';
  if (!host || !host[0] || port <= 0 || port > 65535) {
    net_set_err("invalid host or port");
    return NULL;
  }
  if (!net_wsa_init()) return NULL;

  char port_s[16];
  snprintf(port_s, sizeof(port_s), "%d", port);
  struct addrinfo hints, *res = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  int gai = getaddrinfo(host, port_s, &hints, &res);
  if (gai != 0 || !res) {
    net_set_err("DNS lookup failed for '%s' (%d)", host, gai);
    return NULL;
  }

  MylangSock s = MYLANG_BAD_SOCK;
  struct sockaddr_storage peer_ss;
  memset(&peer_ss, 0, sizeof(peer_ss));
  int connected = 0;

  for (struct addrinfo* rp = res; rp; rp = rp->ai_next) {
    s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (s == MYLANG_BAD_SOCK) continue;

    if (timeout_ms > 0) {
      net_set_nonblock(s, 1);
      int rc = connect(s, rp->ai_addr, (int)rp->ai_addrlen);
      if (rc == 0) {
        connected = 1;
      } else {
#ifdef _WIN32
        int err = WSAGetLastError();
        int in_prog = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
        int in_prog = (errno == EINPROGRESS);
#endif
        if (in_prog && net_wait_sock(s, 1, timeout_ms) > 0) {
          int so_err = 0;
          socklen_t slen = sizeof(so_err);
          if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&so_err, &slen) == 0 && so_err == 0) {
            connected = 1;
          }
        }
      }
      net_set_nonblock(s, 0);
    } else {
      if (connect(s, rp->ai_addr, (int)rp->ai_addrlen) == 0) connected = 1;
    }

    if (connected) {
      if (rp->ai_addrlen <= sizeof(peer_ss)) memcpy(&peer_ss, rp->ai_addr, rp->ai_addrlen);
      break;
    }
    net_close_sock(s);
    s = MYLANG_BAD_SOCK;
  }
  freeaddrinfo(res);

  if (!connected || s == MYLANG_BAD_SOCK) {
    net_set_err("failed to connect to %s:%d", host, port);
    return NULL;
  }
  MylangNetStream* st = net_stream_alloc(s, timeout_ms);
  net_fill_peer(st, (const struct sockaddr*)&peer_ss);
  return st;
}

int32_t mylang_net_upgrade_tls(void* stp, const char* host, int32_t verify) {
  g_net_err[0] = '\0';
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || st->sock == MYLANG_BAD_SOCK) {
    net_set_err("cannot upgrade closed stream to TLS");
    return 0;
  }
  if (st->is_tls) return 1;
#ifdef _WIN32
  return net_tls_handshake(st, host, verify) ? 1 : 0;
#else
  (void)host; (void)verify;
  net_set_err("TLS not implemented on this platform yet");
  return 0;
#endif
}

void mylang_net_stream_free(void* stp);

void* mylang_net_tls_connect(const char* host, int32_t port, int32_t timeout_ms, int32_t verify) {
  void* stp = mylang_net_tcp_connect(host, port, timeout_ms);
  if (!stp) return NULL;
  if (!mylang_net_upgrade_tls(stp, host, verify)) {
    mylang_net_stream_free(stp);
    return NULL;
  }
  return stp;
}

int32_t mylang_net_stream_is_tls(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return (st && st->is_tls) ? 1 : 0;
}

int32_t mylang_net_stream_eof(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return (!st || st->eof) ? 1 : 0;
}

int32_t mylang_net_stream_timed_out(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return (st && st->timed_out) ? 1 : 0;
}

int32_t mylang_net_stream_last_status(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return st ? st->last_status : MYLANG_NET_STATUS_EOF;
}

const char* mylang_net_stream_peer_addr(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return st ? st->peer_addr : "";
}

int32_t mylang_net_stream_peer_port(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  return st ? st->peer_port : 0;
}

void mylang_net_stream_set_timeout(void* stp, int32_t timeout_ms) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st) return;
  st->timeout_ms = timeout_ms;
  net_set_sock_timeout(st->sock, timeout_ms);
}

void mylang_net_stream_set_nodelay(void* stp, int32_t enabled) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || st->sock == MYLANG_BAD_SOCK) return;
  int flag = enabled ? 1 : 0;
  setsockopt(st->sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&flag, sizeof(flag));
}

int32_t mylang_net_stream_wait_readable(void* stp, int32_t timeout_ms) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || st->sock == MYLANG_BAD_SOCK) return 0;
  if (st->dec_len > st->dec_pos) return 1;
#ifdef _WIN32
  if (st->is_tls && st->enc_len > 0) return 1;
#endif
  return net_wait_sock(st->sock, 0, timeout_ms) > 0 ? 1 : 0;
}

void mylang_net_stream_shutdown_write(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || st->sock == MYLANG_BAD_SOCK) return;
#ifdef _WIN32
  if (st->is_tls) net_tls_shutdown(st);
  shutdown(st->sock, SD_SEND);
#else
  shutdown(st->sock, SHUT_WR);
#endif
}

int32_t mylang_net_stream_write_bytes(void* stp, const void* data, int32_t len) {
  g_net_err[0] = '\0';
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || st->sock == MYLANG_BAD_SOCK || (!data && len > 0) || len < 0) return -1;
  if (len == 0) return 0;
#ifdef _WIN32
  if (st->is_tls) {
    return net_tls_write(st, (const uint8_t*)data, (size_t)len) ? len : -1;
  }
#endif
  return net_send_all_raw(st->sock, (const uint8_t*)data, (size_t)len) ? len : -1;
}

int32_t mylang_net_stream_write(void* stp, const char* data) {
  if (!data) return -1;
  return mylang_net_stream_write_bytes(stp, data, (int32_t)strlen(data));
}

void* mylang_net_stream_read_bytes(void* stp, int32_t max_bytes, int32_t* out_len) {
  if (out_len) *out_len = 0;
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || max_bytes <= 0) return NULL;
  st->timed_out = 0;
  st->last_status = MYLANG_NET_STATUS_OK;
  if (st->dec_len <= st->dec_pos) {
    if (net_fill_dec(st) <= 0) return NULL;
  }
  size_t avail = st->dec_len - st->dec_pos;
  size_t take = (size_t)max_bytes < avail ? (size_t)max_bytes : avail;
  uint8_t* out = (uint8_t*)mylang_alloc(take + 1);
  if (!out) exit(1);
  memcpy(out, st->dec_buf + st->dec_pos, take);
  out[take] = 0;
  st->dec_pos += take;
  if (out_len) *out_len = (int32_t)take;
  return out;
}

void* mylang_net_stream_read_exact_bytes(void* stp, int32_t n, int32_t* out_len) {
  if (out_len) *out_len = 0;
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || n <= 0) return NULL;
  st->timed_out = 0;
  st->last_status = MYLANG_NET_STATUS_OK;
  while (st->dec_len - st->dec_pos < (size_t)n) {
    if (net_fill_dec(st) <= 0) break;
  }
  size_t avail = st->dec_len - st->dec_pos;
  size_t take = (size_t)n < avail ? (size_t)n : avail;
  if (take == 0) return NULL;
  uint8_t* out = (uint8_t*)mylang_alloc(take + 1);
  if (!out) exit(1);
  memcpy(out, st->dec_buf + st->dec_pos, take);
  out[take] = 0;
  st->dec_pos += take;
  if (out_len) *out_len = (int32_t)take;
  return out;
}

char* mylang_net_stream_read(void* stp, int32_t max_bytes) {
  int32_t got = 0;
  void* p = mylang_net_stream_read_bytes(stp, max_bytes, &got);
  if (!p) {
    char* e = (char*)mylang_alloc(1);
    e[0] = '\0';
    return e;
  }
  return (char*)p;
}

char* mylang_net_stream_read_exact(void* stp, int32_t n) {
  int32_t got = 0;
  void* p = mylang_net_stream_read_exact_bytes(stp, n, &got);
  if (!p) {
    char* e = (char*)mylang_alloc(1);
    e[0] = '\0';
    return e;
  }
  return (char*)p;
}

char* mylang_net_stream_read_line(void* stp, int32_t max_bytes) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st || max_bytes <= 0) {
    char* e = (char*)mylang_alloc(1);
    e[0] = '\0';
    return e;
  }
  st->timed_out = 0;
  st->last_status = MYLANG_NET_STATUS_OK;
  size_t cap = 128;
  size_t len = 0;
  int got_any = 0;
  char* out = (char*)mylang_alloc(cap);
  if (!out) exit(1);

  while (len < (size_t)max_bytes) {
    if (st->dec_pos >= st->dec_len) {
      int rc = net_fill_dec(st);
      if (rc <= 0) {
        if (got_any) st->last_status = MYLANG_NET_STATUS_OK;
        break;
      }
    }
    uint8_t b = st->dec_buf[st->dec_pos++];
    got_any = 1;
    if (b == '\n') break;
    if (len + 2 >= cap) {
      cap *= 2;
      char* no = (char*)mylang_alloc(cap);
      if (!no) exit(1);
      memcpy(no, out, len);
      mylang_free(out);
      out = no;
    }
    out[len++] = (char)b;
  }
  if (len > 0 && out[len - 1] == '\r') len--;
  out[len] = '\0';
  return out;
}

void mylang_net_stream_close(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st) return;
#ifdef _WIN32
  net_tls_shutdown(st);
#endif
  net_close_sock(st->sock);
  st->sock = MYLANG_BAD_SOCK;
  st->eof = 1;
}

void mylang_net_stream_free(void* stp) {
  MylangNetStream* st = (MylangNetStream*)stp;
  if (!st) return;
  mylang_net_stream_close(st);
  if (st->dec_buf) mylang_free(st->dec_buf);
#ifdef _WIN32
  if (st->enc_buf) mylang_free(st->enc_buf);
#endif
  mylang_free(st);
}

/* ---- TCP Listener ---- */

void* mylang_net_tcp_listen(const char* host, int32_t port) {
  g_net_err[0] = '\0';
  if (!host || !host[0]) host = "127.0.0.1";
  if (port < 0 || port > 65535) {
    net_set_err("invalid listen port %d", port);
    return NULL;
  }
  if (!net_wsa_init()) return NULL;

  char port_s[16];
  snprintf(port_s, sizeof(port_s), "%d", port);
  struct addrinfo hints, *res = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  int gai = getaddrinfo(host, port_s, &hints, &res);
  if (gai != 0 || !res) {
    net_set_err("listen address lookup failed for '%s:%d'", host, port);
    return NULL;
  }

  MylangSock s = MYLANG_BAD_SOCK;
  for (struct addrinfo* rp = res; rp; rp = rp->ai_next) {
    s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (s == MYLANG_BAD_SOCK) continue;
    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
    if (bind(s, rp->ai_addr, (int)rp->ai_addrlen) == 0 && listen(s, 64) == 0) {
      break;
    }
    net_close_sock(s);
    s = MYLANG_BAD_SOCK;
  }
  freeaddrinfo(res);
  if (s == MYLANG_BAD_SOCK) {
    net_set_err("bind/listen(%s:%d) failed", host, port);
    return NULL;
  }

  struct sockaddr_storage bound;
  socklen_t blen = sizeof(bound);
  int32_t actual_port = port;
  if (getsockname(s, (struct sockaddr*)&bound, &blen) == 0) {
    if (bound.ss_family == AF_INET) {
      actual_port = (int32_t)ntohs(((struct sockaddr_in*)&bound)->sin_port);
    } else if (bound.ss_family == AF_INET6) {
      actual_port = (int32_t)ntohs(((struct sockaddr_in6*)&bound)->sin6_port);
    }
  }

  MylangNetListener* ln = (MylangNetListener*)mylang_alloc(sizeof(MylangNetListener));
  if (!ln) exit(1);
  ln->sock = s;
  ln->local_port = actual_port;
  return ln;
}

int32_t mylang_net_listener_port(void* lnp) {
  MylangNetListener* ln = (MylangNetListener*)lnp;
  return ln ? ln->local_port : 0;
}

void* mylang_net_listener_accept(void* lnp, int32_t timeout_ms) {
  g_net_err[0] = '\0';
  MylangNetListener* ln = (MylangNetListener*)lnp;
  if (!ln || ln->sock == MYLANG_BAD_SOCK) {
    net_set_err("listener is closed");
    return NULL;
  }
  if (timeout_ms > 0) {
    int w = net_wait_sock(ln->sock, 0, timeout_ms);
    if (w == 0) {
      net_set_err("accept timed out");
      return NULL;
    }
    if (w < 0) {
      net_set_err("accept poll failed");
      return NULL;
    }
  }
  struct sockaddr_storage peer;
  socklen_t plen = sizeof(peer);
  MylangSock cs = accept(ln->sock, (struct sockaddr*)&peer, &plen);
  if (cs == MYLANG_BAD_SOCK) {
    net_set_err("accept() failed");
    return NULL;
  }
  MylangNetStream* st = net_stream_alloc(cs, 0);
  net_fill_peer(st, (const struct sockaddr*)&peer);
  return st;
}

void mylang_net_listener_close(void* lnp) {
  MylangNetListener* ln = (MylangNetListener*)lnp;
  if (!ln) return;
  net_close_sock(ln->sock);
  ln->sock = MYLANG_BAD_SOCK;
}

void mylang_net_listener_free(void* lnp) {
  MylangNetListener* ln = (MylangNetListener*)lnp;
  if (!ln) return;
  mylang_net_listener_close(ln);
  mylang_free(ln);
}

/* ---- DNS Lookup (newline-separated unique IPs) ---- */

char* mylang_net_dns_lookup(const char* host) {
  g_net_err[0] = '\0';
  if (!host || !host[0] || !net_wsa_init()) {
    char* e = (char*)mylang_alloc(1);
    e[0] = '\0';
    return e;
  }
  struct addrinfo hints, *res = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) {
    net_set_err("DNS lookup failed for '%s'", host);
    char* e = (char*)mylang_alloc(1);
    e[0] = '\0';
    return e;
  }
  size_t cap = 256, len = 0;
  char* out = (char*)mylang_alloc(cap);
  if (!out) exit(1);
  out[0] = '\0';

  for (struct addrinfo* rp = res; rp; rp = rp->ai_next) {
    char ip[64];
    ip[0] = '\0';
    if (rp->ai_family == AF_INET) {
      inet_ntop(AF_INET, &((struct sockaddr_in*)rp->ai_addr)->sin_addr, ip, sizeof(ip));
    } else if (rp->ai_family == AF_INET6) {
      inet_ntop(AF_INET6, &((struct sockaddr_in6*)rp->ai_addr)->sin6_addr, ip, sizeof(ip));
    }
    if (!ip[0]) continue;
    int dup = 0;
    const char* p = out;
    size_t iplen = strlen(ip);
    while (*p) {
      const char* nl = strchr(p, '\n');
      size_t sl = nl ? (size_t)(nl - p) : strlen(p);
      if (sl == iplen && memcmp(p, ip, iplen) == 0) { dup = 1; break; }
      if (!nl) break;
      p = nl + 1;
    }
    if (dup) continue;
    if (len + iplen + 2 >= cap) {
      cap *= 2;
      char* no = (char*)mylang_alloc(cap);
      if (!no) exit(1);
      memcpy(no, out, len);
      mylang_free(out);
      out = no;
    }
    if (len > 0) out[len++] = '\n';
    memcpy(out + len, ip, iplen);
    len += iplen;
    out[len] = '\0';
  }
  freeaddrinfo(res);
  return out;
}
