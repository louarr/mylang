/* User/custom Win32 controls with registered window classes (included by mylang_gui.c). */

typedef struct GuiCustomClassEntry {
  char* name;
  int32_t managed;
#ifdef _WIN32
  HBRUSH owned_brush;
#endif
} GuiCustomClassEntry;

static GuiCustomClassEntry* g_gui_custom_classes = NULL;
static int32_t g_gui_custom_class_len = 0;
static int32_t g_gui_custom_class_cap = 0;

typedef struct GuiCustomState {
  char* class_name;
  void* user_data;
  int32_t* sub_msgs;
  int32_t sub_len;
  int32_t sub_cap;
  int32_t uses_managed;
  int32_t subclassed;
  void* subproc;
} GuiCustomState;

void gui_custom_free(void* p) {
  GuiCustomState* cs = (GuiCustomState*)p;
  if (!cs) return;
  mylang_free(cs->class_name);
  mylang_free(cs->sub_msgs);
  mylang_free(cs);
}

static int gui_custom_parse_hex_rgb(const char* s, uint32_t* out_rgb) {
  if (!s) return 0;
  if (*s == '#') s++;
  if (strlen(s) != 6) return 0;
  uint32_t v = 0;
  for (int i = 0; i < 6; ++i) {
    char c = s[i];
    uint32_t d = 0;
    if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
    else return 0;
    v = (v << 4) | d;
  }
  *out_rgb = v;
  return 1;
}

static int32_t gui_custom_find_class(const char* name) {
  if (!name) return -1;
  for (int32_t i = 0; i < g_gui_custom_class_len; ++i) {
    if (g_gui_custom_classes[i].name &&
        strcmp(g_gui_custom_classes[i].name, name) == 0) {
      return i;
    }
  }
  return -1;
}

#ifdef _WIN32
static wchar_t* gui_custom_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) return NULL;
  wchar_t* w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (!w) return NULL;
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}

static LPWSTR gui_custom_cursor_id(const char* cursor) {
  if (!cursor || !cursor[0] || strcmp(cursor, "arrow") == 0) return MAKEINTRESOURCEW(32512); /* IDC_ARROW */
  if (strcmp(cursor, "ibeam") == 0) return MAKEINTRESOURCEW(32513);   /* IDC_IBEAM */
  if (strcmp(cursor, "wait") == 0) return MAKEINTRESOURCEW(32514);    /* IDC_WAIT */
  if (strcmp(cursor, "cross") == 0) return MAKEINTRESOURCEW(32515);   /* IDC_CROSS */
  if (strcmp(cursor, "sizewe") == 0) return MAKEINTRESOURCEW(32644);  /* IDC_SIZEWE */
  if (strcmp(cursor, "sizens") == 0) return MAKEINTRESOURCEW(32645);  /* IDC_SIZENS */
  if (strcmp(cursor, "sizeall") == 0) return MAKEINTRESOURCEW(32646); /* IDC_SIZEALL */
  if (strcmp(cursor, "hand") == 0) return MAKEINTRESOURCEW(32649);    /* IDC_HAND */
  return MAKEINTRESOURCEW(32512);
}

static LRESULT CALLBACK mylang_gui_custom_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  MylangGuiWindow* win = (MylangGuiWindow*)GetPropW(hwnd, L"MylangGuiWin");
  int32_t wid = (int32_t)(intptr_t)GetPropW(hwnd, L"MylangGuiWid");
  if (win && wid > 0 && !win->suppress_events) {
    GuiWidget* gw = gui_find_widget(win, wid);
    if (gw && gw->kind == GUI_W_CUSTOM && gw->custom_state) {
      GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
      for (int32_t i = 0; i < cs->sub_len; ++i) {
        if (cs->sub_msgs[i] == (int32_t)msg) {
          gui_ev_push_custom(win, wid, GUI_EVK_CUSTOM_MSG, (int32_t)msg,
                             (int64_t)wp, (int64_t)lp);
          break;
        }
      }
    }
  }
  if (msg == WM_NCDESTROY) {
    RemovePropW(hwnd, L"MylangGuiWin");
    RemovePropW(hwnd, L"MylangGuiWid");
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

#define GUI_CUSTOM_SUBCLASS_ID ((UINT_PTR)0x4D594C01u)

static LRESULT CALLBACK mylang_gui_custom_subproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp,
                                                  UINT_PTR uIdSubclass,
                                                  DWORD_PTR dwRefData) {
  (void)dwRefData;
  MylangGuiWindow* win = (MylangGuiWindow*)GetPropW(hwnd, L"MylangGuiWin");
  int32_t wid = (int32_t)(intptr_t)GetPropW(hwnd, L"MylangGuiWid");
  if (win && wid > 0 && !win->suppress_events) {
    GuiWidget* gw = gui_find_widget(win, wid);
    if (gw && gw->kind == GUI_W_CUSTOM && gw->custom_state) {
      GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
      for (int32_t i = 0; i < cs->sub_len; ++i) {
        if (cs->sub_msgs[i] == (int32_t)msg) {
          gui_ev_push_custom(win, wid, GUI_EVK_CUSTOM_MSG, (int32_t)msg,
                             (int64_t)wp, (int64_t)lp);
          break;
        }
      }
    }
  }
  if (msg == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, mylang_gui_custom_subproc, uIdSubclass);
    RemovePropW(hwnd, L"MylangGuiWin");
    RemovePropW(hwnd, L"MylangGuiWid");
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}
#endif

int32_t mylang_gui_register_class(const char* name, void* wndproc,
                                  const char* bg_color, const char* cursor,
                                  int32_t double_clicks) {
  if (!name || !name[0]) return 0;
  if (gui_custom_find_class(name) >= 0) return 1; /* already registered */

#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  if (!wname) return 0;
  HBRUSH owned_brush = NULL;
  HBRUSH hbr = (HBRUSH)(COLOR_WINDOW + 1);
  uint32_t rgb = 0;
  if (bg_color && (strcmp(bg_color, "none") == 0 ||
                   strcmp(bg_color, "transparent") == 0)) {
    hbr = NULL;
  } else if (bg_color && bg_color[0] &&
             gui_custom_parse_hex_rgb(bg_color, &rgb)) {
    owned_brush = CreateSolidBrush(
        RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    if (owned_brush) hbr = owned_brush;
  }
  WNDCLASSEXW wc;
  memset(&wc, 0, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | (double_clicks ? CS_DBLCLKS : 0);
  wc.lpfnWndProc = wndproc ? (WNDPROC)wndproc : mylang_gui_custom_wndproc;
  wc.hInstance = GetModuleHandleW(NULL);
  wc.hCursor = LoadCursorW(NULL, gui_custom_cursor_id(cursor));
  wc.hbrBackground = hbr;
  wc.lpszClassName = wname;
  ATOM atom = RegisterClassExW(&wc);
  free(wname);
  if (!atom) {
    if (owned_brush) DeleteObject(owned_brush);
    return 0;
  }
#else
  (void)wndproc;
  (void)bg_color;
  (void)cursor;
  (void)double_clicks;
#endif

  if (g_gui_custom_class_len >= g_gui_custom_class_cap) {
    int32_t ncap = g_gui_custom_class_cap ? g_gui_custom_class_cap * 2 : 8;
    GuiCustomClassEntry* ne = (GuiCustomClassEntry*)realloc(
        g_gui_custom_classes, (size_t)ncap * sizeof(GuiCustomClassEntry));
    if (!ne) return 0;
    g_gui_custom_classes = ne;
    g_gui_custom_class_cap = ncap;
  }
  GuiCustomClassEntry* e = &g_gui_custom_classes[g_gui_custom_class_len++];
  e->name = (char*)malloc(strlen(name) + 1);
  if (e->name) strcpy(e->name, name);
  e->managed = (wndproc == NULL) ? 1 : 0;
#ifdef _WIN32
  e->owned_brush = owned_brush;
#endif
  return 1;
}

int32_t mylang_gui_is_class_registered(const char* name) {
  if (!name || !name[0]) return 0;
  if (gui_custom_find_class(name) >= 0) return 1;
#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  if (!wname) return 0;
  WNDCLASSEXW wc;
  memset(&wc, 0, sizeof(wc));
  wc.cbSize = sizeof(wc);
  BOOL found = GetClassInfoExW(GetModuleHandleW(NULL), wname, &wc) ||
               GetClassInfoExW(NULL, wname, &wc);
  free(wname);
  return found ? 1 : 0;
#else
  return 0;
#endif
}

int32_t mylang_gui_load_control_dll(const char* dll_name) {
  if (!dll_name || !dll_name[0]) return 0;
#ifdef _WIN32
  wchar_t* wdll = gui_custom_utf8_to_wide(dll_name);
  if (!wdll) return 0;
  HMODULE hmod = LoadLibraryW(wdll);
  free(wdll);
  return hmod ? 1 : 0;
#else
  return 0;
#endif
}

int32_t mylang_gui_unregister_class(const char* name) {
  if (!name || !name[0]) return 0;
  int32_t idx = gui_custom_find_class(name);
#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  BOOL ok = wname ? UnregisterClassW(wname, GetModuleHandleW(NULL)) : FALSE;
  free(wname);
  if (idx >= 0) {
    if (g_gui_custom_classes[idx].owned_brush) {
      DeleteObject(g_gui_custom_classes[idx].owned_brush);
    }
    free(g_gui_custom_classes[idx].name);
    if (idx + 1 < g_gui_custom_class_len) {
      memmove(&g_gui_custom_classes[idx], &g_gui_custom_classes[idx + 1],
              (size_t)(g_gui_custom_class_len - idx - 1) *
                  sizeof(GuiCustomClassEntry));
    }
    g_gui_custom_class_len--;
  }
  return ok ? 1 : 0;
#else
  if (idx < 0) return 0;
  free(g_gui_custom_classes[idx].name);
  if (idx + 1 < g_gui_custom_class_len) {
    memmove(&g_gui_custom_classes[idx], &g_gui_custom_classes[idx + 1],
            (size_t)(g_gui_custom_class_len - idx - 1) *
                sizeof(GuiCustomClassEntry));
  }
  g_gui_custom_class_len--;
  return 1;
#endif
}

int64_t mylang_gui_def_wndproc(void* hwnd, int32_t msg, int64_t wp, int64_t lp) {
#ifdef _WIN32
  return (int64_t)DefWindowProcW((HWND)hwnd, (UINT)msg, (WPARAM)wp, (LPARAM)lp);
#else
  (void)hwnd;
  (void)msg;
  (void)wp;
  (void)lp;
  return 0;
#endif
}

int64_t mylang_gui_def_subclass_proc(void* hwnd, int32_t msg, int64_t wp,
                                     int64_t lp) {
#ifdef _WIN32
  return (int64_t)DefSubclassProc((HWND)hwnd, (UINT)msg, (WPARAM)wp, (LPARAM)lp);
#else
  (void)hwnd;
  (void)msg;
  (void)wp;
  (void)lp;
  return 0;
#endif
}

void* mylang_gui_hwnd_user_data(void* hwnd) {
#ifdef _WIN32
  if (!hwnd) return NULL;
  return (void*)GetWindowLongPtrW((HWND)hwnd, GWLP_USERDATA);
#else
  (void)hwnd;
  return NULL;
#endif
}

void mylang_gui_hwnd_set_user_data(void* hwnd, void* data) {
#ifdef _WIN32
  if (hwnd) SetWindowLongPtrW((HWND)hwnd, GWLP_USERDATA, (LONG_PTR)data);
#else
  (void)hwnd;
  (void)data;
#endif
}

int32_t mylang_gui_add_custom(void* wp, const char* class_name,
                              const char* text, int32_t x, int32_t y,
                              int32_t w, int32_t h, int32_t style,
                              int32_t ex_style) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !class_name || !class_name[0]) return 0;
  if (w <= 0) w = 240;
  if (h <= 0) h = 160;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_CUSTOM, text ? text : "", x, y, w, h);
  if (!gw) return 0;
  GuiCustomState* cs = (GuiCustomState*)mylang_calloc(1, sizeof(GuiCustomState));
  if (!cs) exit(1);
  cs->class_name = gui_strdup(class_name);
  int32_t cidx = gui_custom_find_class(class_name);
  cs->uses_managed = (cidx >= 0 && g_gui_custom_classes[cidx].managed) ? 1 : 0;
  gw->custom_state = cs;
#ifdef _WIN32
  wchar_t* wcls = gui_custom_utf8_to_wide(class_name);
  if (wcls) {
    gui_create_win32_ctrl(win, gw, wcls,
                          WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | (DWORD)style,
                          (DWORD)ex_style, gw->h);
    free(wcls);
  }
  if (gw->hwnd) {
    SetPropW(gw->hwnd, L"MylangGuiWin", (HANDLE)win);
    SetPropW(gw->hwnd, L"MylangGuiWid", (HANDLE)(intptr_t)gw->id);
  }
#else
  (void)style;
  (void)ex_style;
#endif
  return gw->id;
}

void* mylang_gui_custom_hwnd(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return NULL;
#ifdef _WIN32
  return (void*)gw->hwnd;
#else
  return NULL;
#endif
}

int32_t mylang_gui_custom_width(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) return (int32_t)(rc.right - rc.left);
  }
#endif
  return gw->w;
}

int32_t mylang_gui_custom_height(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) return (int32_t)(rc.bottom - rc.top);
  }
#endif
  return gw->h;
}

int64_t mylang_gui_custom_send_msg(void* wp, int32_t id, int32_t msg,
                                   int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    return (int64_t)SendMessageW(gw->hwnd, (UINT)msg, (WPARAM)wp_arg,
                                 (LPARAM)lp_arg);
  }
#else
  (void)msg;
  (void)wp_arg;
  (void)lp_arg;
#endif
  return 0;
}

int32_t mylang_gui_custom_post_msg(void* wp, int32_t id, int32_t msg,
                                   int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    return PostMessageW(gw->hwnd, (UINT)msg, (WPARAM)wp_arg, (LPARAM)lp_arg)
               ? 1
               : 0;
  }
#else
  (void)msg;
  (void)wp_arg;
  (void)lp_arg;
#endif
  return 0;
}

void mylang_gui_custom_invalidate(void* wp, int32_t id, int32_t erase) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
#ifdef _WIN32
  if (gw->hwnd) InvalidateRect(gw->hwnd, NULL, erase ? TRUE : FALSE);
#else
  (void)erase;
#endif
}

void mylang_gui_custom_set_user_data(void* wp, int32_t id, void* data) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  cs->user_data = data;
#ifdef _WIN32
  if (gw->hwnd) SetWindowLongPtrW(gw->hwnd, GWLP_USERDATA, (LONG_PTR)data);
#endif
}

void* mylang_gui_custom_user_data(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return NULL;
  return ((GuiCustomState*)gw->custom_state)->user_data;
}

int32_t mylang_gui_custom_subclass(void* wp, int32_t id, void* subproc);

void mylang_gui_custom_subscribe_msg(void* wp, int32_t id, int32_t msg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (!cs->uses_managed && !cs->subclassed) {
    mylang_gui_custom_subclass(wp, id, NULL);
  }
  for (int32_t i = 0; i < cs->sub_len; ++i) {
    if (cs->sub_msgs[i] == msg) return;
  }
  if (cs->sub_len >= cs->sub_cap) {
    int32_t ncap = cs->sub_cap ? cs->sub_cap * 2 : 8;
    int32_t* nm = (int32_t*)mylang_realloc(cs->sub_msgs,
                                           (size_t)ncap * sizeof(int32_t));
    if (!nm) exit(1);
    cs->sub_msgs = nm;
    cs->sub_cap = ncap;
  }
  cs->sub_msgs[cs->sub_len++] = msg;
}

void mylang_gui_custom_unsubscribe_msg(void* wp, int32_t id, int32_t msg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  for (int32_t i = 0; i < cs->sub_len; ++i) {
    if (cs->sub_msgs[i] == msg) {
      if (i + 1 < cs->sub_len) {
        memmove(&cs->sub_msgs[i], &cs->sub_msgs[i + 1],
                (size_t)(cs->sub_len - i - 1) * sizeof(int32_t));
      }
      cs->sub_len--;
      return;
    }
  }
}

int32_t mylang_gui_custom_subclass(void* wp, int32_t id, void* subproc) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 0;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
#ifdef _WIN32
  if (gw->hwnd) {
    if (cs->subclassed) {
      SUBCLASSPROC old_proc =
          cs->subproc ? (SUBCLASSPROC)cs->subproc : mylang_gui_custom_subproc;
      RemoveWindowSubclass(gw->hwnd, old_proc, GUI_CUSTOM_SUBCLASS_ID);
      cs->subclassed = 0;
      cs->subproc = NULL;
    }
    SUBCLASSPROC next_proc =
        subproc ? (SUBCLASSPROC)subproc : mylang_gui_custom_subproc;
    if (!SetWindowSubclass(gw->hwnd, next_proc, GUI_CUSTOM_SUBCLASS_ID,
                           (DWORD_PTR)cs->user_data)) {
      return 0;
    }
  }
#endif
  cs->subclassed = 1;
  cs->subproc = subproc;
  return 1;
}

int32_t mylang_gui_custom_unsubclass(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 0;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (!cs->subclassed) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    SUBCLASSPROC old_proc =
        cs->subproc ? (SUBCLASSPROC)cs->subproc : mylang_gui_custom_subproc;
    RemoveWindowSubclass(gw->hwnd, old_proc, GUI_CUSTOM_SUBCLASS_ID);
  }
#endif
  cs->subclassed = 0;
  cs->subproc = NULL;
  return 1;
}

void mylang_gui_custom_simulate_notify(void* wp, int32_t id, int32_t code,
                                       int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  gui_ev_push_custom(win, id, GUI_EVK_CUSTOM_NOTIFY, code, wp_arg, lp_arg);
}

void mylang_gui_custom_simulate_msg(void* wp, int32_t id, int32_t msg,
                                    int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  gui_ev_push_custom(win, id, GUI_EVK_CUSTOM_MSG, msg, wp_arg, lp_arg);
}

int32_t mylang_gui_last_event_code(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_code : 0;
}

int64_t mylang_gui_last_event_wparam(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_wparam : 0;
}

int64_t mylang_gui_last_event_lparam(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_lparam : 0;
}

/* ---------- Flicker-free double-buffered PaintContext for WM_PAINT ---------- */

typedef struct GuiPaintCtx {
  int32_t w;
  int32_t h;
#ifdef _WIN32
  HWND hwnd;
  PAINTSTRUCT ps;
  HDC target_dc;
  HDC draw_dc;
  HBITMAP mem_bmp;
  HGDIOBJ old_bmp;
  int32_t double_buffered;
#endif
} GuiPaintCtx;

#ifdef _WIN32
static COLORREF gui_paint_color(const char* hex) {
  uint32_t rgb = 0;
  if (!gui_custom_parse_hex_rgb(hex, &rgb)) return RGB(0, 0, 0);
  return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}
#endif

void* mylang_gui_paint_begin(void* hwnd_ptr) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)calloc(1, sizeof(GuiPaintCtx));
  if (!ctx) return NULL;
#ifdef _WIN32
  if (hwnd_ptr) {
    ctx->hwnd = (HWND)hwnd_ptr;
    ctx->target_dc = BeginPaint(ctx->hwnd, &ctx->ps);
    RECT rc;
    memset(&rc, 0, sizeof(rc));
    GetClientRect(ctx->hwnd, &rc);
    ctx->w = (int32_t)(rc.right - rc.left);
    ctx->h = (int32_t)(rc.bottom - rc.top);
    ctx->draw_dc = ctx->target_dc;
    if (ctx->target_dc && ctx->w > 0 && ctx->h > 0) {
      HDC mem = CreateCompatibleDC(ctx->target_dc);
      if (mem) {
        HBITMAP bmp = CreateCompatibleBitmap(ctx->target_dc, ctx->w, ctx->h);
        if (bmp) {
          ctx->old_bmp = SelectObject(mem, bmp);
          ctx->mem_bmp = bmp;
          ctx->draw_dc = mem;
          ctx->double_buffered = 1;
        } else {
          DeleteDC(mem);
        }
      }
    }
  }
#else
  (void)hwnd_ptr;
#endif
  return (void*)ctx;
}

int32_t mylang_gui_paint_width(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->w : 0;
}

int32_t mylang_gui_paint_height(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->h : 0;
}

void* mylang_gui_paint_hdc(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
#ifdef _WIN32
  return ctx ? (void*)ctx->draw_dc : NULL;
#else
  (void)ctx;
  return NULL;
#endif
}

void mylang_gui_paint_fill_rect(void* p, int32_t x, int32_t y, int32_t w,
                                int32_t h, const char* color) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  HBRUSH br = CreateSolidBrush(gui_paint_color(color));
  if (!br) return;
  RECT rc = {x, y, x + w, y + h};
  FillRect(ctx->draw_dc, &rc, br);
  DeleteObject(br);
#else
  (void)x; (void)y; (void)color;
#endif
}

void mylang_gui_paint_draw_rect(void* p, int32_t x, int32_t y, int32_t w,
                                int32_t h, const char* color,
                                int32_t thickness) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (thickness < 1) thickness = 1;
  HPEN pen = CreatePen(PS_SOLID, thickness, gui_paint_color(color));
  if (!pen) return;
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  HGDIOBJ old_br = SelectObject(ctx->draw_dc, GetStockObject(NULL_BRUSH));
  Rectangle(ctx->draw_dc, x, y, x + w, y + h);
  SelectObject(ctx->draw_dc, old_br);
  SelectObject(ctx->draw_dc, old_pen);
  DeleteObject(pen);
#else
  (void)x; (void)y; (void)color; (void)thickness;
#endif
}

void mylang_gui_paint_fill_round_rect(void* p, int32_t x, int32_t y, int32_t w,
                                      int32_t h, int32_t radius,
                                      const char* color) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (radius < 0) radius = 0;
  COLORREF cr = gui_paint_color(color);
  HBRUSH br = CreateSolidBrush(cr);
  HPEN pen = CreatePen(PS_SOLID, 1, cr);
  HGDIOBJ old_br = SelectObject(ctx->draw_dc, br);
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  RoundRect(ctx->draw_dc, x, y, x + w, y + h, radius * 2, radius * 2);
  SelectObject(ctx->draw_dc, old_pen);
  SelectObject(ctx->draw_dc, old_br);
  DeleteObject(pen);
  DeleteObject(br);
#else
  (void)x; (void)y; (void)radius; (void)color;
#endif
}

void mylang_gui_paint_draw_line(void* p, int32_t x1, int32_t y1, int32_t x2,
                                int32_t y2, const char* color,
                                int32_t thickness) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (thickness < 1) thickness = 1;
  HPEN pen = CreatePen(PS_SOLID, thickness, gui_paint_color(color));
  if (!pen) return;
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  MoveToEx(ctx->draw_dc, x1, y1, NULL);
  LineTo(ctx->draw_dc, x2, y2);
  SelectObject(ctx->draw_dc, old_pen);
  DeleteObject(pen);
#else
  (void)x1; (void)y1; (void)x2; (void)y2; (void)color; (void)thickness;
#endif
}

void mylang_gui_paint_draw_text(void* p, const char* text, int32_t x, int32_t y,
                                int32_t w, int32_t h, const char* color,
                                const char* align, int32_t font_size,
                                int32_t bold) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || !text) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  wchar_t* wtext = gui_custom_utf8_to_wide(text);
  if (!wtext) return;
  HFONT custom_font = NULL;
  HGDIOBJ old_font = NULL;
  if (font_size > 0 || bold) {
    int sz = font_size > 0 ? font_size : 14;
    custom_font = CreateFontW(-sz, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL,
                              FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                              L"Segoe UI");
    if (custom_font) old_font = SelectObject(ctx->draw_dc, custom_font);
  } else {
    old_font = SelectObject(ctx->draw_dc, GetStockObject(DEFAULT_GUI_FONT));
  }
  UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
  if (align && strcmp(align, "center") == 0) fmt |= DT_CENTER;
  else if (align && strcmp(align, "right") == 0) fmt |= DT_RIGHT;
  else fmt |= DT_LEFT;
  SetBkMode(ctx->draw_dc, TRANSPARENT);
  SetTextColor(ctx->draw_dc, gui_paint_color(color));
  RECT rc = {x, y, x + w, y + h};
  DrawTextW(ctx->draw_dc, wtext, -1, &rc, fmt);
  if (old_font) SelectObject(ctx->draw_dc, old_font);
  if (custom_font) DeleteObject(custom_font);
  free(wtext);
#else
  (void)x; (void)y; (void)w; (void)h; (void)color; (void)align;
  (void)font_size; (void)bold;
#endif
}

void mylang_gui_paint_end(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (ctx->double_buffered && ctx->target_dc && ctx->draw_dc) {
    BitBlt(ctx->target_dc, 0, 0, ctx->w, ctx->h, ctx->draw_dc, 0, 0, SRCCOPY);
    SelectObject(ctx->draw_dc, ctx->old_bmp);
    DeleteObject(ctx->mem_bmp);
    DeleteDC(ctx->draw_dc);
  }
  if (ctx->hwnd) {
    EndPaint(ctx->hwnd, &ctx->ps);
  }
#endif
  free(ctx);
}
