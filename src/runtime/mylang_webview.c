/* Dynamically-loaded WebView2 runtime shim for mylang (included by mylang_rt.c).
 *
 * Two-tier zero-SDK discovery on Windows:
 *   1. WebView2Loader.dll (custom path via mylang_wv_set_loader_path or default search)
 *   2. Direct Evergreen Runtime registry discovery -> EmbeddedBrowserWebView.dll
 *
 * Non-Windows platforms compile clean stubs where mylang_wv_is_available() == 0. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* wv_dup_str(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (out) memcpy(out, s, n + 1);
  return out ? out : (char*)"";
}

#ifdef _WIN32

#include "webview2_abi.h"

/* Dynamically resolved ole32 & advapi32 functions (no extra link flags needed) */
typedef HRESULT (WINAPI *PFN_CoInitializeEx)(void* pvReserved, DWORD dwCoInit);
typedef void    (WINAPI *PFN_CoTaskMemFree)(void* pv);
typedef LONG    (WINAPI *PFN_RegOpenKeyExW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
typedef LONG    (WINAPI *PFN_RegQueryValueExW)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG    (WINAPI *PFN_RegCloseKey)(HKEY);

/* WebView2Loader.dll exports */
typedef HRESULT (WINAPI *PFN_CreateCoreWebView2EnvironmentWithOptions)(
    LPCWSTR browserExecutableFolder, LPCWSTR userDataFolder,
    void* environmentOptions, WV2EnvCompletedHandler* handler);
typedef HRESULT (WINAPI *PFN_GetAvailableCoreWebView2BrowserVersionString)(
    LPCWSTR browserExecutableFolder, LPWSTR* versionInfo);

/* EmbeddedBrowserWebView.dll direct export */
typedef HRESULT (WINAPI *PFN_CreateWebViewEnvironmentWithOptionsInternal)(
    BOOL checkRunningInstance, int runtimeType, LPCWSTR userDataFolder,
    void* environmentOptions, WV2EnvCompletedHandler* handler);

static HMODULE g_wv_ole32 = NULL;
static PFN_CoInitializeEx g_wv_CoInitializeEx = NULL;
static PFN_CoTaskMemFree g_wv_CoTaskMemFree = NULL;

static HMODULE g_wv_advapi32 = NULL;
static PFN_RegOpenKeyExW g_wv_RegOpenKeyExW = NULL;
static PFN_RegQueryValueExW g_wv_RegQueryValueExW = NULL;
static PFN_RegCloseKey g_wv_RegCloseKey = NULL;

static HMODULE g_wv_loader_dll = NULL;
static PFN_CreateCoreWebView2EnvironmentWithOptions g_wv_create_env = NULL;
static PFN_GetAvailableCoreWebView2BrowserVersionString g_wv_get_version = NULL;

static HMODULE g_wv_embedded_dll = NULL;
static PFN_CreateWebViewEnvironmentWithOptionsInternal g_wv_create_env_internal = NULL;

static wchar_t g_wv_custom_loader[MAX_PATH] = {0};
static char g_wv_cached_version[128] = {0};
static int g_wv_loader_inited = 0;
static int g_wv_com_inited = 0;
static int32_t g_last_win_x = 0;
static int32_t g_last_win_y = 0;
static int32_t g_last_win_w = 0;
static int32_t g_last_win_h = 0;
static int32_t g_last_win_max = 0;

static wchar_t* wv_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) return NULL;
  wchar_t* w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (!w) return NULL;
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}

static char* wv_wide_to_utf8_malloc(LPCWSTR ws) {
  if (!ws) {
    char* e = (char*)malloc(1);
    if (e) e[0] = '\0';
    return e;
  }
  int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, NULL, 0, NULL, NULL);
  if (n <= 0) {
    char* e = (char*)malloc(1);
    if (e) e[0] = '\0';
    return e;
  }
  char* s = (char*)malloc((size_t)n);
  if (!s) return NULL;
  WideCharToMultiByte(CP_UTF8, 0, ws, -1, s, n, NULL, NULL);
  return s;
}

static void wv_init_sys_dlls(void) {
  if (!g_wv_ole32) {
    g_wv_ole32 = LoadLibraryW(L"ole32.dll");
    if (g_wv_ole32) {
      g_wv_CoInitializeEx = (PFN_CoInitializeEx)(void*)GetProcAddress(g_wv_ole32, "CoInitializeEx");
      g_wv_CoTaskMemFree = (PFN_CoTaskMemFree)(void*)GetProcAddress(g_wv_ole32, "CoTaskMemFree");
    }
  }
  if (!g_wv_advapi32) {
    g_wv_advapi32 = LoadLibraryW(L"advapi32.dll");
    if (g_wv_advapi32) {
      g_wv_RegOpenKeyExW = (PFN_RegOpenKeyExW)(void*)GetProcAddress(g_wv_advapi32, "RegOpenKeyExW");
      g_wv_RegQueryValueExW = (PFN_RegQueryValueExW)(void*)GetProcAddress(g_wv_advapi32, "RegQueryValueExW");
      g_wv_RegCloseKey = (PFN_RegCloseKey)(void*)GetProcAddress(g_wv_advapi32, "RegCloseKey");
    }
  }
}

static void wv_ensure_com(void) {
  wv_init_sys_dlls();
  if (!g_wv_com_inited && g_wv_CoInitializeEx) {
    g_wv_CoInitializeEx(NULL, 0x2 /* COINIT_APARTMENTTHREADED */);
    g_wv_com_inited = 1;
  }
}

static int wv_reg_query_runtime(HKEY root, LPCWSTR subkey,
                                wchar_t* out_loc, DWORD loc_chars,
                                wchar_t* out_pv, DWORD pv_chars) {
  if (!g_wv_RegOpenKeyExW || !g_wv_RegQueryValueExW || !g_wv_RegCloseKey) return 0;
  HKEY hk = NULL;
  if (g_wv_RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return 0;
  DWORD type = 0;
  DWORD cb_pv = pv_chars * (DWORD)sizeof(wchar_t);
  LONG r1 = g_wv_RegQueryValueExW(hk, L"pv", NULL, &type, (LPBYTE)out_pv, &cb_pv);
  DWORD cb_loc = loc_chars * (DWORD)sizeof(wchar_t);
  LONG r2 = g_wv_RegQueryValueExW(hk, L"location", NULL, &type, (LPBYTE)out_loc, &cb_loc);
  g_wv_RegCloseKey(hk);
  if (r1 == ERROR_SUCCESS && out_pv[0] != L'\0') {
    if (r2 != ERROR_SUCCESS || out_loc[0] == L'\0') {
      /* Default Evergreen Runtime install locations */
      if (root == HKEY_LOCAL_MACHINE) {
        wcsncpy(out_loc, L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application", loc_chars - 1);
      } else {
        out_loc[0] = L'\0';
      }
      out_loc[loc_chars - 1] = L'\0';
    }
    return 1;
  }
  return 0;
}

static void wv_init_loader(void) {
  if (g_wv_loader_inited) return;
  g_wv_loader_inited = 1;
  wv_init_sys_dlls();

  /* Tier 1: WebView2Loader.dll (explicit path or standard search) */
  if (g_wv_custom_loader[0] != L'\0') {
    g_wv_loader_dll = LoadLibraryW(g_wv_custom_loader);
  }
  if (!g_wv_loader_dll) {
    g_wv_loader_dll = LoadLibraryW(L"WebView2Loader.dll");
  }
  if (g_wv_loader_dll) {
    g_wv_create_env = (PFN_CreateCoreWebView2EnvironmentWithOptions)(void*)
        GetProcAddress(g_wv_loader_dll, "CreateCoreWebView2EnvironmentWithOptions");
    g_wv_get_version = (PFN_GetAvailableCoreWebView2BrowserVersionString)(void*)
        GetProcAddress(g_wv_loader_dll, "GetAvailableCoreWebView2BrowserVersionString");
    if (g_wv_get_version) {
      LPWSTR wver = NULL;
      if (SUCCEEDED(g_wv_get_version(NULL, &wver)) && wver) {
        WideCharToMultiByte(CP_UTF8, 0, wver, -1, g_wv_cached_version,
                            (int)sizeof(g_wv_cached_version), NULL, NULL);
        if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wver);
      }
    }
    if (g_wv_create_env) return;
  }

  /* Tier 2: Direct Evergreen WebView2 Runtime registry discovery */
  static const LPCWSTR kRegPaths[2] = {
    L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
    L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
  };
  static const HKEY kRoots[2] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
  wchar_t loc[MAX_PATH] = {0};
  wchar_t pv[128] = {0};
  int found = 0;
  for (int r = 0; r < 2 && !found; ++r) {
    for (int k = 0; k < 2 && !found; ++k) {
      if (wv_reg_query_runtime(kRoots[r], kRegPaths[k], loc, MAX_PATH, pv, 128)) {
        found = 1;
      }
    }
  }
  if (found && loc[0] != L'\0' && pv[0] != L'\0') {
    WideCharToMultiByte(CP_UTF8, 0, pv, -1, g_wv_cached_version,
                        (int)sizeof(g_wv_cached_version), NULL, NULL);
#if defined(_M_ARM64) || defined(__aarch64__)
    const wchar_t* arch = L"arm64";
#elif defined(_WIN64)
    const wchar_t* arch = L"x64";
#else
    const wchar_t* arch = L"x86";
#endif
    wchar_t dll_path[MAX_PATH * 2];
    _snwprintf(dll_path, sizeof(dll_path) / sizeof(dll_path[0]),
               L"%ls\\%ls\\EBWebView\\%ls\\EmbeddedBrowserWebView.dll",
               loc, pv, arch);
    dll_path[(sizeof(dll_path) / sizeof(dll_path[0])) - 1] = L'\0';
    g_wv_embedded_dll = LoadLibraryW(dll_path);
    if (g_wv_embedded_dll) {
      g_wv_create_env_internal = (PFN_CreateWebViewEnvironmentWithOptionsInternal)(void*)
          GetProcAddress(g_wv_embedded_dll, "CreateWebViewEnvironmentWithOptionsInternal");
    }
  }
}

/* ---- Event & Pending Command Queues ---- */

#define WV_EV_CLOSED  0
#define WV_EV_READY   1
#define WV_EV_MESSAGE 2
#define WV_EV_TITLE   3
#define WV_EV_EVAL    4

typedef struct WVEvent {
  int32_t kind;
  int32_t req_id;
  char* data;
} WVEvent;

typedef struct WVPendingEval {
  char* js;
  int32_t req_id;
} WVPendingEval;

typedef struct MyWebView {
  HWND hwnd;
  int owns_hwnd;
  int closed;
  int ready;
  int width;
  int height;
  int win_x;
  int win_y;
  int win_w;
  int win_h;
  int win_max;
  int has_win_pos;

  WV2Environment* env;
  WV2Controller* ctrl;
  WV2CoreWebView2* wv;

  /* Pending startup actions flushed in OnControllerCreated */
  char* pending_url;
  char* pending_html;
  char** pending_init_scripts;
  int pending_init_len;
  int pending_init_cap;
  WVPendingEval* pending_evals;
  int pending_eval_len;
  int pending_eval_cap;
  int has_devtools;
  int devtools_val;
  int has_ctx_menu;
  int ctx_menu_val;
  int has_zoom;
  double zoom_val;
  int has_bounds;
  RECT bounds_val;

  /* Event ring / queue */
  WVEvent* events;
  int ev_len;
  int ev_cap;
  int32_t last_ev_kind;
  int32_t last_ev_id;
  char* last_ev_data;
} MyWebView;

static void wv_push_event(MyWebView* w, int32_t kind, int32_t req_id, const char* data) {
  if (!w) return;
  if (w->ev_len >= w->ev_cap) {
    int ncap = w->ev_cap ? w->ev_cap * 2 : 16;
    WVEvent* ne = (WVEvent*)realloc(w->events, (size_t)ncap * sizeof(WVEvent));
    if (!ne) return;
    w->events = ne;
    w->ev_cap = ncap;
  }
  w->events[w->ev_len].kind = kind;
  w->events[w->ev_len].req_id = req_id;
  w->events[w->ev_len].data = data ? _strdup(data) : NULL;
  w->ev_len++;
  if (w->hwnd) PostMessageW(w->hwnd, WM_NULL, 0, 0);
}

static int wv_pop_event(MyWebView* w) {
  if (!w || w->ev_len <= 0) return 0;
  WVEvent ev = w->events[0];
  if (w->ev_len > 1) {
    memmove(&w->events[0], &w->events[1], (size_t)(w->ev_len - 1) * sizeof(WVEvent));
  }
  w->ev_len--;
  w->last_ev_kind = ev.kind;
  w->last_ev_id = ev.req_id;
  free(w->last_ev_data);
  w->last_ev_data = ev.data;
  return 1;
}

static void wv_exec_script_now(MyWebView* w, const char* js, int32_t req_id);

/* ---- COM Handler Implementations ---- */

typedef struct WV2ExecHandlerImpl {
  WV2ExecScriptCompletedHandler base;
  ULONG ref_count;
  MyWebView* owner;
  int32_t req_id;
} WV2ExecHandlerImpl;

static HRESULT STDMETHODCALLTYPE wv_exec_qi(WV2ExecScriptCompletedHandler* This, const GUID* riid, void** ppv) {
  (void)riid;
  *ppv = This;
  This->lpVtbl->AddRef(This);
  return S_OK;
}
static ULONG STDMETHODCALLTYPE wv_exec_addref(WV2ExecScriptCompletedHandler* This) {
  WV2ExecHandlerImpl* self = (WV2ExecHandlerImpl*)This;
  return InterlockedIncrement((LONG*)&self->ref_count);
}
static ULONG STDMETHODCALLTYPE wv_exec_release(WV2ExecScriptCompletedHandler* This) {
  WV2ExecHandlerImpl* self = (WV2ExecHandlerImpl*)This;
  ULONG c = InterlockedDecrement((LONG*)&self->ref_count);
  if (c == 0) free(self);
  return c;
}
static HRESULT STDMETHODCALLTYPE wv_exec_invoke(WV2ExecScriptCompletedHandler* This, HRESULT hr, LPCWSTR json) {
  (void)hr;
  WV2ExecHandlerImpl* self = (WV2ExecHandlerImpl*)This;
  if (self->owner && !self->owner->closed && self->req_id > 0) {
    char* utf8 = wv_wide_to_utf8_malloc(json);
    wv_push_event(self->owner, WV_EV_EVAL, self->req_id, utf8 ? utf8 : "");
    free(utf8);
  }
  return S_OK;
}
static const WV2ExecScriptCompletedHandlerVtbl g_wv_exec_vtbl = {
  wv_exec_qi, wv_exec_addref, wv_exec_release, wv_exec_invoke
};

static void wv_exec_script_now(MyWebView* w, const char* js, int32_t req_id) {
  if (!w || !w->wv || !js) return;
  wchar_t* wjs = wv_utf8_to_wide(js);
  if (!wjs) return;
  WV2ExecScriptCompletedHandler* h = NULL;
  if (req_id > 0) {
    WV2ExecHandlerImpl* impl = (WV2ExecHandlerImpl*)calloc(1, sizeof(WV2ExecHandlerImpl));
    if (impl) {
      impl->base.lpVtbl = &g_wv_exec_vtbl;
      impl->ref_count = 1;
      impl->owner = w;
      impl->req_id = req_id;
      h = &impl->base;
    }
  }
  w->wv->lpVtbl->ExecuteScript(w->wv, wjs, h);
  if (h) h->lpVtbl->Release(h);
  free(wjs);
}

/* WebMessageReceived handler */
typedef struct WV2MsgHandlerImpl {
  WV2WebMessageHandler base;
  ULONG ref_count;
  MyWebView* owner;
} WV2MsgHandlerImpl;

static HRESULT STDMETHODCALLTYPE wv_msg_qi(WV2WebMessageHandler* This, const GUID* riid, void** ppv) {
  (void)riid; *ppv = This; This->lpVtbl->AddRef(This); return S_OK;
}
static ULONG STDMETHODCALLTYPE wv_msg_addref(WV2WebMessageHandler* This) {
  return InterlockedIncrement((LONG*)&((WV2MsgHandlerImpl*)This)->ref_count);
}
static ULONG STDMETHODCALLTYPE wv_msg_release(WV2WebMessageHandler* This) {
  WV2MsgHandlerImpl* self = (WV2MsgHandlerImpl*)This;
  ULONG c = InterlockedDecrement((LONG*)&self->ref_count);
  if (c == 0) free(self);
  return c;
}
static const GUID kIID_WV2MsgArgs2 = {
  0x06fc7ab7, 0xc90c, 0x4297, {0x93, 0x89, 0x33, 0xca, 0x01, 0xcf, 0x6d, 0x5e}
};
static const GUID kIID_WV2File = {
  0xf2c19559, 0x6bc1, 0x4583, {0xa7, 0x57, 0x90, 0x02, 0x1b, 0xe9, 0xaf, 0xec}
};

static void wv_sb_append_json_str(char** buf, size_t* len, size_t* cap, const char* s) {
  size_t slen = s ? strlen(s) : 0;
  size_t need = *len + slen * 2 + 4;
  if (need > *cap) {
    size_t ncap = (*cap ? *cap * 2 : 256);
    while (ncap < need) ncap *= 2;
    char* nb = (char*)realloc(*buf, ncap);
    if (!nb) return;
    *buf = nb;
    *cap = ncap;
  }
  (*buf)[(*len)++] = '"';
  for (size_t i = 0; i < slen; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '"' || c == '\\') {
      (*buf)[(*len)++] = '\\';
      (*buf)[(*len)++] = (char)c;
    } else if (c == '\n') {
      (*buf)[(*len)++] = '\\';
      (*buf)[(*len)++] = 'n';
    } else if (c == '\r') {
      (*buf)[(*len)++] = '\\';
      (*buf)[(*len)++] = 'r';
    } else if (c == '\t') {
      (*buf)[(*len)++] = '\\';
      (*buf)[(*len)++] = 't';
    } else if (c >= 32) {
      (*buf)[(*len)++] = (char)c;
    }
  }
  (*buf)[(*len)++] = '"';
  (*buf)[*len] = '\0';
}

static void wv_sb_append_raw(char** buf, size_t* len, size_t* cap, const char* s) {
  size_t slen = strlen(s);
  size_t need = *len + slen + 2;
  if (need > *cap) {
    size_t ncap = (*cap ? *cap * 2 : 256);
    while (ncap < need) ncap *= 2;
    char* nb = (char*)realloc(*buf, ncap);
    if (!nb) return;
    *buf = nb;
    *cap = ncap;
  }
  memcpy(*buf + *len, s, slen);
  *len += slen;
  (*buf)[*len] = '\0';
}

static HRESULT STDMETHODCALLTYPE wv_msg_invoke(WV2WebMessageHandler* This, WV2CoreWebView2* sender, WV2WebMessageReceivedEventArgs* args) {
  (void)sender;
  WV2MsgHandlerImpl* self = (WV2MsgHandlerImpl*)This;
  if (!self->owner || self->owner->closed || !args) return S_OK;
  LPWSTR wmsg = NULL;
  if (FAILED(args->lpVtbl->TryGetWebMessageAsString(args, &wmsg)) || !wmsg) {
    args->lpVtbl->get_WebMessageAsJson(args, &wmsg);
  }
  if (wmsg) {
    char* utf8 = wv_wide_to_utf8_malloc(wmsg);
    if (utf8 && strncmp(utf8, "__mylang_drop__:", 16) == 0) {
      char* out = NULL;
      size_t olen = 0, ocap = 0;
      wv_sb_append_raw(&out, &olen, &ocap, "__mylang_drop__:{\"meta\":");
      const char* meta = utf8 + 16;
      wv_sb_append_raw(&out, &olen, &ocap, (*meta ? meta : "{}"));
      wv_sb_append_raw(&out, &olen, &ocap, ",\"paths\":[");
      WV2WebMessageReceivedEventArgs2* args2 = NULL;
      if (SUCCEEDED(args->lpVtbl->QueryInterface(args, &kIID_WV2MsgArgs2, (void**)&args2)) && args2) {
        WV2ObjectCollectionView* coll = NULL;
        if (SUCCEEDED(args2->lpVtbl->get_AdditionalObjects(args2, &coll)) && coll) {
          UINT32 count = 0;
          if (SUCCEEDED(coll->lpVtbl->get_Count(coll, &count))) {
            int first = 1;
            for (UINT32 i = 0; i < count; ++i) {
              WV2Unknown* unk = NULL;
              if (SUCCEEDED(coll->lpVtbl->GetValueAtIndex(coll, i, &unk)) && unk) {
                WV2File* wf = NULL;
                if (SUCCEEDED(unk->lpVtbl->QueryInterface(unk, &kIID_WV2File, (void**)&wf)) && wf) {
                  LPWSTR wpath = NULL;
                  if (SUCCEEDED(wf->lpVtbl->get_Path(wf, &wpath)) && wpath) {
                    char* upath = wv_wide_to_utf8_malloc(wpath);
                    if (upath && upath[0]) {
                      if (!first) wv_sb_append_raw(&out, &olen, &ocap, ",");
                      first = 0;
                      wv_sb_append_json_str(&out, &olen, &ocap, upath);
                    }
                    free(upath);
                    if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wpath);
                  }
                  wf->lpVtbl->Release(wf);
                }
                unk->lpVtbl->Release(unk);
              }
            }
          }
          coll->lpVtbl->Release(coll);
        }
        args2->lpVtbl->Release(args2);
      }
      wv_sb_append_raw(&out, &olen, &ocap, "]}");
      wv_push_event(self->owner, WV_EV_MESSAGE, 0, out ? out : "");
      free(out);
    } else {
      wv_push_event(self->owner, WV_EV_MESSAGE, 0, utf8 ? utf8 : "");
    }
    free(utf8);
    if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wmsg);
  }
  return S_OK;
}
static const WV2WebMessageHandlerVtbl g_wv_msg_vtbl = {
  wv_msg_qi, wv_msg_addref, wv_msg_release, wv_msg_invoke
};

/* DocumentTitleChanged handler */
typedef struct WV2TitleHandlerImpl {
  WV2TitleChangedHandler base;
  ULONG ref_count;
  MyWebView* owner;
} WV2TitleHandlerImpl;

static HRESULT STDMETHODCALLTYPE wv_title_qi(WV2TitleChangedHandler* This, const GUID* riid, void** ppv) {
  (void)riid; *ppv = This; This->lpVtbl->AddRef(This); return S_OK;
}
static ULONG STDMETHODCALLTYPE wv_title_addref(WV2TitleChangedHandler* This) {
  return InterlockedIncrement((LONG*)&((WV2TitleHandlerImpl*)This)->ref_count);
}
static ULONG STDMETHODCALLTYPE wv_title_release(WV2TitleChangedHandler* This) {
  WV2TitleHandlerImpl* self = (WV2TitleHandlerImpl*)This;
  ULONG c = InterlockedDecrement((LONG*)&self->ref_count);
  if (c == 0) free(self);
  return c;
}
static HRESULT STDMETHODCALLTYPE wv_title_invoke(WV2TitleChangedHandler* This, WV2CoreWebView2* sender, WV2IUnknown* args) {
  (void)args;
  WV2TitleHandlerImpl* self = (WV2TitleHandlerImpl*)This;
  if (!self->owner || self->owner->closed || !sender) return S_OK;
  LPWSTR wt = NULL;
  if (SUCCEEDED(sender->lpVtbl->get_DocumentTitle(sender, &wt)) && wt) {
    char* utf8 = wv_wide_to_utf8_malloc(wt);
    wv_push_event(self->owner, WV_EV_TITLE, 0, utf8 ? utf8 : "");
    free(utf8);
    if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wt);
  }
  return S_OK;
}
static const WV2TitleChangedHandlerVtbl g_wv_title_vtbl = {
  wv_title_qi, wv_title_addref, wv_title_release, wv_title_invoke
};

/* ControllerCompleted handler */
typedef struct WV2CtrlHandlerImpl {
  WV2CtrlCompletedHandler base;
  ULONG ref_count;
  MyWebView* owner;
} WV2CtrlHandlerImpl;

static HRESULT STDMETHODCALLTYPE wv_ctrl_qi(WV2CtrlCompletedHandler* This, const GUID* riid, void** ppv) {
  (void)riid; *ppv = This; This->lpVtbl->AddRef(This); return S_OK;
}
static ULONG STDMETHODCALLTYPE wv_ctrl_addref(WV2CtrlCompletedHandler* This) {
  return InterlockedIncrement((LONG*)&((WV2CtrlHandlerImpl*)This)->ref_count);
}
static ULONG STDMETHODCALLTYPE wv_ctrl_release(WV2CtrlCompletedHandler* This) {
  WV2CtrlHandlerImpl* self = (WV2CtrlHandlerImpl*)This;
  ULONG c = InterlockedDecrement((LONG*)&self->ref_count);
  if (c == 0) free(self);
  return c;
}
static HRESULT STDMETHODCALLTYPE wv_ctrl_invoke(WV2CtrlCompletedHandler* This, HRESULT hr, WV2Controller* ctrl) {
  WV2CtrlHandlerImpl* self = (WV2CtrlHandlerImpl*)This;
  MyWebView* w = self->owner;
  if (!w || w->closed || FAILED(hr) || !ctrl) return S_OK;

  w->ctrl = ctrl;
  ctrl->lpVtbl->AddRef(ctrl);
  ctrl->lpVtbl->get_CoreWebView2(ctrl, &w->wv);

  /* Apply bounds */
  RECT rc;
  if (w->has_bounds) {
    rc = w->bounds_val;
  } else {
    GetClientRect(w->hwnd, &rc);
  }
  ctrl->lpVtbl->put_Bounds(ctrl, rc);
  ctrl->lpVtbl->put_IsVisible(ctrl, TRUE);
  if (w->has_zoom) ctrl->lpVtbl->put_ZoomFactor(ctrl, w->zoom_val);

  if (w->wv) {
    /* Apply pending settings */
    WV2Settings* st = NULL;
    if (SUCCEEDED(w->wv->lpVtbl->get_Settings(w->wv, &st)) && st) {
      st->lpVtbl->put_IsScriptEnabled(st, TRUE);
      st->lpVtbl->put_IsWebMessageEnabled(st, TRUE);
      if (w->has_devtools) st->lpVtbl->put_AreDevToolsEnabled(st, w->devtools_val ? TRUE : FALSE);
      if (w->has_ctx_menu) st->lpVtbl->put_AreDefaultContextMenusEnabled(st, w->ctx_menu_val ? TRUE : FALSE);
      st->lpVtbl->Release(st);
    }

    /* Register WebMessageReceived and DocumentTitleChanged */
    WV2MsgHandlerImpl* mh = (WV2MsgHandlerImpl*)calloc(1, sizeof(WV2MsgHandlerImpl));
    if (mh) {
      mh->base.lpVtbl = &g_wv_msg_vtbl;
      mh->ref_count = 1;
      mh->owner = w;
      WV2EventRegistrationToken tok = {0};
      w->wv->lpVtbl->add_WebMessageReceived(w->wv, &mh->base, &tok);
      mh->base.lpVtbl->Release(&mh->base);
    }
    WV2TitleHandlerImpl* th = (WV2TitleHandlerImpl*)calloc(1, sizeof(WV2TitleHandlerImpl));
    if (th) {
      th->base.lpVtbl = &g_wv_title_vtbl;
      th->ref_count = 1;
      th->owner = w;
      WV2EventRegistrationToken tok = {0};
      w->wv->lpVtbl->add_DocumentTitleChanged(w->wv, &th->base, &tok);
      th->base.lpVtbl->Release(&th->base);
    }

    w->ready = 1;
    wv_push_event(w, WV_EV_READY, 0, "");

    /* Flush queued document-created init scripts BEFORE initial navigation */
    for (int i = 0; i < w->pending_init_len; ++i) {
      wchar_t* wjs = wv_utf8_to_wide(w->pending_init_scripts[i]);
      if (wjs) {
        w->wv->lpVtbl->AddScriptToExecuteOnDocumentCreated(w->wv, wjs, NULL);
        free(wjs);
      }
      free(w->pending_init_scripts[i]);
    }
    free(w->pending_init_scripts);
    w->pending_init_scripts = NULL;
    w->pending_init_len = 0;
    w->pending_init_cap = 0;

    /* Flush queued initial navigation / HTML */
    if (w->pending_url) {
      wchar_t* wu = wv_utf8_to_wide(w->pending_url);
      if (wu) { w->wv->lpVtbl->Navigate(w->wv, wu); free(wu); }
      free(w->pending_url);
      w->pending_url = NULL;
    } else if (w->pending_html) {
      wchar_t* wh = wv_utf8_to_wide(w->pending_html);
      if (wh) { w->wv->lpVtbl->NavigateToString(w->wv, wh); free(wh); }
      free(w->pending_html);
      w->pending_html = NULL;
    }

    /* Flush queued eval scripts */
    for (int i = 0; i < w->pending_eval_len; ++i) {
      wv_exec_script_now(w, w->pending_evals[i].js, w->pending_evals[i].req_id);
      free(w->pending_evals[i].js);
    }
    free(w->pending_evals);
    w->pending_evals = NULL;
    w->pending_eval_len = 0;
    w->pending_eval_cap = 0;
  }
  return S_OK;
}
static const WV2CtrlCompletedHandlerVtbl g_wv_ctrl_vtbl = {
  wv_ctrl_qi, wv_ctrl_addref, wv_ctrl_release, wv_ctrl_invoke
};

/* EnvCompleted handler */
typedef struct WV2EnvHandlerImpl {
  WV2EnvCompletedHandler base;
  ULONG ref_count;
  MyWebView* owner;
} WV2EnvHandlerImpl;

static HRESULT STDMETHODCALLTYPE wv_env_qi(WV2EnvCompletedHandler* This, const GUID* riid, void** ppv) {
  (void)riid; *ppv = This; This->lpVtbl->AddRef(This); return S_OK;
}
static ULONG STDMETHODCALLTYPE wv_env_addref(WV2EnvCompletedHandler* This) {
  return InterlockedIncrement((LONG*)&((WV2EnvHandlerImpl*)This)->ref_count);
}
static ULONG STDMETHODCALLTYPE wv_env_release(WV2EnvCompletedHandler* This) {
  WV2EnvHandlerImpl* self = (WV2EnvHandlerImpl*)This;
  ULONG c = InterlockedDecrement((LONG*)&self->ref_count);
  if (c == 0) free(self);
  return c;
}
static HRESULT STDMETHODCALLTYPE wv_env_invoke(WV2EnvCompletedHandler* This, HRESULT hr, WV2Environment* env) {
  WV2EnvHandlerImpl* self = (WV2EnvHandlerImpl*)This;
  MyWebView* w = self->owner;
  if (!w || w->closed || FAILED(hr) || !env) return S_OK;
  w->env = env;
  env->lpVtbl->AddRef(env);
  WV2CtrlHandlerImpl* ch = (WV2CtrlHandlerImpl*)calloc(1, sizeof(WV2CtrlHandlerImpl));
  if (ch) {
    ch->base.lpVtbl = &g_wv_ctrl_vtbl;
    ch->ref_count = 1;
    ch->owner = w;
    env->lpVtbl->CreateCoreWebView2Controller(env, w->hwnd, &ch->base);
    ch->base.lpVtbl->Release(&ch->base);
  }
  return S_OK;
}
static const WV2EnvCompletedHandlerVtbl g_wv_env_vtbl = {
  wv_env_qi, wv_env_addref, wv_env_release, wv_env_invoke
};

/* ---- Standalone Host Window ---- */

static const wchar_t* kWVClassName = L"MylangWebViewHostClass";
static int g_wv_class_registered = 0;

static void wv_record_placement(MyWebView* w) {
  if (!w || !w->hwnd || !w->owns_hwnd) return;
  WINDOWPLACEMENT wp;
  memset(&wp, 0, sizeof(wp));
  wp.length = sizeof(wp);
  if (GetWindowPlacement(w->hwnd, &wp)) {
    RECT r = wp.rcNormalPosition;
    int rw = r.right - r.left;
    int rh = r.bottom - r.top;
    if (rw >= 200 && rh >= 150) {
      w->win_x = r.left;
      w->win_y = r.top;
      w->win_w = rw;
      w->win_h = rh;
      w->has_win_pos = 1;
      g_last_win_x = r.left;
      g_last_win_y = r.top;
      g_last_win_w = rw;
      g_last_win_h = rh;
    }
    w->win_max = (wp.showCmd == SW_SHOWMAXIMIZED) ? 1 : 0;
    g_last_win_max = w->win_max;
  }
}

static LRESULT CALLBACK wv_host_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  MyWebView* w = (MyWebView*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  if (msg == WM_MOVE && w) {
    wv_record_placement(w);
  }
  if (msg == WM_SIZE && w) {
    wv_record_placement(w);
    if (w->ctrl && !w->has_bounds) {
      RECT rc;
      GetClientRect(hwnd, &rc);
      w->ctrl->lpVtbl->put_Bounds(w->ctrl, rc);
      return 0;
    }
  }
  if (msg == WM_CLOSE && w) {
    wv_record_placement(w);
    w->closed = 1;
    DestroyWindow(hwnd);
    return 0;
  }
  if (msg == WM_DESTROY && w) {
    w->closed = 1;
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

static void wv_start_env(MyWebView* w, const char* user_data_dir) {
  wv_ensure_com();
  wv_init_loader();
  if (!g_wv_create_env && !g_wv_create_env_internal) return;

  wchar_t* wdir = (user_data_dir && user_data_dir[0]) ? wv_utf8_to_wide(user_data_dir) : NULL;
  WV2EnvHandlerImpl* eh = (WV2EnvHandlerImpl*)calloc(1, sizeof(WV2EnvHandlerImpl));
  if (eh) {
    eh->base.lpVtbl = &g_wv_env_vtbl;
    eh->ref_count = 1;
    eh->owner = w;
    if (g_wv_create_env) {
      g_wv_create_env(NULL, wdir, NULL, &eh->base);
    } else if (g_wv_create_env_internal) {
      g_wv_create_env_internal(TRUE, 0, wdir, NULL, &eh->base);
    }
    eh->base.lpVtbl->Release(&eh->base);
  }
  free(wdir);
}

/* ---- Exported C ABI (Windows) ---- */

void mylang_wv_set_loader_path(const char* path) {
  g_wv_loader_inited = 0;
  g_wv_custom_loader[0] = L'\0';
  if (path && path[0]) {
    MultiByteToWideChar(CP_UTF8, 0, path, -1, g_wv_custom_loader, MAX_PATH);
    g_wv_custom_loader[MAX_PATH - 1] = L'\0';
  }
}

int32_t mylang_wv_is_available(void) {
  wv_init_loader();
  return (g_wv_create_env != NULL || g_wv_create_env_internal != NULL) ? 1 : 0;
}

const char* mylang_wv_runtime_version(void) {
  wv_init_loader();
  return wv_dup_str(g_wv_cached_version);
}

void* mylang_wv_create(const char* title, int32_t width, int32_t height, const char* user_data_dir) {
  wv_ensure_com();
  wv_init_loader();
  if (!g_wv_create_env && !g_wv_create_env_internal) return NULL;

  HINSTANCE hinst = GetModuleHandleW(NULL);
  if (!g_wv_class_registered) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wv_host_wndproc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = kWVClassName;
    RegisterClassExW(&wc);
    g_wv_class_registered = 1;
  }

  MyWebView* w = (MyWebView*)calloc(1, sizeof(MyWebView));
  if (!w) return NULL;
  w->owns_hwnd = 1;
  w->width = width > 0 ? width : 800;
  w->height = height > 0 ? height : 600;

  wchar_t* wtitle = wv_utf8_to_wide(title ? title : "WebView2");
  w->hwnd = CreateWindowExW(
      0, kWVClassName, wtitle ? wtitle : L"WebView2",
      WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
      w->width, w->height, NULL, NULL, hinst, NULL);
  free(wtitle);
  if (!w->hwnd) {
    free(w);
    return NULL;
  }
  SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, (LONG_PTR)w);
  ShowWindow(w->hwnd, SW_SHOW);
  UpdateWindow(w->hwnd);
  wv_record_placement(w);

  wv_start_env(w, user_data_dir);
  return w;
}

void mylang_wv_set_window_bounds(void* wvp, int32_t x, int32_t y, int32_t width, int32_t height, int32_t maximized) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !w->hwnd || !w->owns_hwnd) return;
  int32_t ww = width >= 320 ? width : 960;
  int32_t wh = height >= 240 ? height : 640;
  int32_t vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
  int32_t vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  int32_t vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  int32_t vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  int32_t wx = x;
  int32_t wy = y;
  if (vw > 0 && vh > 0) {
    if (wx < vx - ww + 120) wx = vx + 40;
    if (wx > vx + vw - 120) wx = vx + 40;
    if (wy < vy) wy = vy + 20;
    if (wy > vy + vh - 100) wy = vy + 20;
  }
  WINDOWPLACEMENT wp;
  memset(&wp, 0, sizeof(wp));
  wp.length = sizeof(wp);
  wp.rcNormalPosition.left = wx;
  wp.rcNormalPosition.top = wy;
  wp.rcNormalPosition.right = wx + ww;
  wp.rcNormalPosition.bottom = wy + wh;
  wp.showCmd = maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
  SetWindowPlacement(w->hwnd, &wp);
  wv_record_placement(w);
}

int32_t mylang_wv_window_x(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return g_last_win_x;
  if (w->hwnd && !w->closed) wv_record_placement(w);
  return w->win_x;
}

int32_t mylang_wv_window_y(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return g_last_win_y;
  if (w->hwnd && !w->closed) wv_record_placement(w);
  return w->win_y;
}

int32_t mylang_wv_window_w(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return g_last_win_w;
  if (w->hwnd && !w->closed) wv_record_placement(w);
  return w->win_w;
}

int32_t mylang_wv_window_h(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return g_last_win_h;
  if (w->hwnd && !w->closed) wv_record_placement(w);
  return w->win_h;
}

int32_t mylang_wv_window_maximized(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return g_last_win_max;
  if (w->hwnd && !w->closed) wv_record_placement(w);
  return w->win_max;
}

void* mylang_wv_attach(void* parent_hwnd, int32_t x, int32_t y, int32_t width, int32_t height, const char* user_data_dir) {
  if (!parent_hwnd) return NULL;
  wv_ensure_com();
  wv_init_loader();
  if (!g_wv_create_env && !g_wv_create_env_internal) return NULL;

  MyWebView* w = (MyWebView*)calloc(1, sizeof(MyWebView));
  if (!w) return NULL;
  w->hwnd = (HWND)parent_hwnd;
  w->owns_hwnd = 0;
  w->has_bounds = 1;
  w->bounds_val.left = x;
  w->bounds_val.top = y;
  w->bounds_val.right = x + (width > 0 ? width : 640);
  w->bounds_val.bottom = y + (height > 0 ? height : 480);

  wv_start_env(w, user_data_dir);
  return w;
}

void mylang_wv_destroy(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return;
  w->closed = 1;
  if (w->ctrl) {
    w->ctrl->lpVtbl->Close(w->ctrl);
    w->ctrl->lpVtbl->Release(w->ctrl);
    w->ctrl = NULL;
  }
  if (w->wv) {
    w->wv->lpVtbl->Release(w->wv);
    w->wv = NULL;
  }
  if (w->env) {
    w->env->lpVtbl->Release(w->env);
    w->env = NULL;
  }
  if (w->owns_hwnd && w->hwnd && IsWindow(w->hwnd)) {
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(w->hwnd);
  }
  w->hwnd = NULL;
  free(w->pending_url);
  free(w->pending_html);
  for (int i = 0; i < w->pending_init_len; ++i) free(w->pending_init_scripts[i]);
  free(w->pending_init_scripts);
  for (int i = 0; i < w->pending_eval_len; ++i) free(w->pending_evals[i].js);
  free(w->pending_evals);
  for (int i = 0; i < w->ev_len; ++i) free(w->events[i].data);
  free(w->events);
  free(w->last_ev_data);
  free(w);
}

void mylang_wv_navigate(void* wvp, const char* url) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !url) return;
  if (w->wv) {
    wchar_t* wu = wv_utf8_to_wide(url);
    if (wu) { w->wv->lpVtbl->Navigate(w->wv, wu); free(wu); }
  } else {
    free(w->pending_html); w->pending_html = NULL;
    free(w->pending_url);  w->pending_url = _strdup(url);
  }
}

void mylang_wv_set_html(void* wvp, const char* html) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !html) return;
  if (w->wv) {
    wchar_t* wh = wv_utf8_to_wide(html);
    if (wh) { w->wv->lpVtbl->NavigateToString(w->wv, wh); free(wh); }
  } else {
    free(w->pending_url);  w->pending_url = NULL;
    free(w->pending_html); w->pending_html = _strdup(html);
  }
}

void mylang_wv_reload(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (w && w->wv) w->wv->lpVtbl->Reload(w->wv);
}

void mylang_wv_go_back(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (w && w->wv) w->wv->lpVtbl->GoBack(w->wv);
}

void mylang_wv_go_forward(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (w && w->wv) w->wv->lpVtbl->GoForward(w->wv);
}

const char* mylang_wv_url(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !w->wv) return wv_dup_str(w && w->pending_url ? w->pending_url : "");
  LPWSTR wu = NULL;
  if (SUCCEEDED(w->wv->lpVtbl->get_Source(w->wv, &wu)) && wu) {
    char* utf8 = wv_wide_to_utf8_malloc(wu);
    char* res = wv_dup_str(utf8 ? utf8 : "");
    free(utf8);
    if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wu);
    return res;
  }
  return wv_dup_str("");
}

const char* mylang_wv_title(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !w->wv) return wv_dup_str("");
  LPWSTR wt = NULL;
  if (SUCCEEDED(w->wv->lpVtbl->get_DocumentTitle(w->wv, &wt)) && wt) {
    char* utf8 = wv_wide_to_utf8_malloc(wt);
    char* res = wv_dup_str(utf8 ? utf8 : "");
    free(utf8);
    if (g_wv_CoTaskMemFree) g_wv_CoTaskMemFree(wt);
    return res;
  }
  return wv_dup_str("");
}

void mylang_wv_add_init_script(void* wvp, const char* js) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !js) return;
  if (w->wv) {
    wchar_t* wjs = wv_utf8_to_wide(js);
    if (wjs) {
      w->wv->lpVtbl->AddScriptToExecuteOnDocumentCreated(w->wv, wjs, NULL);
      free(wjs);
    }
  } else {
    if (w->pending_init_len >= w->pending_init_cap) {
      int ncap = w->pending_init_cap ? w->pending_init_cap * 2 : 4;
      char** ns = (char**)realloc(w->pending_init_scripts, (size_t)ncap * sizeof(char*));
      if (!ns) return;
      w->pending_init_scripts = ns;
      w->pending_init_cap = ncap;
    }
    w->pending_init_scripts[w->pending_init_len++] = _strdup(js);
  }
}

void mylang_wv_eval_id(void* wvp, const char* js, int32_t req_id) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !js) return;
  if (w->wv) {
    wv_exec_script_now(w, js, req_id);
  } else {
    if (w->pending_eval_len >= w->pending_eval_cap) {
      int ncap = w->pending_eval_cap ? w->pending_eval_cap * 2 : 8;
      WVPendingEval* ne = (WVPendingEval*)realloc(w->pending_evals, (size_t)ncap * sizeof(WVPendingEval));
      if (!ne) return;
      w->pending_evals = ne;
      w->pending_eval_cap = ncap;
    }
    w->pending_evals[w->pending_eval_len].js = _strdup(js);
    w->pending_evals[w->pending_eval_len].req_id = req_id;
    w->pending_eval_len++;
  }
}

void mylang_wv_post_message(void* wvp, const char* json) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || !w->wv || !json) return;
  wchar_t* wj = wv_utf8_to_wide(json);
  if (wj) {
    w->wv->lpVtbl->PostWebMessageAsJson(w->wv, wj);
    free(wj);
  }
}

void mylang_wv_set_bounds(void* wvp, int32_t x, int32_t y, int32_t width, int32_t height) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return;
  RECT rc = { x, y, x + width, y + height };
  w->has_bounds = 1;
  w->bounds_val = rc;
  if (w->ctrl) w->ctrl->lpVtbl->put_Bounds(w->ctrl, rc);
}

void mylang_wv_set_zoom(void* wvp, double factor) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return;
  w->has_zoom = 1;
  w->zoom_val = factor;
  if (w->ctrl) w->ctrl->lpVtbl->put_ZoomFactor(w->ctrl, factor);
}

void mylang_wv_set_devtools(void* wvp, int32_t enabled) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return;
  w->has_devtools = 1;
  w->devtools_val = enabled ? 1 : 0;
  if (w->wv) {
    WV2Settings* st = NULL;
    if (SUCCEEDED(w->wv->lpVtbl->get_Settings(w->wv, &st)) && st) {
      st->lpVtbl->put_AreDevToolsEnabled(st, enabled ? TRUE : FALSE);
      st->lpVtbl->Release(st);
    }
  }
}

void mylang_wv_set_context_menu(void* wvp, int32_t enabled) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w) return;
  w->has_ctx_menu = 1;
  w->ctx_menu_val = enabled ? 1 : 0;
  if (w->wv) {
    WV2Settings* st = NULL;
    if (SUCCEEDED(w->wv->lpVtbl->get_Settings(w->wv, &st)) && st) {
      st->lpVtbl->put_AreDefaultContextMenusEnabled(st, enabled ? TRUE : FALSE);
      st->lpVtbl->Release(st);
    }
  }
}

int32_t mylang_wv_poll_event(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || w->closed) return WV_EV_CLOSED;
  if (wv_pop_event(w)) return w->last_ev_kind;

  MSG msg;
  while (!w->closed) {
    BOOL r = GetMessageW(&msg, NULL, 0, 0);
    if (r <= 0) {
      w->closed = 1;
      return WV_EV_CLOSED;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
    if (wv_pop_event(w)) return w->last_ev_kind;
  }
  return WV_EV_CLOSED;
}

int32_t mylang_wv_poll_pending(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || w->closed) return WV_EV_CLOSED;
  if (wv_pop_event(w)) return w->last_ev_kind;
  return WV_EV_CLOSED;
}

int32_t mylang_wv_step(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  if (!w || w->closed) return 0;
  MSG msg;
  while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
    if (msg.message == WM_QUIT) {
      w->closed = 1;
      return 0;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return w->closed ? 0 : 1;
}

const char* mylang_wv_event_data(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  return wv_dup_str((w && w->last_ev_data) ? w->last_ev_data : "");
}

int32_t mylang_wv_event_id(void* wvp) {
  MyWebView* w = (MyWebView*)wvp;
  return w ? w->last_ev_id : 0;
}

#else /* Non-Windows stubs */

void mylang_wv_set_loader_path(const char* path) { (void)path; }
int32_t mylang_wv_is_available(void) { return 0; }
const char* mylang_wv_runtime_version(void) { return wv_dup_str(""); }
void* mylang_wv_create(const char* title, int32_t width, int32_t height, const char* user_data_dir) {
  (void)title; (void)width; (void)height; (void)user_data_dir; return NULL;
}
void* mylang_wv_attach(void* parent_hwnd, int32_t x, int32_t y, int32_t width, int32_t height, const char* user_data_dir) {
  (void)parent_hwnd; (void)x; (void)y; (void)width; (void)height; (void)user_data_dir; return NULL;
}
void mylang_wv_destroy(void* wvp) { (void)wvp; }
void mylang_wv_navigate(void* wvp, const char* url) { (void)wvp; (void)url; }
void mylang_wv_set_html(void* wvp, const char* html) { (void)wvp; (void)html; }
void mylang_wv_reload(void* wvp) { (void)wvp; }
void mylang_wv_go_back(void* wvp) { (void)wvp; }
void mylang_wv_go_forward(void* wvp) { (void)wvp; }
const char* mylang_wv_url(void* wvp) { (void)wvp; return wv_dup_str(""); }
const char* mylang_wv_title(void* wvp) { (void)wvp; return wv_dup_str(""); }
void mylang_wv_add_init_script(void* wvp, const char* js) { (void)wvp; (void)js; }
void mylang_wv_eval_id(void* wvp, const char* js, int32_t req_id) { (void)wvp; (void)js; (void)req_id; }
void mylang_wv_post_message(void* wvp, const char* json) { (void)wvp; (void)json; }
void mylang_wv_set_bounds(void* wvp, int32_t x, int32_t y, int32_t width, int32_t height) {
  (void)wvp; (void)x; (void)y; (void)width; (void)height;
}
void mylang_wv_set_zoom(void* wvp, double factor) { (void)wvp; (void)factor; }
void mylang_wv_set_devtools(void* wvp, int32_t enabled) { (void)wvp; (void)enabled; }
void mylang_wv_set_context_menu(void* wvp, int32_t enabled) { (void)wvp; (void)enabled; }
int32_t mylang_wv_poll_event(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_poll_pending(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_step(void* wvp) { (void)wvp; return 0; }
const char* mylang_wv_event_data(void* wvp) { (void)wvp; return wv_dup_str(""); }
int32_t mylang_wv_event_id(void* wvp) { (void)wvp; return 0; }
void mylang_wv_set_window_bounds(void* wvp, int32_t x, int32_t y, int32_t width, int32_t height, int32_t maximized) {
  (void)wvp; (void)x; (void)y; (void)width; (void)height; (void)maximized;
}
int32_t mylang_wv_window_x(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_window_y(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_window_w(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_window_h(void* wvp) { (void)wvp; return 0; }
int32_t mylang_wv_window_maximized(void* wvp) { (void)wvp; return 0; }

#endif /* _WIN32 */
