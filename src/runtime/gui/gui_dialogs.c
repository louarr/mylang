/* Modal dialogs (alert/confirm/file pickers) and UTF-16/headless clipboard. */

void mylang_gui_window_alert(void* wp, const char* title, const char* message) {
  if (!title) title = "mylang";
  if (!message) message = "";
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return;
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wt = gui_utf8_to_wide(title);
  wchar_t* wm = gui_utf8_to_wide(message);
  MessageBoxW(owner, wm, wt, MB_OK | MB_ICONINFORMATION);
  mylang_free(wt);
  mylang_free(wm);
#else
  (void)win;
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
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return 0;
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wt = gui_utf8_to_wide(title);
  wchar_t* wm = gui_utf8_to_wide(message);
  int res = MessageBoxW(owner, wm, wt, MB_YESNO | MB_ICONQUESTION) == IDYES ? 1
                                                                            : 0;
  mylang_free(wt);
  mylang_free(wm);
  return res;
#else
  (void)win;
  fprintf(stderr, "[confirm:%s] %s\n", title, message);
  return 0;
#endif
}

int32_t mylang_gui_confirm(const char* title, const char* message) {
  return mylang_gui_window_confirm(NULL, title, message);
}

#ifdef _WIN32
static HHOOK g_gui_confirm_save_hook = NULL;
static LRESULT CALLBACK gui_confirm_save_cbt_proc(int code, WPARAM wp,
                                                  LPARAM lp) {
  if (code == HCBT_ACTIVATE) {
    HWND dlg = (HWND)wp;
    SetDlgItemTextW(dlg, IDYES, L"Save");
    SetDlgItemTextW(dlg, IDNO, L"Don't Save");
    SetDlgItemTextW(dlg, IDCANCEL, L"Cancel");
    if (g_gui_confirm_save_hook) {
      UnhookWindowsHookEx(g_gui_confirm_save_hook);
      g_gui_confirm_save_hook = NULL;
    }
  }
  return CallNextHookEx(g_gui_confirm_save_hook, code, wp, lp);
}
#endif

/* Returns 1 for Save, 0 for Don't Save, -1 for Cancel. */
int32_t mylang_gui_window_confirm_save(void* wp, const char* title,
                                       const char* message) {
  if (!title) title = "Unsaved Changes";
  if (!message) message = "Do you want to save your changes?";
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return -1;
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wt = gui_utf8_to_wide(title);
  wchar_t* wm = gui_utf8_to_wide(message);
  g_gui_confirm_save_hook = SetWindowsHookExW(
      WH_CBT, gui_confirm_save_cbt_proc, NULL, GetCurrentThreadId());
  int res = MessageBoxW(owner, wm, wt, MB_YESNOCANCEL | MB_ICONWARNING);
  if (g_gui_confirm_save_hook) {
    UnhookWindowsHookEx(g_gui_confirm_save_hook);
    g_gui_confirm_save_hook = NULL;
  }
  mylang_free(wt);
  mylang_free(wm);
  if (res == IDYES) return 1;
  if (res == IDNO) return 0;
  return -1;
#else
  (void)win;
  fprintf(stderr, "[confirm_save:%s] %s\n", title, message);
  return -1;
#endif
}

int32_t mylang_gui_confirm_save(const char* title, const char* message) {
  return mylang_gui_window_confirm_save(NULL, title, message);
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
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return gui_strdup("");
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  return gui_file_dialog(owner, 0, title, filter_desc, filter_pat);
#else
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}

char* mylang_gui_window_save_file(void* wp, const char* title,
                                  const char* filter_desc,
                                  const char* filter_pat) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return gui_strdup("");
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  return gui_file_dialog(owner, 1, title, filter_desc, filter_pat);
#else
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}

/* Multi-file picker + Folder picker + Modal Text Prompt */
static char** g_gui_open_files = NULL;
static int32_t g_gui_open_files_len = 0;

static void gui_clear_open_files(void) {
  for (int32_t i = 0; i < g_gui_open_files_len; ++i) {
    mylang_free(g_gui_open_files[i]);
  }
  mylang_free(g_gui_open_files);
  g_gui_open_files = NULL;
  g_gui_open_files_len = 0;
}

static void gui_push_open_file(const char* path) {
  char** nf = (char**)mylang_realloc(
      g_gui_open_files, (size_t)(g_gui_open_files_len + 1) * sizeof(char*));
  if (!nf) exit(1);
  g_gui_open_files = nf;
  g_gui_open_files[g_gui_open_files_len++] = gui_strdup(path ? path : "");
}

int32_t mylang_gui_window_open_files(void* wp, const char* title,
                                     const char* filter_desc,
                                     const char* filter_pat) {
  gui_clear_open_files();
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return 0;
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  const size_t kBufChars = 32768;
  wchar_t* buf = (wchar_t*)mylang_calloc(kBufChars, sizeof(wchar_t));
  if (!buf) exit(1);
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
  ofn.nMaxFile = (DWORD)kBufChars;
  ofn.lpstrTitle = wtitle;
  ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST |
              OFN_ALLOWMULTISELECT;
  if (GetOpenFileNameW(&ofn)) {
    const wchar_t* p = buf;
    size_t dlen = wcslen(p);
    if (dlen > 0) {
      const wchar_t* next = p + dlen + 1;
      if (*next == L'\0') {
        char* single = gui_wide_to_utf8(p);
        gui_push_open_file(single);
        mylang_free(single);
      } else {
        char* dir = gui_wide_to_utf8(p);
        size_t dir_len = strlen(dir);
        while (*next != L'\0') {
          char* fname = gui_wide_to_utf8(next);
          size_t flen = strlen(fname);
          int has_sep = (dir_len > 0 && (dir[dir_len - 1] == '\\' ||
                                         dir[dir_len - 1] == '/'));
          char* full =
              (char*)mylang_alloc(dir_len + (has_sep ? 0 : 1) + flen + 1);
          if (!full) exit(1);
          memcpy(full, dir, dir_len);
          size_t pos = dir_len;
          if (!has_sep) full[pos++] = '\\';
          memcpy(full + pos, fname, flen);
          full[pos + flen] = '\0';
          gui_push_open_file(full);
          mylang_free(full);
          mylang_free(fname);
          next += wcslen(next) + 1;
        }
        mylang_free(dir);
      }
    }
  }
  if (wtitle) mylang_free(wtitle);
  mylang_free(buf);
  return g_gui_open_files_len;
#else
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return 0;
#endif
}

int32_t mylang_gui_open_files(const char* title, const char* filter_desc,
                              const char* filter_pat) {
  return mylang_gui_window_open_files(NULL, title, filter_desc, filter_pat);
}

char* mylang_gui_open_files_get(int32_t idx) {
  if (idx < 0 || idx >= g_gui_open_files_len) return gui_strdup("");
  return gui_strdup(g_gui_open_files[idx]);
}

char* mylang_gui_window_open_folder(void* wp, const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return gui_strdup("");
#ifdef _WIN32
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  wchar_t* wtitle =
      gui_utf8_to_wide((title && title[0]) ? title : "Select Folder");

  /* Modern Windows Vista+ Explorer-style folder picker via IFileOpenDialog (FOS_PICKFOLDERS). */
  typedef struct {
    unsigned long Data1;
    unsigned short Data2;
    unsigned short Data3;
    unsigned char Data4[8];
  } MylangGuid;

  typedef struct MylangIShellItem MylangIShellItem;
  typedef struct {
    HRESULT(STDMETHODCALLTYPE* QueryInterface)(MylangIShellItem*, const MylangGuid*, void**);
    ULONG(STDMETHODCALLTYPE* AddRef)(MylangIShellItem*);
    ULONG(STDMETHODCALLTYPE* Release)(MylangIShellItem*);
    HRESULT(STDMETHODCALLTYPE* BindToHandler)(MylangIShellItem*, void*, const MylangGuid*, const MylangGuid*, void**);
    HRESULT(STDMETHODCALLTYPE* GetParent)(MylangIShellItem*, MylangIShellItem**);
    HRESULT(STDMETHODCALLTYPE* GetDisplayName)(MylangIShellItem*, DWORD, LPWSTR*);
  } MylangIShellItemVtbl;
  struct MylangIShellItem {
    const MylangIShellItemVtbl* lpVtbl;
  };

  typedef struct MylangIFileOpenDialog MylangIFileOpenDialog;
  typedef struct {
    HRESULT(STDMETHODCALLTYPE* QueryInterface)(MylangIFileOpenDialog*, const MylangGuid*, void**);
    ULONG(STDMETHODCALLTYPE* AddRef)(MylangIFileOpenDialog*);
    ULONG(STDMETHODCALLTYPE* Release)(MylangIFileOpenDialog*);
    HRESULT(STDMETHODCALLTYPE* Show)(MylangIFileOpenDialog*, HWND);
    void* SetFileTypes;
    void* SetFileTypeIndex;
    void* GetFileTypeIndex;
    void* Advise;
    void* Unadvise;
    HRESULT(STDMETHODCALLTYPE* SetOptions)(MylangIFileOpenDialog*, DWORD);
    HRESULT(STDMETHODCALLTYPE* GetOptions)(MylangIFileOpenDialog*, DWORD*);
    void* SetDefaultFolder;
    void* SetFolder;
    void* GetFolder;
    void* GetCurrentSelection;
    void* SetFileName;
    void* GetFileName;
    HRESULT(STDMETHODCALLTYPE* SetTitle)(MylangIFileOpenDialog*, LPCWSTR);
    void* SetOkButtonLabel;
    void* SetFileNameLabel;
    HRESULT(STDMETHODCALLTYPE* GetResult)(MylangIFileOpenDialog*, MylangIShellItem**);
  } MylangIFileOpenDialogVtbl;
  struct MylangIFileOpenDialog {
    const MylangIFileOpenDialogVtbl* lpVtbl;
  };

  typedef HRESULT(WINAPI * PfnCoInitializeEx)(void*, DWORD);
  typedef void(WINAPI * PfnCoUninitialize)(void);
  typedef HRESULT(WINAPI * PfnCoCreateInstance)(const MylangGuid*, void*, DWORD, const MylangGuid*, void**);
  typedef void(WINAPI * PfnCoTaskMemFree)(void*);

  static int com_loaded = 0;
  static PfnCoInitializeEx pCoInit = NULL;
  static PfnCoUninitialize pCoUninit = NULL;
  static PfnCoCreateInstance pCoCreate = NULL;
  static PfnCoTaskMemFree pCoFree = NULL;
  if (!com_loaded) {
    com_loaded = 1;
    HMODULE ole = LoadLibraryA("ole32.dll");
    if (ole) {
      FARPROC f1 = GetProcAddress(ole, "CoInitializeEx");
      FARPROC f2 = GetProcAddress(ole, "CoUninitialize");
      FARPROC f3 = GetProcAddress(ole, "CoCreateInstance");
      FARPROC f4 = GetProcAddress(ole, "CoTaskMemFree");
      if (f1) memcpy(&pCoInit, &f1, sizeof(f1));
      if (f2) memcpy(&pCoUninit, &f2, sizeof(f2));
      if (f3) memcpy(&pCoCreate, &f3, sizeof(f3));
      if (f4) memcpy(&pCoFree, &f4, sizeof(f4));
    }
  }

  if (pCoInit && pCoCreate && pCoFree) {
    /* CLSID_FileOpenDialog = {DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7} */
    static const MylangGuid kClsidFileOpenDialog = {
        0xDC1C5A9Cu, 0xE88Au, 0x4DDEu, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
    /* IID_IFileOpenDialog = {D57C7288-D4AD-4768-BE02-9D969532D960} */
    static const MylangGuid kIidFileOpenDialog = {
        0xD57C7288u, 0xD4ADu, 0x4768u, {0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60}};

    HRESULT hr_init = pCoInit(NULL, 0x2u | 0x4u); /* COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE */
    int did_init = (hr_init == S_OK || hr_init == S_FALSE);
    if (did_init || hr_init == (HRESULT)0x80010106L /* RPC_E_CHANGED_MODE */) {
      MylangIFileOpenDialog* pfd = NULL;
      HRESULT hr = pCoCreate(&kClsidFileOpenDialog, NULL, 0x1u /* CLSCTX_INPROC_SERVER */,
                             &kIidFileOpenDialog, (void**)&pfd);
      if (SUCCEEDED(hr) && pfd) {
        DWORD opts = 0;
        if (SUCCEEDED(pfd->lpVtbl->GetOptions(pfd, &opts))) {
          /* FOS_NOCHANGEDIR | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST */
          pfd->lpVtbl->SetOptions(pfd, opts | 0x00000008u | 0x00000020u | 0x00000040u | 0x00000800u);
        }
        pfd->lpVtbl->SetTitle(pfd, wtitle);
        char* out = gui_strdup("");
        HRESULT hr_show = pfd->lpVtbl->Show(pfd, owner);
        if (SUCCEEDED(hr_show)) {
          MylangIShellItem* psi = NULL;
          if (SUCCEEDED(pfd->lpVtbl->GetResult(pfd, &psi)) && psi) {
            LPWSTR wpath = NULL;
            if (SUCCEEDED(psi->lpVtbl->GetDisplayName(psi, 0x80058000u /* SIGDN_FILESYSPATH */, &wpath)) &&
                wpath) {
              mylang_free(out);
              out = gui_wide_to_utf8(wpath);
              pCoFree(wpath);
            }
            psi->lpVtbl->Release(psi);
          }
        }
        pfd->lpVtbl->Release(pfd);
        if (did_init && pCoUninit) pCoUninit();
        mylang_free(wtitle);
        return out;
      }
      if (did_init && pCoUninit) pCoUninit();
    }
  }

  /* Fallback to legacy SHBrowseForFolderW if COM dialog is unavailable. */
  typedef struct {
    HWND hwndOwner;
    void* pidlRoot;
    wchar_t* pszDisplayName;
    const wchar_t* lpszTitle;
    UINT ulFlags;
    void* lpfn;
    LPARAM lParam;
    int iImage;
  } MylangBrowseInfoW;
  typedef void*(WINAPI * PfnSHBrowseForFolderW)(MylangBrowseInfoW*);
  typedef BOOL(WINAPI * PfnSHGetPathFromIDListW)(void*, wchar_t*);
  static int sh_loaded = 0;
  static PfnSHBrowseForFolderW pBrowse = NULL;
  static PfnSHGetPathFromIDListW pGetPath = NULL;
  if (!sh_loaded) {
    sh_loaded = 1;
    HMODULE sh = LoadLibraryA("shell32.dll");
    if (sh) {
      FARPROC f1 = GetProcAddress(sh, "SHBrowseForFolderW");
      FARPROC f2 = GetProcAddress(sh, "SHGetPathFromIDListW");
      if (f1) memcpy(&pBrowse, &f1, sizeof(f1));
      if (f2) memcpy(&pGetPath, &f2, sizeof(f2));
    }
  }
  if (!pBrowse || !pGetPath) {
    mylang_free(wtitle);
    return gui_strdup("");
  }
  wchar_t disp[MAX_PATH];
  disp[0] = L'\0';
  MylangBrowseInfoW bi;
  memset(&bi, 0, sizeof(bi));
  bi.hwndOwner = owner;
  bi.pszDisplayName = disp;
  bi.lpszTitle = wtitle;
  bi.ulFlags = 0x00000001u | 0x00000040u;
  void* pidl = pBrowse(&bi);
  mylang_free(wtitle);
  if (!pidl) return gui_strdup("");
  wchar_t path_w[4096];
  path_w[0] = L'\0';
  char* out = gui_strdup("");
  if (pGetPath(pidl, path_w)) {
    mylang_free(out);
    out = gui_wide_to_utf8(path_w);
  }
  if (pCoFree) pCoFree(pidl);
  return out;
#else
  (void)title;
  return gui_strdup("");
#endif
}

char* mylang_gui_open_folder(const char* title) {
  return mylang_gui_window_open_folder(NULL, title);
}

#ifdef _WIN32
typedef struct {
  int done;
  int accepted;
  HWND edit_hwnd;
  char* result;
} GuiPromptState;

static LRESULT CALLBACK mylang_gui_prompt_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  GuiPromptState* st =
      (GuiPromptState*)(intptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  if (msg == WM_COMMAND && st) {
    int id = LOWORD(wp);
    if (id == IDOK) {
      int len = GetWindowTextLengthW(st->edit_hwnd);
      wchar_t* wbuf = (wchar_t*)mylang_alloc((size_t)(len + 1) * sizeof(wchar_t));
      if (!wbuf) exit(1);
      GetWindowTextW(st->edit_hwnd, wbuf, len + 1);
      mylang_free(st->result);
      st->result = gui_wide_to_utf8(wbuf);
      mylang_free(wbuf);
      st->accepted = 1;
      st->done = 1;
      return 0;
    }
    if (id == IDCANCEL) {
      st->accepted = 0;
      st->done = 1;
      return 0;
    }
  }
  if (msg == WM_CLOSE && st) {
    st->accepted = 0;
    st->done = 1;
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}
#endif

char* mylang_gui_window_prompt(void* wp, const char* title, const char* message,
                               const char* initial, int32_t password) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (win && !win->visible) return gui_strdup("");
#ifdef _WIN32
  static int prompt_cls_reg = 0;
  HINSTANCE hinst = GetModuleHandleW(NULL);
  if (!prompt_cls_reg) {
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = mylang_gui_prompt_wndproc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"MylangGuiPromptClass";
    RegisterClassW(&wc);
    prompt_cls_reg = 1;
  }
  HWND owner = (win && win->hwnd) ? win->hwnd : NULL;
  UINT dpi = (win && win->dpi >= 48) ? win->dpi : gui_system_dpi();
  int sc_w = MulDiv(360, (int)dpi, 96);
  int sc_h = MulDiv(134, (int)dpi, 96);
  DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_POPUP;
  DWORD ex_style = WS_EX_DLGMODALFRAME;
  RECT wr = {0, 0, sc_w, sc_h};
  AdjustWindowRectEx(&wr, style, FALSE, ex_style);
  int fw = wr.right - wr.left;
  int fh = wr.bottom - wr.top;
  int px = (GetSystemMetrics(SM_CXSCREEN) - fw) / 2;
  int py = (GetSystemMetrics(SM_CYSCREEN) - fh) / 2;
  if (owner) {
    RECT orc;
    if (GetWindowRect(owner, &orc)) {
      px = orc.left + ((orc.right - orc.left) - fw) / 2;
      py = orc.top + ((orc.bottom - orc.top) - fh) / 2;
    }
  }
  wchar_t* wt = gui_utf8_to_wide((title && title[0]) ? title : "Input");
  HWND dlg = CreateWindowExW(ex_style, L"MylangGuiPromptClass", wt, style, px,
                             py, fw, fh, owner, NULL, hinst, NULL);
  mylang_free(wt);
  if (!dlg) return gui_strdup("");

  int owned_font = 0;
  HFONT hf = gui_create_font_for_dpi(dpi, &owned_font);
  int pad = MulDiv(14, (int)dpi, 96);
  wchar_t* wm = gui_utf8_to_wide(message ? message : "");
  HWND hlbl = CreateWindowExW(0, L"STATIC", wm, WS_CHILD | WS_VISIBLE, pad, pad,
                              sc_w - pad * 2, MulDiv(22, (int)dpi, 96), dlg,
                              NULL, hinst, NULL);
  mylang_free(wm);
  wchar_t* wi = gui_utf8_to_wide(initial ? initial : "");
  DWORD ed_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
  if (password) ed_style |= ES_PASSWORD;
  HWND hedit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wi, ed_style, pad,
                               pad + MulDiv(26, (int)dpi, 96), sc_w - pad * 2,
                               MulDiv(26, (int)dpi, 96), dlg, NULL, hinst,
                               NULL);
  mylang_free(wi);
  int bw = MulDiv(84, (int)dpi, 96);
  int bh = MulDiv(28, (int)dpi, 96);
  int by = sc_h - pad - bh;
  HWND hok = CreateWindowExW(0, L"BUTTON", L"OK",
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                 BS_DEFPUSHBUTTON,
                             sc_w - pad - bw * 2 - MulDiv(8, (int)dpi, 96), by,
                             bw, bh, dlg, (HMENU)(intptr_t)IDOK, hinst, NULL);
  HWND hcan = CreateWindowExW(0, L"BUTTON", L"Cancel",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                  BS_PUSHBUTTON,
                              sc_w - pad - bw, by, bw, bh, dlg,
                              (HMENU)(intptr_t)IDCANCEL, hinst, NULL);
  if (hf) {
    SendMessageW(hlbl, WM_SETFONT, (WPARAM)hf, FALSE);
    SendMessageW(hedit, WM_SETFONT, (WPARAM)hf, FALSE);
    SendMessageW(hok, WM_SETFONT, (WPARAM)hf, FALSE);
    SendMessageW(hcan, WM_SETFONT, (WPARAM)hf, FALSE);
  }

  GuiPromptState st;
  memset(&st, 0, sizeof(st));
  st.edit_hwnd = hedit;
  st.result = gui_strdup("");
  SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)&st);

  if (owner) EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);
  SetFocus(hedit);
  SendMessageW(hedit, EM_SETSEL, 0, -1);

  MSG m;
  while (!st.done && GetMessageW(&m, NULL, 0, 0) > 0) {
    if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN) {
      SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
      continue;
    }
    if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) {
      SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
      continue;
    }
    if (!IsDialogMessageW(dlg, &m)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  }
  if (owner) {
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
  }
  DestroyWindow(dlg);
  if (hf && owned_font) DeleteObject(hf);
  char* out = st.accepted ? st.result : gui_strdup("");
  if (!st.accepted) mylang_free(st.result);
  return out;
#else
  (void)title;
  (void)message;
  (void)initial;
  (void)password;
  return gui_strdup("");
#endif
}

char* mylang_gui_prompt(const char* title, const char* message,
                        const char* initial, int32_t password) {
  return mylang_gui_window_prompt(NULL, title, message, initial, password);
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
