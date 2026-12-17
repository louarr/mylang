/* Window lifecycle, containers, menus, shortcuts, status bar, and timers. */

void* mylang_gui_window_new(const char* title, int32_t width, int32_t height,
                            int32_t visible, int32_t resizable) {
  MylangGuiWindow* win = (MylangGuiWindow*)mylang_calloc(1, sizeof(*win));
  if (!win) exit(1);
  win->title = gui_strdup(title ? title : "mylang");
  win->status_text = gui_strdup("");
  win->width = width > 0 ? width : 480;
  win->height = height > 0 ? height : 320;
  win->visible = visible ? 1 : 0;
  win->resizable = resizable ? 1 : 0;
  win->next_id = 100;
  win->next_timer_id = 1;
  win->next_row_id = 1;
  win->pad = 16;
  win->gap = 10;
  win->cursor_y = 16;

#ifdef _WIN32
  win->dpi = 96;
  if (win->visible) {
    gui_load_dpi_funcs();
    if (!g_gui_comctl_init) {
      INITCOMMONCONTROLSEX icc;
      icc.dwSize = sizeof(icc);
      icc.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS |
                  ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES |
                  ICC_TAB_CLASSES | ICC_DATE_CLASSES;
      InitCommonControlsEx(&icc);
      g_gui_comctl_init = 1;
    }
    HINSTANCE hinst = GetModuleHandleW(NULL);
    if (!g_gui_class_registered) {
      WNDCLASSW wc;
      memset(&wc, 0, sizeof(wc));
      wc.lpfnWndProc = mylang_gui_wndproc;
      wc.hInstance = hinst;
      wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
      wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
      wc.lpszClassName = L"MylangGuiWindowClass";
      RegisterClassW(&wc);
      WNDCLASSW swc;
      memset(&swc, 0, sizeof(swc));
      swc.lpfnWndProc = mylang_gui_splitter_wndproc;
      swc.hInstance = hinst;
      swc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32644));
      swc.hbrBackground = NULL;
      swc.lpszClassName = L"MylangSplitterBar";
      RegisterClassW(&swc);
      WNDCLASSW scwc;
      memset(&scwc, 0, sizeof(scwc));
      scwc.lpfnWndProc = mylang_gui_scroll_wndproc;
      scwc.hInstance = hinst;
      scwc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
      scwc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
      scwc.lpszClassName = L"MylangScrollPane";
      RegisterClassW(&scwc);
      WNDCLASSW cwc;
      memset(&cwc, 0, sizeof(cwc));
      cwc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
      cwc.lpfnWndProc = mylang_gui_canvas_wndproc;
      cwc.hInstance = hinst;
      cwc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
      cwc.hbrBackground = NULL;
      cwc.lpszClassName = L"MylangCanvas";
      RegisterClassW(&cwc);
      WNDCLASSW hwc;
      memset(&hwc, 0, sizeof(hwc));
      hwc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
      hwc.lpfnWndProc = mylang_gui_html_wndproc;
      hwc.hInstance = hinst;
      hwc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
      hwc.hbrBackground = NULL;
      hwc.lpszClassName = L"MylangHtmlView";
      RegisterClassW(&hwc);
      WNDCLASSW wvwc;
      memset(&wvwc, 0, sizeof(wvwc));
      wvwc.style = CS_HREDRAW | CS_VREDRAW;
      wvwc.lpfnWndProc = mylang_gui_webview_wndproc;
      wvwc.hInstance = hinst;
      wvwc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
      wvwc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
      wvwc.lpszClassName = L"MylangWebViewPanel";
      RegisterClassW(&wvwc);
      g_gui_class_registered = 1;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
                  WS_CLIPCHILDREN;
    if (win->resizable) style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    DWORD ex_style = WS_EX_CONTROLPARENT;

    win->dpi = gui_system_dpi();
    RECT wr = {0, 0, gui_scale(win, win->width), gui_scale(win, win->height)};
    if (g_pfn_adjust_rect_for_dpi) {
      g_pfn_adjust_rect_for_dpi(&wr, style, FALSE, ex_style, win->dpi);
    } else {
      AdjustWindowRectEx(&wr, style, FALSE, ex_style);
    }

    wchar_t* wtitle = gui_utf8_to_wide(win->title);
    win->hwnd = CreateWindowExW(ex_style, L"MylangGuiWindowClass", wtitle,
                                style, CW_USEDEFAULT, CW_USEDEFAULT,
                                wr.right - wr.left, wr.bottom - wr.top, NULL,
                                NULL, hinst, NULL);
    mylang_free(wtitle);

    if (win->hwnd) {
      g_gui_open_windows++;
      SetWindowLongPtrW(win->hwnd, GWLP_USERDATA, (LONG_PTR)win);
      if (g_pfn_get_dpi_for_window) {
        UINT wd = g_pfn_get_dpi_for_window(win->hwnd);
        if (wd >= 48 && wd != win->dpi) {
          win->dpi = wd;
          RECT wr2 = {0, 0, gui_scale(win, win->width),
                      gui_scale(win, win->height)};
          if (g_pfn_adjust_rect_for_dpi) {
            g_pfn_adjust_rect_for_dpi(&wr2, style, FALSE, ex_style, win->dpi);
          } else {
            AdjustWindowRectEx(&wr2, style, FALSE, ex_style);
          }
          SetWindowPos(win->hwnd, NULL, 0, 0, wr2.right - wr2.left,
                       wr2.bottom - wr2.top,
                       SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
      }
      win->font = gui_create_font_for_dpi(win->dpi, &win->font_owned);
    }
  }
#endif
  return win;
}

void mylang_gui_window_show(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->visible) return;
  int first_show = !win->shown;
  win->shown = 1;
#ifdef _WIN32
  if (win->hwnd) {
    if (first_show) gui_relayout_widgets(win);
    if (IsIconic(win->hwnd)) ShowWindow(win->hwnd, SW_RESTORE);
    ShowWindow(win->hwnd, SW_SHOW);
    UpdateWindow(win->hwnd);
    if (!first_show) SetForegroundWindow(win->hwnd);
  }
#endif
}

void mylang_gui_window_hide(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->hwnd) {
    ShowWindow(win->hwnd, SW_HIDE);
  }
#endif
}

static void gui_tray_remove_internal(MylangGuiWindow* win) {
  if (!win) return;
#ifdef _WIN32
  if (win->tray_active && win->hwnd) {
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = win->hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
  }
  if (win->tray_hicon && win->tray_hicon_owned) {
    DestroyIcon(win->tray_hicon);
  }
  win->tray_hicon = NULL;
  win->tray_hicon_owned = 0;
#endif
  win->tray_active = 0;
}

#ifdef _WIN32
static void gui_copy_wide_trunc(wchar_t* dst, size_t dst_cap, const char* utf8) {
  if (!dst || dst_cap == 0) return;
  dst[0] = L'\0';
  if (!utf8 || !*utf8) return;
  wchar_t* w = gui_utf8_to_wide(utf8);
  if (!w) return;
  size_t i = 0;
  while (i + 1 < dst_cap && w[i] != L'\0') {
    dst[i] = w[i];
    i++;
  }
  dst[i] = L'\0';
  mylang_free(w);
}

static HICON gui_tray_load_icon(const char* icon_path, int* out_owned) {
  *out_owned = 0;
  if (icon_path && *icon_path) {
    wchar_t* wp = gui_utf8_to_wide(icon_path);
    if (wp) {
      HICON h = (HICON)LoadImageW(NULL, wp, IMAGE_ICON, 0, 0,
                                  LR_LOADFROMFILE | LR_DEFAULTSIZE);
      mylang_free(wp);
      if (h) {
        *out_owned = 1;
        return h;
      }
    }
  }
  return LoadIconW(NULL, MAKEINTRESOURCEW(32512));
}
#endif

int32_t mylang_gui_tray_create(void* wp, const char* tooltip,
                               const char* icon_path) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (win->tray_active) gui_tray_remove_internal(win);
  mylang_free(win->tray_tooltip);
  win->tray_tooltip = gui_strdup(tooltip ? tooltip : "");
  mylang_free(win->tray_icon_path);
  win->tray_icon_path = gui_strdup(icon_path ? icon_path : "");
#ifdef _WIN32
  if (win->hwnd) {
    int owned = 0;
    HICON hi = gui_tray_load_icon(icon_path, &owned);
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = win->hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = GUI_WM_TRAYICON;
    nid.hIcon = hi;
    gui_copy_wide_trunc(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]),
                        win->tray_tooltip);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) {
      if (hi && owned) DestroyIcon(hi);
      return 0;
    }
    win->tray_hicon = hi;
    win->tray_hicon_owned = owned;
  }
#endif
  win->tray_active = 1;
  return 1;
}

int32_t mylang_gui_tray_set_tooltip(void* wp, const char* tooltip) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->tray_active) return 0;
  mylang_free(win->tray_tooltip);
  win->tray_tooltip = gui_strdup(tooltip ? tooltip : "");
#ifdef _WIN32
  if (win->hwnd) {
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = win->hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;
    gui_copy_wide_trunc(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]),
                        win->tray_tooltip);
    return Shell_NotifyIconW(NIM_MODIFY, &nid) ? 1 : 0;
  }
#endif
  return 1;
}

int32_t mylang_gui_tray_set_icon(void* wp, const char* icon_path) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->tray_active) return 0;
  mylang_free(win->tray_icon_path);
  win->tray_icon_path = gui_strdup(icon_path ? icon_path : "");
#ifdef _WIN32
  if (win->hwnd) {
    int owned = 0;
    HICON hi = gui_tray_load_icon(icon_path, &owned);
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = win->hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON;
    nid.hIcon = hi;
    BOOL ok = Shell_NotifyIconW(NIM_MODIFY, &nid);
    if (!ok) {
      if (hi && owned) DestroyIcon(hi);
      return 0;
    }
    if (win->tray_hicon && win->tray_hicon_owned) DestroyIcon(win->tray_hicon);
    win->tray_hicon = hi;
    win->tray_hicon_owned = owned;
  }
#endif
  return 1;
}

int32_t mylang_gui_tray_notify(void* wp, const char* title, const char* body,
                               int32_t icon_kind) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->tray_active) return 0;
  mylang_free(win->tray_last_notify_title);
  win->tray_last_notify_title = gui_strdup(title ? title : "");
  mylang_free(win->tray_last_notify_body);
  win->tray_last_notify_body = gui_strdup(body ? body : "");
#ifdef _WIN32
  if (win->hwnd) {
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = win->hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    gui_copy_wide_trunc(nid.szInfoTitle,
                        sizeof(nid.szInfoTitle) / sizeof(nid.szInfoTitle[0]),
                        win->tray_last_notify_title);
    gui_copy_wide_trunc(nid.szInfo,
                        sizeof(nid.szInfo) / sizeof(nid.szInfo[0]),
                        win->tray_last_notify_body);
    if (icon_kind == 2)
      nid.dwInfoFlags = NIIF_WARNING;
    else if (icon_kind == 3)
      nid.dwInfoFlags = NIIF_ERROR;
    else if (icon_kind == 0)
      nid.dwInfoFlags = NIIF_NONE;
    else
      nid.dwInfoFlags = NIIF_INFO;
    return Shell_NotifyIconW(NIM_MODIFY, &nid) ? 1 : 0;
  }
#endif
  (void)icon_kind;
  return 1;
}

void mylang_gui_tray_remove(void* wp) {
  gui_tray_remove_internal((MylangGuiWindow*)wp);
}

int32_t mylang_gui_tray_is_active(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return (win && win->tray_active) ? 1 : 0;
}

char* mylang_gui_tray_tooltip(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return gui_strdup((win && win->tray_tooltip) ? win->tray_tooltip : "");
}

int32_t mylang_gui_tray_add_menu_item(void* wp, const char* label) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  int32_t item_id = win->next_id++;
  gui_register_menu_item(win, item_id, label, -1, 0);
  win->tray_menu_count++;
#ifdef _WIN32
  if (win->hwnd) {
    if (!win->tray_hmenu) win->tray_hmenu = CreatePopupMenu();
    if (win->tray_hmenu) {
      wchar_t* wl = gui_utf8_to_wide(label ? label : "");
      AppendMenuW(win->tray_hmenu, MF_STRING, (UINT_PTR)item_id, wl);
      mylang_free(wl);
    }
  }
#endif
  return item_id;
}

void mylang_gui_tray_add_menu_separator(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->tray_menu_count++;
#ifdef _WIN32
  if (win->hwnd) {
    if (!win->tray_hmenu) win->tray_hmenu = CreatePopupMenu();
    if (win->tray_hmenu) {
      AppendMenuW(win->tray_hmenu, MF_SEPARATOR, 0, NULL);
    }
  }
#endif
}

void mylang_gui_tray_clear_menu(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  int32_t out_i = 0;
  for (int32_t i = 0; i < win->mi_len; ++i) {
    if (win->menu_items[i].owner_menu_id == -1) {
      if (win->menu_items[i].label) mylang_free(win->menu_items[i].label);
      continue;
    }
    if (out_i != i) win->menu_items[out_i] = win->menu_items[i];
    out_i++;
  }
  win->mi_len = out_i;
  win->tray_menu_count = 0;
#ifdef _WIN32
  if (win->tray_hmenu) {
    while (GetMenuItemCount(win->tray_hmenu) > 0) {
      DeleteMenu(win->tray_hmenu, 0, MF_BYPOSITION);
    }
  }
#endif
}

void mylang_gui_tray_show_menu(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->hwnd && win->tray_hmenu && win->tray_menu_count > 0) {
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(win->hwnd);
    TrackPopupMenu(win->tray_hmenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x,
                   pt.y, 0, win->hwnd, NULL);
    PostMessageW(win->hwnd, WM_NULL, 0, 0);
  }
#endif
}

void mylang_gui_tray_set_has_rclick_handler(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->has_tray_rclick_handler = enabled ? 1 : 0;
}

void mylang_gui_tray_simulate(void* wp, int32_t ev_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->tray_active) return;
  gui_ev_push_ex(win, ev_id, GUI_EVK_TRAY);
}

void mylang_gui_set_has_close_handler(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->has_close_handler = enabled ? 1 : 0;
}

void mylang_gui_set_has_resize_handler(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->has_resize_handler = enabled ? 1 : 0;
}

void mylang_gui_set_has_drop_handler(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->has_drop_handler = enabled ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd) {
    DragAcceptFiles(win->hwnd, win->has_drop_handler ? TRUE : FALSE);
  }
#endif
}

int32_t mylang_gui_drop_file_count(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->drop_len : 0;
}

char* mylang_gui_drop_file_get(void* wp, int32_t idx) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || idx < 0 || idx >= win->drop_len) return gui_strdup("");
  return gui_strdup(win->drop_files[idx]);
}

void mylang_gui_drop_files_begin(void* wp) {
  gui_clear_drop_files((MylangGuiWindow*)wp);
}

void mylang_gui_drop_files_push(void* wp, const char* path) {
  gui_add_drop_file((MylangGuiWindow*)wp, path);
}

void mylang_gui_drop_files_commit(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  if (win->has_drop_handler && win->drop_len > 0) {
    gui_ev_push_ex(win, GUI_EV_DROP_FILES, GUI_EVK_DROP_FILES);
  }
}

int32_t mylang_gui_window_width(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->width : 0;
}

int32_t mylang_gui_window_height(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->height : 0;
}

void mylang_gui_window_set_size(void* wp, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  if (w > 0) win->width = w;
  if (h > 0) win->height = h;
#ifdef _WIN32
  if (win->hwnd) {
    DWORD style = (DWORD)GetWindowLongPtrW(win->hwnd, GWL_STYLE);
    DWORD ex_style = (DWORD)GetWindowLongPtrW(win->hwnd, GWL_EXSTYLE);
    BOOL has_menu = win->hmenu != NULL ? TRUE : FALSE;
    RECT wr = {0, 0, gui_scale(win, win->width), gui_scale(win, win->height)};
    if (g_pfn_adjust_rect_for_dpi) {
      g_pfn_adjust_rect_for_dpi(&wr, style, has_menu, ex_style, win->dpi);
    } else {
      AdjustWindowRectEx(&wr, style, has_menu, ex_style);
    }
    SetWindowPos(win->hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return;
  }
#endif
  if (win->has_resize_handler) {
    gui_ev_push_ex(win, GUI_EV_RESIZE, GUI_EVK_RESIZE);
  }
}

void mylang_gui_window_set_min_size(void* wp, int32_t min_w, int32_t min_h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->min_width = min_w > 0 ? min_w : 0;
  win->min_height = min_h > 0 ? min_h : 0;
  int32_t clamped = 0;
  if (win->min_width > 0 && win->width < win->min_width) {
    win->width = win->min_width;
    clamped = 1;
  }
  if (win->min_height > 0 && win->height < win->min_height) {
    win->height = win->min_height;
    clamped = 1;
  }
  if (clamped) {
    mylang_gui_window_set_size(wp, win->width, win->height);
  }
}

int32_t mylang_gui_window_x(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
#ifdef _WIN32
  if (win->hwnd) {
    RECT wr;
    if (GetWindowRect(win->hwnd, &wr)) return (int32_t)wr.left;
  }
#endif
  return 0;
}

int32_t mylang_gui_window_y(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
#ifdef _WIN32
  if (win->hwnd) {
    RECT wr;
    if (GetWindowRect(win->hwnd, &wr)) return (int32_t)wr.top;
  }
#endif
  return 0;
}

void mylang_gui_window_set_pos(void* wp, int32_t x, int32_t y) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->hwnd) {
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw > 0 && vh > 0) {
      if (x < vx) x = vx;
      if (y < vy) y = vy;
      if (x > vx + vw - 100) x = vx + vw - 100;
      if (y > vy + vh - 60) y = vy + vh - 60;
    }
    SetWindowPos(win->hwnd, NULL, x, y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
#else
  (void)x;
  (void)y;
#endif
}

void mylang_gui_window_center(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->hwnd) {
    HMONITOR mon = MonitorFromWindow(win->hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    RECT wa = {0, 0, GetSystemMetrics(SM_CXSCREEN),
               GetSystemMetrics(SM_CYSCREEN)};
    if (mon && GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
    RECT wr;
    if (GetWindowRect(win->hwnd, &wr)) {
      int w = wr.right - wr.left;
      int h = wr.bottom - wr.top;
      int x = wa.left + ((wa.right - wa.left) - w) / 2;
      int y = wa.top + ((wa.bottom - wa.top) - h) / 2;
      SetWindowPos(win->hwnd, NULL, x, y, 0, 0,
                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
#endif
}

void mylang_gui_window_maximize(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->win_state = 2;
#ifdef _WIN32
  if (win->hwnd) ShowWindow(win->hwnd, SW_MAXIMIZE);
#endif
}

void mylang_gui_window_minimize(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->win_state = 1;
#ifdef _WIN32
  if (win->hwnd) ShowWindow(win->hwnd, SW_MINIMIZE);
#endif
}

void mylang_gui_window_restore(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->win_state = 0;
#ifdef _WIN32
  if (win->hwnd) ShowWindow(win->hwnd, SW_RESTORE);
#endif
}

int32_t mylang_gui_window_is_maximized(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
#ifdef _WIN32
  if (win->hwnd) return IsZoomed(win->hwnd) ? 1 : 0;
#endif
  return win->win_state == 2 ? 1 : 0;
}

int32_t mylang_gui_window_is_minimized(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
#ifdef _WIN32
  if (win->hwnd) return IsIconic(win->hwnd) ? 1 : 0;
#endif
  return win->win_state == 1 ? 1 : 0;
}

void mylang_gui_window_set_topmost(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->topmost = enabled ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd) {
    SetWindowPos(win->hwnd, win->topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0,
                 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
#endif
}

int32_t mylang_gui_window_is_topmost(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->topmost : 0;
}

static void gui_apply_window_theme(MylangGuiWindow* win) {
  if (!win) return;
#ifdef _WIN32
  if (!win->hwnd) return;
  gui_load_uxtheme();
  const wchar_t* ux_name = win->dark_mode ? L"DarkMode_Explorer" : L"Explorer";
  COLORREF surface_cr =
      RGB((win->theme_surface_rgb >> 16) & 0xFF,
          (win->theme_surface_rgb >> 8) & 0xFF, win->theme_surface_rgb & 0xFF);
  COLORREF text_cr =
      RGB((win->theme_text_rgb >> 16) & 0xFF,
          (win->theme_text_rgb >> 8) & 0xFF, win->theme_text_rgb & 0xFF);
  COLORREF border_cr =
      RGB((win->theme_border_rgb >> 16) & 0xFF,
          (win->theme_border_rgb >> 8) & 0xFF, win->theme_border_rgb & 0xFF);
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (!gw->hwnd) continue;
    if (gw->kind == GUI_W_TREEVIEW) {
      if (g_pfn_set_window_theme) {
        g_pfn_set_window_theme(gw->hwnd, ux_name, NULL);
      }
      if (win->has_theme_colors) {
        SendMessageW(gw->hwnd, TVM_SETBKCOLOR, 0, (LPARAM)surface_cr);
        SendMessageW(gw->hwnd, TVM_SETTEXTCOLOR, 0, (LPARAM)text_cr);
        SendMessageW(gw->hwnd, TVM_SETLINECOLOR, 0, (LPARAM)border_cr);
        SendMessageW(gw->hwnd, TVM_SETITEMHEIGHT, (WPARAM)gui_scale(win, 22), 0);
      }
    } else if (gw->kind == GUI_W_TEXTAREA || gw->kind == GUI_W_LISTBOX ||
               gw->kind == GUI_W_INPUT || gw->kind == GUI_W_BUTTON) {
      if (g_pfn_set_window_theme) {
        g_pfn_set_window_theme(gw->hwnd, ux_name, NULL);
      }
    }
  }
  RedrawWindow(win->hwnd, NULL, NULL,
               RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
#endif
}

void mylang_gui_window_set_dark_mode(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->dark_mode = enabled ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd) {
    typedef HRESULT(WINAPI * PfnDwmSetWindowAttribute)(HWND, DWORD, const void*,
                                                       DWORD);
    static int loaded = 0;
    static PfnDwmSetWindowAttribute pfn = NULL;
    if (!loaded) {
      loaded = 1;
      HMODULE mod = LoadLibraryA("dwmapi.dll");
      if (mod) {
        FARPROC fp = GetProcAddress(mod, "DwmSetWindowAttribute");
        if (fp) memcpy(&pfn, &fp, sizeof(fp));
      }
    }
    if (pfn) {
      BOOL val = win->dark_mode ? TRUE : FALSE;
      /* DWMWA_USE_IMMERSIVE_DARK_MODE = 20 (Win11/Win10 20H1+), fallback 19 */
      if (pfn(win->hwnd, 20, &val, sizeof(val)) != S_OK) {
        (void)pfn(win->hwnd, 19, &val, sizeof(val));
      }
    }
    if (win->has_theme_colors) {
      gui_apply_window_theme(win);
    }
  }
#endif
}

void mylang_gui_window_set_theme_colors(void* wp, const char* bg,
                                        const char* surface, const char* text,
                                        const char* border) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  uint32_t bg_rgb = 0x131822u;
  uint32_t surf_rgb = 0x19202Cu;
  uint32_t txt_rgb = 0xD8E1ECu;
  uint32_t brd_rgb = 0x283244u;
  if (bg && bg[0]) (void)gui_parse_color(bg, &bg_rgb);
  if (surface && surface[0]) (void)gui_parse_color(surface, &surf_rgb);
  if (text && text[0]) (void)gui_parse_color(text, &txt_rgb);
  if (border && border[0]) (void)gui_parse_color(border, &brd_rgb);
  win->theme_bg_rgb = bg_rgb;
  win->theme_surface_rgb = surf_rgb;
  win->theme_text_rgb = txt_rgb;
  win->theme_border_rgb = brd_rgb;
  win->has_theme_colors = 1;
#ifdef _WIN32
  if (win->theme_bg_brush) {
    DeleteObject(win->theme_bg_brush);
    win->theme_bg_brush = NULL;
  }
  if (win->theme_surface_brush) {
    DeleteObject(win->theme_surface_brush);
    win->theme_surface_brush = NULL;
  }
  win->theme_bg_brush = CreateSolidBrush(
      RGB((bg_rgb >> 16) & 0xFF, (bg_rgb >> 8) & 0xFF, bg_rgb & 0xFF));
  win->theme_surface_brush = CreateSolidBrush(
      RGB((surf_rgb >> 16) & 0xFF, (surf_rgb >> 8) & 0xFF, surf_rgb & 0xFF));
  gui_apply_window_theme(win);
#endif
}

void mylang_gui_window_set_flat_borders(void* wp, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->flat_borders = enabled ? 1 : 0;
#ifdef _WIN32
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (!gw->hwnd) continue;
    if (gw->kind == GUI_W_TREEVIEW || gw->kind == GUI_W_TEXTAREA ||
        gw->kind == GUI_W_LISTBOX || gw->kind == GUI_W_INPUT) {
      LONG_PTR ex = GetWindowLongPtrW(gw->hwnd, GWL_EXSTYLE);
      LONG_PTR st = GetWindowLongPtrW(gw->hwnd, GWL_STYLE);
      if (win->flat_borders) {
        ex &= ~(LONG_PTR)WS_EX_CLIENTEDGE;
        if (gw->kind == GUI_W_INPUT) {
          st |= (LONG_PTR)WS_BORDER;
        } else {
          st &= ~(LONG_PTR)WS_BORDER;
        }
      } else {
        ex |= (LONG_PTR)WS_EX_CLIENTEDGE;
        if (gw->kind == GUI_W_INPUT) {
          st &= ~(LONG_PTR)WS_BORDER;
        }
      }
      SetWindowLongPtrW(gw->hwnd, GWL_EXSTYLE, ex);
      SetWindowLongPtrW(gw->hwnd, GWL_STYLE, st);
      SetWindowPos(gw->hwnd, NULL, 0, 0, 0, 0,
                   SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                       SWP_NOACTIVATE);
    }
  }
#endif
}

int32_t mylang_gui_window_is_dark_mode(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->dark_mode : 0;
}

void mylang_gui_set_padding(void* wp, int32_t pad, int32_t gap) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  if (pad >= 0) {
    if (win->w_len == 0 && !win->in_row) win->cursor_y = pad;
    win->pad = pad;
  }
  if (gap >= 0) win->gap = gap;
}

void mylang_gui_begin_row(void* wp, int32_t gap) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->in_row = 1;
  win->current_row_id = win->next_row_id++;
  win->row_x = win->pad;
  win->row_gap = gap >= 0 ? gap : win->gap;
  win->row_max_h = 0;
}

void mylang_gui_end_row(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->in_row) return;
  win->in_row = 0;
  win->current_row_id = 0;
  if (win->row_max_h > 0) {
    win->cursor_y += win->row_max_h + win->gap;
  }
  win->row_max_h = 0;
}

void mylang_gui_end_scroll(void* wp);

void mylang_gui_end_group(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || win->active_group_id == 0) return;
  if (win->in_row) mylang_gui_end_row(wp);
  GuiWidget* grp = gui_find_widget(win, win->active_group_id);
  if (win->active_scroll_id > 0 &&
      (!grp || grp->scroll_owner_id != win->active_scroll_id)) {
    mylang_gui_end_scroll(wp);
    grp = gui_find_widget(win, win->active_group_id);
  }
  if (grp) {
    if (win->group_auto_h) {
      int32_t content_bottom = (win->cursor_y > grp->y + 22)
                                   ? (win->cursor_y - win->gap)
                                   : (grp->y + 22);
      int32_t new_h = (content_bottom - grp->y) + 12;
      if (new_h < 48) new_h = 48;
      grp->h = new_h;
#ifdef _WIN32
      if (grp->hwnd) {
        SetWindowPos(grp->hwnd, NULL, 0, 0, gui_scale(win, grp->w),
                     gui_scale(win, grp->h),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
      }
#endif
    }
    win->cursor_y = grp->y + grp->h + win->gap;
  }
  win->pad = win->group_saved_pad;
  win->active_group_id = 0;
  win->group_auto_h = 0;
}

void mylang_gui_begin_tab(void* wp, int32_t tab_id, int32_t page_idx) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* tw = gui_find_widget(win, tab_id);
  if (!win || !tw || tw->kind != GUI_W_TABS) return;
  if (win->in_row) mylang_gui_end_row(wp);
  if (win->active_scroll_id > 0 && tw->scroll_owner_id != win->active_scroll_id) {
    mylang_gui_end_scroll(wp);
    tw = gui_find_widget(win, tab_id);
    if (!tw) return;
  }
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  if (win->active_tab_id == 0) {
    win->saved_pad = win->pad;
    win->saved_cursor_y = win->cursor_y;
  }
  win->active_tab_id = tw->id;
  win->active_tab_page = page_idx;
  win->pad = tw->x + 12;
  win->cursor_y = tw->y + 32;
}

void mylang_gui_end_tab(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || win->active_tab_id == 0) return;
  if (win->in_row) mylang_gui_end_row(wp);
  GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
  if (win->active_scroll_id > 0 &&
      (!tw || tw->scroll_owner_id != win->active_scroll_id)) {
    mylang_gui_end_scroll(wp);
  }
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  win->pad = win->saved_pad;
  win->cursor_y = win->saved_cursor_y;
  win->active_tab_id = 0;
  win->active_tab_page = 0;
}

void mylang_gui_begin_pane(void* wp, int32_t split_id, int32_t pane_idx) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* sw = gui_find_widget(win, split_id);
  if (!win || !sw || sw->kind != GUI_W_SPLITTER) return;
  if (pane_idx != 0 && pane_idx != 1) return;
  if (win->in_row) mylang_gui_end_row(wp);
  if (win->active_scroll_id > 0 && sw->scroll_owner_id != win->active_scroll_id) {
    mylang_gui_end_scroll(wp);
    sw = gui_find_widget(win, split_id);
    if (!sw) return;
  }
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  if (win->active_tab_id > 0) {
    GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
    if (!tw || tw->scroll_owner_id == sw->scroll_owner_id) {
      mylang_gui_end_tab(wp);
    }
  }
  if (win->active_split_id == 0) {
    win->split_saved_pad = win->pad;
    win->split_saved_cursor_y = win->cursor_y;
  }
  win->active_split_id = sw->id;
  win->active_split_pane = pane_idx;
  if (pane_idx == 0) {
    win->pad = sw->x;
    win->cursor_y = sw->y;
  } else if (sw->split_vertical) {
    win->pad = sw->x + sw->split_init_pos + GUI_SPLIT_BAR + GUI_SPLIT_GAP;
    win->cursor_y = sw->y;
  } else {
    win->pad = sw->x;
    win->cursor_y = sw->y + sw->split_init_pos + GUI_SPLIT_BAR + GUI_SPLIT_GAP;
  }
}

void mylang_gui_end_pane(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || win->active_split_id == 0) return;
  if (win->in_row) mylang_gui_end_row(wp);
  GuiWidget* sw = gui_find_widget(win, win->active_split_id);
  if (win->active_scroll_id > 0 &&
      (!sw || sw->scroll_owner_id != win->active_scroll_id)) {
    mylang_gui_end_scroll(wp);
  }
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  if (win->active_tab_id > 0) {
    GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
    if (!tw || !sw || tw->scroll_owner_id == sw->scroll_owner_id) {
      mylang_gui_end_tab(wp);
    }
  }
  win->pad = win->split_saved_pad;
  win->cursor_y = win->split_saved_cursor_y;
  win->active_split_id = 0;
  win->active_split_pane = 0;
}

void mylang_gui_end_scroll(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || win->active_scroll_id == 0) return;
  if (win->in_row) mylang_gui_end_row(wp);
  if (win->active_group_id > 0) {
    GuiWidget* grp = gui_find_widget(win, win->active_group_id);
    if (grp && grp->scroll_owner_id == win->active_scroll_id) {
      mylang_gui_end_group(wp);
    }
  }
  if (win->active_tab_id > 0) {
    GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
    if (tw && tw->scroll_owner_id == win->active_scroll_id) {
      mylang_gui_end_tab(wp);
    }
  }
  if (win->active_split_id > 0) {
    GuiWidget* sp = gui_find_widget(win, win->active_split_id);
    if (sp && sp->scroll_owner_id == win->active_scroll_id) {
      mylang_gui_end_pane(wp);
    }
  }
  GuiWidget* sw = gui_find_widget(win, win->active_scroll_id);
  win->pad = win->scroll_saved_pad;
  win->cursor_y = win->scroll_saved_cursor_y;
  win->active_scroll_id = 0;
  if (sw) {
    gui_scroll_recompute_content(win, sw);
#ifdef _WIN32
    gui_relayout_scroll_children(win, sw);
#endif
  }
}

/* Menu bar */
int32_t mylang_gui_add_menu(void* wp, const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (win->m_len >= win->m_cap) {
    int32_t ncap = win->m_cap == 0 ? 4 : (win->m_cap * 1618 + 999) / 1000;
    if (ncap <= win->m_cap) ncap = win->m_cap + 2;
    GuiMenu* nm =
        (GuiMenu*)mylang_realloc(win->menus, (size_t)ncap * sizeof(GuiMenu));
    if (!nm) exit(1);
    win->menus = nm;
    win->m_cap = ncap;
  }
  int32_t mid = win->m_len + 1;
  GuiMenu* m = &win->menus[win->m_len++];
  memset(m, 0, sizeof(*m));
  m->id = mid;
  m->title = gui_strdup(title ? title : "Menu");
#ifdef _WIN32
  if (win->hwnd) {
    int first_menu = (win->hmenu == NULL);
    if (first_menu) {
      win->hmenu = CreateMenu();
      SetMenu(win->hwnd, win->hmenu);
    }
    m->hpopup = CreatePopupMenu();
    wchar_t* wt = gui_utf8_to_wide(m->title);
    AppendMenuW(win->hmenu, MF_POPUP, (UINT_PTR)m->hpopup, wt);
    mylang_free(wt);
    DrawMenuBar(win->hwnd);
    if (first_menu && !win->shown) {
      DWORD style = (DWORD)GetWindowLongPtrW(win->hwnd, GWL_STYLE);
      DWORD ex_style = (DWORD)GetWindowLongPtrW(win->hwnd, GWL_EXSTYLE);
      RECT wr = {0, 0, gui_scale(win, win->width), gui_scale(win, win->height)};
      if (g_pfn_adjust_rect_for_dpi) {
        g_pfn_adjust_rect_for_dpi(&wr, style, TRUE, ex_style, win->dpi);
      } else {
        AdjustWindowRectEx(&wr, style, TRUE, ex_style);
      }
      SetWindowPos(win->hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                   SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
#endif
  return mid;
}

int32_t mylang_gui_add_submenu(void* wp, int32_t parent_menu_id,
                               const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || parent_menu_id <= 0 || parent_menu_id > win->m_len) return 0;
  if (win->m_len >= win->m_cap) {
    int32_t ncap = win->m_cap == 0 ? 4 : (win->m_cap * 1618 + 999) / 1000;
    if (ncap <= win->m_cap) ncap = win->m_cap + 2;
    GuiMenu* nm =
        (GuiMenu*)mylang_realloc(win->menus, (size_t)ncap * sizeof(GuiMenu));
    if (!nm) exit(1);
    win->menus = nm;
    win->m_cap = ncap;
  }
  int32_t mid = win->m_len + 1;
  GuiMenu* m = &win->menus[win->m_len++];
  memset(m, 0, sizeof(*m));
  m->id = mid;
  m->title = gui_strdup(title ? title : "Submenu");
#ifdef _WIN32
  GuiMenu* parent = &win->menus[parent_menu_id - 1];
  if (win->hwnd && parent->hpopup) {
    m->hpopup = CreatePopupMenu();
    wchar_t* wt = gui_utf8_to_wide(m->title);
    AppendMenuW(parent->hpopup, MF_POPUP, (UINT_PTR)m->hpopup, wt);
    mylang_free(wt);
    DrawMenuBar(win->hwnd);
  }
#endif
  return mid;
}

void mylang_gui_clear_menu(void* wp, int32_t menu_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || menu_id <= 0 || menu_id > win->m_len) return;
  /* Remove tracked menu_items belonging to this menu_id */
  int32_t out_i = 0;
  for (int32_t i = 0; i < win->mi_len; ++i) {
    if (win->menu_items[i].owner_menu_id == menu_id) {
      if (win->menu_items[i].label) mylang_free(win->menu_items[i].label);
      continue;
    }
    if (out_i != i) win->menu_items[out_i] = win->menu_items[i];
    out_i++;
  }
  win->mi_len = out_i;
#ifdef _WIN32
  GuiMenu* m = &win->menus[menu_id - 1];
  if (win->hwnd && m->hpopup) {
    while (GetMenuItemCount(m->hpopup) > 0) {
      DeleteMenu(m->hpopup, 0, MF_BYPOSITION);
    }
    DrawMenuBar(win->hwnd);
  }
#endif
}

int32_t mylang_gui_add_menu_item(void* wp, int32_t menu_id, const char* label) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || menu_id <= 0 || menu_id > win->m_len) return 0;
  int32_t item_id = win->next_id++;
  gui_register_menu_item(win, item_id, label, menu_id, 0);
#ifdef _WIN32
  GuiMenu* m = &win->menus[menu_id - 1];
  if (win->hwnd && m->hpopup) {
    wchar_t* wl = gui_utf8_to_wide(label ? label : "");
    AppendMenuW(m->hpopup, MF_STRING, (UINT_PTR)item_id, wl);
    mylang_free(wl);
    DrawMenuBar(win->hwnd);
  }
#endif
  return item_id;
}

void mylang_gui_add_menu_separator(void* wp, int32_t menu_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || menu_id <= 0 || menu_id > win->m_len) return;
#ifdef _WIN32
  GuiMenu* m = &win->menus[menu_id - 1];
  if (win->hwnd && m->hpopup) {
    AppendMenuW(m->hpopup, MF_SEPARATOR, 0, NULL);
    DrawMenuBar(win->hwnd);
  }
#endif
}

void mylang_gui_trigger_menu(void* wp, int32_t item_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || item_id < 100) return;
  GuiMenuItem* mi = gui_find_menu_item(win, item_id);
  if (mi && !mi->enabled) return;
  gui_ev_push(win, item_id);
}

void mylang_gui_menu_set_enabled(void* wp, int32_t item_id, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiMenuItem* mi = gui_find_menu_item(win, item_id);
  if (!mi) return;
  mi->enabled = enabled ? 1 : 0;
#ifdef _WIN32
  HMENU hm = gui_item_hmenu(win, mi);
  if (hm) {
    EnableMenuItem(hm, (UINT)item_id,
                   MF_BYCOMMAND | (mi->enabled ? MF_ENABLED
                                               : (MF_DISABLED | MF_GRAYED)));
    if (mi->owner_menu_id > 0 && win->hwnd) DrawMenuBar(win->hwnd);
  }
#endif
}

int32_t mylang_gui_menu_is_enabled(void* wp, int32_t item_id) {
  GuiMenuItem* mi = gui_find_menu_item((MylangGuiWindow*)wp, item_id);
  return mi ? mi->enabled : 0;
}

void mylang_gui_menu_set_checked(void* wp, int32_t item_id, int32_t checked) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiMenuItem* mi = gui_find_menu_item(win, item_id);
  if (!mi) return;
  mi->checked = checked ? 1 : 0;
#ifdef _WIN32
  HMENU hm = gui_item_hmenu(win, mi);
  if (hm) {
    CheckMenuItem(hm, (UINT)item_id,
                  MF_BYCOMMAND | (mi->checked ? MF_CHECKED : MF_UNCHECKED));
    if (mi->owner_menu_id > 0 && win->hwnd) DrawMenuBar(win->hwnd);
  }
#endif
}

int32_t mylang_gui_menu_is_checked(void* wp, int32_t item_id) {
  GuiMenuItem* mi = gui_find_menu_item((MylangGuiWindow*)wp, item_id);
  return mi ? mi->checked : 0;
}

void mylang_gui_menu_set_label(void* wp, int32_t item_id, const char* label) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiMenuItem* mi = gui_find_menu_item(win, item_id);
  if (!mi) return;
  mylang_free(mi->label);
  mi->label = gui_strdup(label ? label : "");
#ifdef _WIN32
  HMENU hm = gui_item_hmenu(win, mi);
  if (hm) {
    wchar_t* wl = gui_utf8_to_wide(mi->label);
    MENUITEMINFOW mii;
    memset(&mii, 0, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_STRING;
    mii.dwTypeData = wl;
    SetMenuItemInfoW(hm, (UINT)item_id, FALSE, &mii);
    mylang_free(wl);
    if (mi->owner_menu_id > 0 && win->hwnd) DrawMenuBar(win->hwnd);
  }
#endif
}

char* mylang_gui_menu_get_label(void* wp, int32_t item_id) {
  GuiMenuItem* mi = gui_find_menu_item((MylangGuiWindow*)wp, item_id);
  return gui_strdup((mi && mi->label) ? mi->label : "");
}

/* Context menus (right-click popups attached to widgets) */
int32_t mylang_gui_add_context_item(void* wp, int32_t widget_id,
                                    const char* label) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, widget_id);
  if (!win || !gw) return 0;
  int32_t item_id = win->next_id++;
  gui_register_menu_item(win, item_id, label, 0, widget_id);
#ifdef _WIN32
  if (win->hwnd) {
    if (gw->kind == GUI_W_LABEL && gw->hwnd) {
      LONG_PTR st = GetWindowLongPtrW(gw->hwnd, GWL_STYLE);
      if (!(st & SS_NOTIFY)) {
        SetWindowLongPtrW(gw->hwnd, GWL_STYLE, st | SS_NOTIFY);
      }
    }
    if (!gw->hctx_menu) gw->hctx_menu = CreatePopupMenu();
    if (gw->hctx_menu) {
      wchar_t* wl = gui_utf8_to_wide(label ? label : "");
      AppendMenuW(gw->hctx_menu, MF_STRING, (UINT_PTR)item_id, wl);
      mylang_free(wl);
    }
  }
#else
  (void)label;
#endif
  return item_id;
}

void mylang_gui_add_context_separator(void* wp, int32_t widget_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, widget_id);
  if (!win || !gw) return;
#ifdef _WIN32
  if (win->hwnd) {
    if (!gw->hctx_menu) gw->hctx_menu = CreatePopupMenu();
    if (gw->hctx_menu) {
      AppendMenuW(gw->hctx_menu, MF_SEPARATOR, 0, NULL);
    }
  }
#endif
}

void mylang_gui_clear_context_menu(void* wp, int32_t widget_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, widget_id);
  if (!win || !gw) return;
  for (int32_t i = 0; i < win->mi_len; ++i) {
    if (win->menu_items[i].owner_widget_id == widget_id) {
      win->menu_items[i].id = 0;
    }
  }
#ifdef _WIN32
  if (gw->hctx_menu) {
    DestroyMenu(gw->hctx_menu);
    gw->hctx_menu = NULL;
  }
#endif
}

/* Keyboard shortcuts / accelerators */
int32_t mylang_gui_bind_shortcut_id(void* wp, int32_t target_id,
                                    const char* combo) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !combo) return 0;
  int32_t mods = 0;
  int32_t vk = 0;
  if (!gui_parse_shortcut(combo, &mods, &vk)) return 0;
  int32_t id = target_id > 0 ? target_id : win->next_id++;
  if (win->sc_len >= win->sc_cap) {
    int32_t ncap = win->sc_cap == 0 ? 8 : (win->sc_cap * 1618 + 999) / 1000;
    if (ncap <= win->sc_cap) ncap = win->sc_cap + 4;
    GuiShortcut* ns = (GuiShortcut*)mylang_realloc(
        win->shortcuts, (size_t)ncap * sizeof(GuiShortcut));
    if (!ns) exit(1);
    win->shortcuts = ns;
    win->sc_cap = ncap;
  }
  GuiShortcut* sc = &win->shortcuts[win->sc_len++];
  sc->id = id;
  sc->mods = mods;
  sc->vk = vk;
  sc->active = 1;
  return id;
}

int32_t mylang_gui_add_shortcut(void* wp, const char* combo) {
  return mylang_gui_bind_shortcut_id(wp, 0, combo);
}

void mylang_gui_remove_shortcut(void* wp, int32_t sc_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || sc_id <= 0) return;
  for (int32_t i = 0; i < win->sc_len; ++i) {
    if (win->shortcuts[i].id == sc_id) {
      win->shortcuts[i].active = 0;
    }
  }
}

void mylang_gui_trigger_shortcut(void* wp, const char* combo) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !combo) return;
  int32_t mods = 0;
  int32_t vk = 0;
  if (!gui_parse_shortcut(combo, &mods, &vk)) return;
  for (int32_t i = 0; i < win->sc_len; ++i) {
    GuiShortcut* sc = &win->shortcuts[i];
    if (sc->active && sc->mods == mods && sc->vk == vk) {
      GuiMenuItem* mi = gui_find_menu_item(win, sc->id);
      if (mi && !mi->enabled) return;
      gui_ev_push(win, sc->id);
      return;
    }
  }
}

/* Status bar */
void mylang_gui_set_status(void* wp, const char* text) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  mylang_free(win->status_text);
  win->status_text = gui_strdup(text ? text : "");
#ifdef _WIN32
  if (win->hwnd) {
    if (!win->status_hwnd) {
      DWORD st = WS_CHILD | WS_VISIBLE;
      if (win->resizable) st |= SBARS_SIZEGRIP;
      win->status_hwnd = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, st, 0, 0, 0,
                                         0, win->hwnd, NULL,
                                         GetModuleHandleW(NULL), NULL);
      if (win->status_hwnd && win->font) {
        SendMessageW(win->status_hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
      }
    }
    if (win->status_hwnd) {
      wchar_t* wt = gui_utf8_to_wide(win->status_text);
      SendMessageW(win->status_hwnd, SB_SETTEXTW, 0, (LPARAM)wt);
      mylang_free(wt);
      if (win->shown) gui_relayout_widgets(win);
    }
  }
#endif
}

char* mylang_gui_get_status(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return gui_strdup((win && win->status_text) ? win->status_text : "");
}

/* Timers */
static int32_t gui_add_timer_ex(void* wp, int32_t ms, int32_t oneshot) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (ms < 1) ms = 1;
  if (win->t_len >= win->t_cap) {
    int32_t ncap = win->t_cap == 0 ? 4 : (win->t_cap * 1618 + 999) / 1000;
    if (ncap <= win->t_cap) ncap = win->t_cap + 2;
    GuiTimer* nt =
        (GuiTimer*)mylang_realloc(win->timers, (size_t)ncap * sizeof(GuiTimer));
    if (!nt) exit(1);
    win->timers = nt;
    win->t_cap = ncap;
  }
  int32_t tid = win->next_timer_id++;
  GuiTimer* tm = &win->timers[win->t_len++];
  tm->id = tid;
  tm->interval_ms = ms;
  tm->active = 1;
  tm->oneshot = oneshot ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd) {
    SetTimer(win->hwnd, (UINT_PTR)tid, (UINT)ms, NULL);
  }
#endif
  return tid;
}

int32_t mylang_gui_set_interval(void* wp, int32_t ms) {
  return gui_add_timer_ex(wp, ms, 0);
}

int32_t mylang_gui_set_timeout(void* wp, int32_t ms) {
  return gui_add_timer_ex(wp, ms, 1);
}

void mylang_gui_clear_interval(void* wp, int32_t tid) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiTimer* tm = gui_find_timer(win, tid);
  if (!tm || !tm->active) return;
  tm->active = 0;
#ifdef _WIN32
  if (win->hwnd) {
    KillTimer(win->hwnd, (UINT_PTR)tid);
  }
#endif
}

void mylang_gui_tick_timer(void* wp, int32_t tid) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiTimer* tm = gui_find_timer(win, tid);
  if (!tm || !tm->active) return;
  if (tm->oneshot) {
    tm->active = 0;
#ifdef _WIN32
    if (win->hwnd) KillTimer(win->hwnd, (UINT_PTR)tid);
#endif
  }
  gui_ev_push_ex(win, tid, GUI_EVK_TIMER);
}

void mylang_gui_window_wake(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (win && win->hwnd) {
    PostMessageW(win->hwnd, WM_NULL, 0, 0);
  }
#else
  (void)win;
#endif
}
