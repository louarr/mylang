/* Modal dialogs (alert/confirm/file pickers) and UTF-16/headless clipboard. */

void mylang_gui_window_alert(void* wp, const char* title, const char* message) {
  if (!title) title = "mylang";
  if (!message) message = "";
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wt = gui_utf8_to_wide(title);
  wchar_t* wm = gui_utf8_to_wide(message);
  MessageBoxW(owner, wm, wt, MB_OK | MB_ICONINFORMATION);
  mylang_free(wt);
  mylang_free(wm);
#else
  (void)wp;
  fprintf(stderr, "[%s] %s\n", title, message);
#endif
}

void mylang_gui_alert(const char* title, const char* message) {
  mylang_gui_window_alert(NULL, title, message);
}

int32_t mylang_gui_window_confirm(void* wp, const char* title,
                                  const char* message) {
  if (!title) title = "mylang";
  if (!message) message = "";
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wt = gui_utf8_to_wide(title);
  wchar_t* wm = gui_utf8_to_wide(message);
  int res = MessageBoxW(owner, wm, wt, MB_YESNO | MB_ICONQUESTION) == IDYES ? 1
                                                                            : 0;
  mylang_free(wt);
  mylang_free(wm);
  return res;
#else
  (void)wp;
  fprintf(stderr, "[confirm:%s] %s\n", title, message);
  return 0;
#endif
}

int32_t mylang_gui_confirm(const char* title, const char* message) {
  return mylang_gui_window_confirm(NULL, title, message);
}

#ifdef _WIN32
static char* gui_file_dialog(HWND owner, int is_save, const char* title,
                             const char* filter_desc, const char* filter_pat) {
  wchar_t buf[4096];
  buf[0] = L'\0';
  wchar_t filt[512];
  memset(filt, 0, sizeof(filt));
  const char* fd = (filter_desc && filter_desc[0]) ? filter_desc : "All Files";
  const char* fp = (filter_pat && filter_pat[0]) ? filter_pat : "*.*";
  wchar_t* wfd = gui_utf8_to_wide(fd);
  wchar_t* wfp = gui_utf8_to_wide(fp);
  size_t n1 = wcslen(wfd);
  size_t n2 = wcslen(wfp);
  if (n1 + n2 + 3 < sizeof(filt) / sizeof(wchar_t)) {
    memcpy(filt, wfd, n1 * sizeof(wchar_t));
    filt[n1] = L'\0';
    memcpy(filt + n1 + 1, wfp, n2 * sizeof(wchar_t));
    filt[n1 + 1 + n2] = L'\0';
    filt[n1 + 1 + n2 + 1] = L'\0';
  }
  mylang_free(wfd);
  mylang_free(wfp);

  wchar_t* wtitle = (title && title[0]) ? gui_utf8_to_wide(title) : NULL;
  OPENFILENAMEW ofn;
  memset(&ofn, 0, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner;
  ofn.lpstrFilter = filt;
  ofn.lpstrFile = buf;
  ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(wchar_t));
  ofn.lpstrTitle = wtitle;
  ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR |
              (is_save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  BOOL ok = is_save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
  if (wtitle) mylang_free(wtitle);
  return ok ? gui_wide_to_utf8(buf) : gui_strdup("");
}
#endif

char* mylang_gui_window_open_file(void* wp, const char* title,
                                  const char* filter_desc,
                                  const char* filter_pat) {
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  return gui_file_dialog(owner, 0, title, filter_desc, filter_pat);
#else
  (void)wp;
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}

char* mylang_gui_window_save_file(void* wp, const char* title,
                                  const char* filter_desc,
                                  const char* filter_pat) {
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  return gui_file_dialog(owner, 1, title, filter_desc, filter_pat);
#else
  (void)wp;
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}

char* mylang_gui_open_file(const char* title, const char* filter_desc,
                           const char* filter_pat) {
  return mylang_gui_window_open_file(NULL, title, filter_desc, filter_pat);
}

char* mylang_gui_save_file(const char* title, const char* filter_desc,
                           const char* filter_pat) {
  return mylang_gui_window_save_file(NULL, title, filter_desc, filter_pat);
}

/* Native Color & Font Picker dialogs */
static char* g_gui_last_font_family = NULL;
static int32_t g_gui_last_font_size = 0;
static int32_t g_gui_last_font_bold = 0;
static int32_t g_gui_last_font_italic = 0;
#ifdef _WIN32
static COLORREF g_gui_custom_colors[16] = {0};
#endif

char* mylang_gui_window_pick_color(void* wp, const char* initial) {
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return gui_strdup("");
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  uint32_t rgb = 0x0067C0u;
  if (initial && initial[0]) gui_parse_color(initial, &rgb);
  CHOOSECOLORW cc;
  memset(&cc, 0, sizeof(cc));
  cc.lStructSize = sizeof(cc);
  cc.hwndOwner = owner;
  cc.lpCustColors = g_gui_custom_colors;
  cc.rgbResult = RGB((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu);
  cc.Flags = CC_FULLOPEN | CC_RGBINIT;
  if (ChooseColorW(&cc)) {
    char buf[16];
    snprintf(buf, sizeof(buf), "#%02X%02X%02X", (unsigned)GetRValue(cc.rgbResult),
             (unsigned)GetGValue(cc.rgbResult),
             (unsigned)GetBValue(cc.rgbResult));
    return gui_strdup(buf);
  }
  return gui_strdup("");
#else
  (void)wp;
  (void)initial;
  return gui_strdup("");
#endif
}

char* mylang_gui_pick_color(const char* initial) {
  return mylang_gui_window_pick_color(NULL, initial);
}

int32_t mylang_gui_window_pick_font(void* wp, int32_t size, int32_t bold,
                                    int32_t italic) {
  mylang_free(g_gui_last_font_family);
  g_gui_last_font_family = gui_strdup("");
  g_gui_last_font_size = 0;
  g_gui_last_font_bold = 0;
  g_gui_last_font_italic = 0;
#ifdef _WIN32
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return 0;
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  UINT dpi = (win && win->dpi >= 48) ? win->dpi : gui_system_dpi();
  LOGFONTW lf;
  memset(&lf, 0, sizeof(lf));
  int32_t init_pt = size > 0 ? size : 10;
  lf.lfHeight = -MulDiv(init_pt, (int)dpi, 72);
  lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
  lf.lfItalic = italic ? TRUE : FALSE;
  wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
  CHOOSEFONTW cf;
  memset(&cf, 0, sizeof(cf));
  cf.lStructSize = sizeof(cf);
  cf.hwndOwner = owner;
  cf.lpLogFont = &lf;
  cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
  if (ChooseFontW(&cf)) {
    mylang_free(g_gui_last_font_family);
    g_gui_last_font_family = gui_wide_to_utf8(lf.lfFaceName);
    g_gui_last_font_size = cf.iPointSize > 0 ? (int32_t)((cf.iPointSize + 5) / 10)
                                             : init_pt;
    g_gui_last_font_bold = lf.lfWeight >= FW_BOLD ? 1 : 0;
    g_gui_last_font_italic = lf.lfItalic ? 1 : 0;
    return 1;
  }
  return 0;
#else
  (void)wp;
  (void)size;
  (void)bold;
  (void)italic;
  return 0;
#endif
}

int32_t mylang_gui_pick_font(int32_t size, int32_t bold, int32_t italic) {
  return mylang_gui_window_pick_font(NULL, size, bold, italic);
}

char* mylang_gui_last_font_family(void) {
  return gui_strdup(g_gui_last_font_family ? g_gui_last_font_family : "");
}

int32_t mylang_gui_last_font_size(void) { return g_gui_last_font_size; }
int32_t mylang_gui_last_font_bold(void) { return g_gui_last_font_bold; }
int32_t mylang_gui_last_font_italic(void) { return g_gui_last_font_italic; }

#ifndef _WIN32
static char* g_gui_fallback_clip = NULL;
#else
static BOOL gui_open_clipboard_retry(HWND owner) {
  for (int attempt = 0; attempt < 5; ++attempt) {
    if (OpenClipboard(owner)) return TRUE;
    Sleep(5);
  }
  return FALSE;
}

static int32_t gui_win32_clipboard_set(HWND owner, const char* text) {
  wchar_t* wt = gui_utf8_to_wide(text ? text : "");
  size_t wlen = wcslen(wt) + 1;
  if (!gui_open_clipboard_retry(owner)) {
    mylang_free(wt);
    return 0;
  }
  EmptyClipboard();
  HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, wlen * sizeof(wchar_t));
  if (!hmem) {
    CloseClipboard();
    mylang_free(wt);
    return 0;
  }
  void* dst = GlobalLock(hmem);
  if (!dst) {
    GlobalFree(hmem);
    CloseClipboard();
    mylang_free(wt);
    return 0;
  }
  memcpy(dst, wt, wlen * sizeof(wchar_t));
  GlobalUnlock(hmem);
  mylang_free(wt);
  if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
    GlobalFree(hmem);
    CloseClipboard();
    return 0;
  }
  CloseClipboard();
  return 1;
}

static char* gui_win32_clipboard_get(HWND owner) {
  if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return gui_strdup("");
  if (!gui_open_clipboard_retry(owner)) return gui_strdup("");
  HANDLE hdata = GetClipboardData(CF_UNICODETEXT);
  char* out = NULL;
  if (hdata) {
    const wchar_t* ws = (const wchar_t*)GlobalLock(hdata);
    if (ws) {
      out = gui_wide_to_utf8(ws);
      GlobalUnlock(hdata);
    }
  }
  CloseClipboard();
  return out ? out : gui_strdup("");
}

static void gui_win32_clipboard_clear(HWND owner) {
  if (gui_open_clipboard_retry(owner)) {
    EmptyClipboard();
    CloseClipboard();
  }
}
#endif

int32_t mylang_gui_clipboard_set(const char* text) {
#ifdef _WIN32
  return gui_win32_clipboard_set(NULL, text);
#else
  mylang_free(g_gui_fallback_clip);
  g_gui_fallback_clip = gui_strdup(text ? text : "");
  return 1;
#endif
}

char* mylang_gui_clipboard_get(void) {
#ifdef _WIN32
  return gui_win32_clipboard_get(NULL);
#else
  return gui_strdup(g_gui_fallback_clip ? g_gui_fallback_clip : "");
#endif
}

void mylang_gui_clipboard_clear(void) {
#ifdef _WIN32
  gui_win32_clipboard_clear(NULL);
#else
  mylang_free(g_gui_fallback_clip);
  g_gui_fallback_clip = NULL;
#endif
}

int32_t mylang_gui_window_clipboard_set(void* wp, const char* text) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return mylang_gui_clipboard_set(text);
#ifdef _WIN32
  if (win->visible && win->hwnd) {
    return gui_win32_clipboard_set(win->hwnd, text);
  }
#endif
  mylang_free(win->headless_clip);
  win->headless_clip = gui_strdup(text ? text : "");
  return 1;
}

char* mylang_gui_window_clipboard_get(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return mylang_gui_clipboard_get();
#ifdef _WIN32
  if (win->visible && win->hwnd) {
    return gui_win32_clipboard_get(win->hwnd);
  }
#endif
  return gui_strdup(win->headless_clip ? win->headless_clip : "");
}

void mylang_gui_window_clipboard_clear(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) {
    mylang_gui_clipboard_clear();
    return;
  }
#ifdef _WIN32
  if (win->visible && win->hwnd) {
    gui_win32_clipboard_clear(win->hwnd);
    return;
  }
#endif
  mylang_free(win->headless_clip);
  win->headless_clip = NULL;
}
