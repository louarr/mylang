/* Win32 DPI, font, and layout engine (included by mylang_gui.c). */

#ifdef _WIN32
typedef UINT(WINAPI* PFN_GetDpiForWindow)(HWND);
typedef BOOL(WINAPI* PFN_AdjustWindowRectExForDpi)(LPRECT, DWORD, BOOL, DWORD,
                                                   UINT);
typedef BOOL(WINAPI* PFN_SystemParametersInfoForDpi)(UINT, UINT, PVOID, UINT,
                                                     UINT);

static int g_gui_dpi_funcs_loaded = 0;
static PFN_GetDpiForWindow g_pfn_get_dpi_for_window = NULL;
static PFN_AdjustWindowRectExForDpi g_pfn_adjust_rect_for_dpi = NULL;
static PFN_SystemParametersInfoForDpi g_pfn_spi_for_dpi = NULL;
typedef HRESULT(WINAPI* PFN_SetWindowTheme)(HWND, LPCWSTR, LPCWSTR);
static int g_gui_uxtheme_loaded = 0;
static PFN_SetWindowTheme g_pfn_set_window_theme = NULL;

static void gui_load_uxtheme(void) {
  if (!g_gui_uxtheme_loaded) {
    g_gui_uxtheme_loaded = 1;
    HMODULE ux = LoadLibraryW(L"uxtheme.dll");
    if (ux) {
      g_pfn_set_window_theme =
          (PFN_SetWindowTheme)(intptr_t)GetProcAddress(ux, "SetWindowTheme");
    }
  }
}

static void gui_apply_explorer_theme(HWND hwnd) {
  if (!hwnd) return;
  gui_load_uxtheme();
  if (g_pfn_set_window_theme) {
    g_pfn_set_window_theme(hwnd, L"Explorer", NULL);
  }
}

static void gui_load_dpi_funcs(void) {
  if (g_gui_dpi_funcs_loaded) return;
  g_gui_dpi_funcs_loaded = 1;
  HMODULE u32 = GetModuleHandleW(L"user32.dll");
  if (!u32) return;
  g_pfn_get_dpi_for_window =
      (PFN_GetDpiForWindow)(intptr_t)GetProcAddress(u32, "GetDpiForWindow");
  g_pfn_adjust_rect_for_dpi =
      (PFN_AdjustWindowRectExForDpi)(intptr_t)GetProcAddress(
          u32, "AdjustWindowRectExForDpi");
  g_pfn_spi_for_dpi = (PFN_SystemParametersInfoForDpi)(intptr_t)GetProcAddress(
      u32, "SystemParametersInfoForDpi");
}

static UINT gui_system_dpi(void) {
  HDC hdc = GetDC(NULL);
  UINT dpi = 96;
  if (hdc) {
    int x = GetDeviceCaps(hdc, LOGPIXELSX);
    if (x >= 48) dpi = (UINT)x;
    ReleaseDC(NULL, hdc);
  }
  return dpi;
}

static int32_t gui_scale(const MylangGuiWindow* win, int32_t px) {
  UINT dpi = (win && win->dpi >= 48) ? win->dpi : 96;
  return (int32_t)MulDiv((int)px, (int)dpi, 96);
}

static int32_t gui_unscale(const MylangGuiWindow* win, int32_t px) {
  UINT dpi = (win && win->dpi >= 48) ? win->dpi : 96;
  return (int32_t)MulDiv((int)px, 96, (int)dpi);
}

static wchar_t* gui_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int wlen = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (wlen <= 0) {
    wchar_t* empty = (wchar_t*)mylang_alloc(sizeof(wchar_t));
    if (!empty) exit(1);
    empty[0] = L'\0';
    return empty;
  }
  wchar_t* out = (wchar_t*)mylang_alloc((size_t)wlen * sizeof(wchar_t));
  if (!out) exit(1);
  MultiByteToWideChar(CP_UTF8, 0, s, -1, out, wlen);
  return out;
}

static char* gui_wide_to_utf8(const wchar_t* ws) {
  if (!ws) return gui_strdup("");
  int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, NULL, 0, NULL, NULL);
  if (len <= 0) return gui_strdup("");
  char* out = (char*)mylang_alloc((size_t)len);
  if (!out) exit(1);
  WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, len, NULL, NULL);
  return out;
}

static HFONT gui_create_font_for_dpi(UINT dpi, int* owned_out) {
  gui_load_dpi_funcs();
  NONCLIENTMETRICSW ncm;
  memset(&ncm, 0, sizeof(ncm));
  ncm.cbSize = sizeof(ncm);
  BOOL ok = FALSE;
  if (g_pfn_spi_for_dpi) {
    ok = g_pfn_spi_for_dpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi);
  } else {
    ok = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    if (ok && dpi != 96) {
      UINT sys = gui_system_dpi();
      if (sys >= 48 && sys != dpi) {
        ncm.lfMessageFont.lfHeight =
            MulDiv(ncm.lfMessageFont.lfHeight, (int)dpi, (int)sys);
      }
    }
  }
  if (ok) {
    HFONT f = CreateFontIndirectW(&ncm.lfMessageFont);
    if (f) {
      if (owned_out) *owned_out = 1;
      return f;
    }
  }
  if (owned_out) *owned_out = 0;
  return (HFONT)GetStockObject(DEFAULT_GUI_FONT);
}

static void gui_layout_flex_row(MylangGuiWindow* win, int32_t start_idx,
                                int32_t left_edge, int32_t right_edge,
                                int32_t* rx, int32_t* rw, uint8_t* row_done) {
  int32_t rid = win->widgets[start_idx].row_id;
  int32_t rgap = win->widgets[start_idx].row_gap;
  int32_t count = 0;
  int32_t stretch_count = 0;
  int32_t fixed_w = 0;
  for (int32_t j = start_idx; j < win->w_len; ++j) {
    if (win->widgets[j].row_id == rid) {
      row_done[j] = 1;
      count++;
      if (win->widgets[j].stretch)
        stretch_count++;
      else
        fixed_w += win->widgets[j].w;
    }
  }
  if (stretch_count > 0 && count > 0) {
    int32_t total_gaps = (count - 1) * rgap;
    int32_t avail_w = (right_edge - left_edge) - fixed_w - total_gaps;
    int32_t flex_w = avail_w / stretch_count;
    int32_t rem = avail_w - flex_w * stretch_count;
    if (flex_w < 40) {
      flex_w = 40;
      rem = 0;
    }
    int32_t cur_x = left_edge;
    int32_t seen_stretch = 0;
    for (int32_t j = start_idx; j < win->w_len; ++j) {
      if (win->widgets[j].row_id != rid) continue;
      rx[j] = cur_x;
      if (win->widgets[j].stretch) {
        seen_stretch++;
        rw[j] = flex_w + (seen_stretch == stretch_count ? rem : 0);
      } else {
        rw[j] = win->widgets[j].w;
      }
      cur_x += rw[j] + rgap;
    }
  }
}

static void gui_layout_scroll_pass(MylangGuiWindow* win, GuiWidget* sw,
                                   int32_t pane_w, int32_t pad, int32_t* rx,
                                   int32_t* ry, int32_t* rw, int32_t* rh,
                                   uint8_t* row_done, int32_t* out_max_b,
                                   int32_t* out_child_count) {
  int32_t right_edge = pane_w - pad;
  int32_t max_b = 0;
  int32_t child_count = 0;
  memset(row_done, 0, (size_t)win->w_len);

  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    rx[i] = gw->x;
    ry[i] = gw->y;
    rw[i] = gw->w;
    rh[i] = gw->h;
    if (gw->scroll_owner_id != sw->id) continue;
    child_count++;
    if (gw->split_owner_id == 0 && gw->tab_owner_id == 0 &&
        gw->group_owner_id == 0 && gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    int32_t b = ry[i] + rh[i];
    if (b > max_b) max_b = b;
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id != sw->id || first->split_owner_id != 0 ||
        first->tab_owner_id != 0 || first->group_owner_id != 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    gui_layout_flex_row(win, i, pad, right_edge, rx, rw, row_done);
  }
  /* Split-pane children inside the scroll pane. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id != sw->id || gw->split_owner_id <= 0 ||
        gw->tab_owner_id > 0 || gw->group_owner_id > 0) {
      continue;
    }
    GuiWidget* sp = gui_find_widget(win, gw->split_owner_id);
    if (!sp) continue;
    int32_t s = (int32_t)(sp - win->widgets);
    int32_t span = sp->split_vertical ? rw[s] : rh[s];
    int32_t eff_pos = gui_clamp_split_pos(sp, sp->value, span);
    int32_t dx = 0, dy = 0, s_right = right_edge;
    if (gw->split_pane == 0) {
      dx = rx[s] - sp->x;
      dy = ry[s] - sp->y;
      if (sp->split_vertical) {
        s_right = rx[s] + eff_pos - GUI_SPLIT_GAP;
      } else {
        s_right = rx[s] + rw[s];
      }
    } else {
      if (sp->split_vertical) {
        dx = (rx[s] - sp->x) + (eff_pos - sp->split_init_pos);
        dy = ry[s] - sp->y;
      } else {
        dx = rx[s] - sp->x;
        dy = (ry[s] - sp->y) + (eff_pos - sp->split_init_pos);
      }
      s_right = rx[s] + rw[s];
    }
    rx[i] = gw->x + dx;
    ry[i] = gw->y + dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = s_right - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id != sw->id || gw->split_owner_id <= 0 ||
        gw->tab_owner_id > 0 || gw->group_owner_id > 0 || !gw->stretch_h) {
      continue;
    }
    GuiWidget* sp = gui_find_widget(win, gw->split_owner_id);
    if (!sp) continue;
    int32_t s = (int32_t)(sp - win->widgets);
    int32_t span = sp->split_vertical ? rw[s] : rh[s];
    int32_t eff_pos = gui_clamp_split_pos(sp, sp->value, span);
    int32_t s_bottom = ry[s] + rh[s];
    if (gw->split_pane == 0 && !sp->split_vertical) {
      s_bottom = ry[s] + eff_pos - GUI_SPLIT_GAP;
    }
    int32_t orig_bottom = gw->y + gw->h;
    int32_t below_max_bottom = orig_bottom;
    for (int32_t j = 0; j < win->w_len; ++j) {
      if (j == i) continue;
      GuiWidget* oj = &win->widgets[j];
      if (oj->scroll_owner_id != sw->id ||
          oj->split_owner_id != gw->split_owner_id ||
          oj->split_pane != gw->split_pane || oj->tab_owner_id > 0 ||
          oj->group_owner_id > 0) {
        continue;
      }
      if (oj->y >= orig_bottom) {
        int32_t ob = oj->y + oj->h;
        if (ob > below_max_bottom) below_max_bottom = ob;
      }
    }
    int32_t below_reserve = below_max_bottom - orig_bottom;
    int32_t new_h = (s_bottom - below_reserve) - ry[i];
    if (new_h < 32) new_h = 32;
    int32_t delta_h = new_h - gw->h;
    rh[i] = new_h;
    if (delta_h != 0 && below_reserve > 0) {
      for (int32_t j = 0; j < win->w_len; ++j) {
        if (j == i) continue;
        GuiWidget* oj = &win->widgets[j];
        if (oj->scroll_owner_id != sw->id ||
            oj->split_owner_id != gw->split_owner_id ||
            oj->split_pane != gw->split_pane || oj->tab_owner_id > 0 ||
            oj->group_owner_id > 0) {
          continue;
        }
        if (oj->y >= orig_bottom) {
          ry[j] += delta_h;
        }
      }
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id != sw->id || first->split_owner_id <= 0 ||
        first->tab_owner_id > 0 || first->group_owner_id > 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    GuiWidget* sp = gui_find_widget(win, first->split_owner_id);
    if (!sp) continue;
    int32_t s = (int32_t)(sp - win->widgets);
    int32_t span = sp->split_vertical ? rw[s] : rh[s];
    int32_t eff_pos = gui_clamp_split_pos(sp, sp->value, span);
    int32_t s_left = rx[s], s_right = rx[s] + rw[s];
    if (sp->split_vertical) {
      if (first->split_pane == 0) {
        s_right = rx[s] + eff_pos - GUI_SPLIT_GAP;
      } else {
        s_left = rx[s] + eff_pos + GUI_SPLIT_BAR + GUI_SPLIT_GAP;
      }
    }
    gui_layout_flex_row(win, i, s_left, s_right, rx, rw, row_done);
  }
  /* Tab-owned children inside the scroll pane. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id != sw->id || gw->tab_owner_id <= 0 ||
        gw->group_owner_id > 0) {
      continue;
    }
    GuiWidget* tw = gui_find_widget(win, gw->tab_owner_id);
    if (!tw) continue;
    int32_t t = (int32_t)(tw - win->widgets);
    rx[i] = gw->x + (rx[t] - tw->x);
    ry[i] = gw->y + (ry[t] - tw->y);
    int32_t t_right = rx[t] + rw[t] - 12;
    int32_t t_bottom = ry[t] + rh[t] - 12;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = t_right - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    if (gw->stretch_h) {
      rh[i] = t_bottom - ry[i];
      if (rh[i] < 32) rh[i] = 32;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id != sw->id || first->tab_owner_id <= 0 ||
        first->group_owner_id > 0 || first->row_id <= 0 || row_done[i]) {
      continue;
    }
    GuiWidget* tw = gui_find_widget(win, first->tab_owner_id);
    if (!tw) continue;
    int32_t t = (int32_t)(tw - win->widgets);
    gui_layout_flex_row(win, i, rx[t] + 12, rx[t] + rw[t] - 12, rx, rw,
                        row_done);
  }
  /* Grouped children inside the scroll pane stretch/flex within their group. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id != sw->id || gw->group_owner_id <= 0) continue;
    GuiWidget* grp = gui_find_widget(win, gw->group_owner_id);
    if (!grp) continue;
    int32_t gi = (int32_t)(grp - win->widgets);
    rx[i] = gw->x + (rx[gi] - grp->x);
    ry[i] = gw->y + (ry[gi] - grp->y);
    int32_t g_right = rx[gi] + rw[gi] - 12;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = g_right - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id != sw->id || first->group_owner_id <= 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    GuiWidget* grp = gui_find_widget(win, first->group_owner_id);
    if (!grp) continue;
    int32_t gi = (int32_t)(grp - win->widgets);
    gui_layout_flex_row(win, i, rx[gi] + 12, rx[gi] + rw[gi] - 12, rx, rw,
                        row_done);
  }
  if (out_max_b) *out_max_b = max_b;
  if (out_child_count) *out_child_count = child_count;
}

static void gui_relayout_scroll_children(MylangGuiWindow* win, GuiWidget* sw) {
  if (!win || !sw || sw->kind != GUI_W_SCROLL || !sw->hwnd) return;
  if (win->w_len <= 0) return;

  int32_t pane_w = sw->w;
  int32_t pane_h = sw->h;
  RECT crc;
  if (GetClientRect(sw->hwnd, &crc)) {
    int32_t cw = gui_unscale(win, crc.right - crc.left);
    int32_t ch = gui_unscale(win, crc.bottom - crc.top);
    if (cw > 0) pane_w = cw;
    if (ch > 0) pane_h = ch;
  }

  int32_t* rx = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* ry = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* rw = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* rh = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  uint8_t* row_done = (uint8_t*)mylang_calloc((size_t)win->w_len, 1);
  if (!rx || !ry || !rw || !rh || !row_done) exit(1);

  int32_t pad = 10;
  int32_t max_b = 0;
  int32_t child_count = 0;
  gui_layout_scroll_pass(win, sw, pane_w, pad, rx, ry, rw, rh, row_done,
                         &max_b, &child_count);

  sw->scroll_content_h = max_b > 0 ? (max_b + pad) : 0;
  int32_t max_scroll = sw->scroll_content_h - pane_h;
  if (max_scroll < 0) max_scroll = 0;
  if (sw->scroll_y < 0) sw->scroll_y = 0;
  if (sw->scroll_y > max_scroll) sw->scroll_y = max_scroll;

  SCROLLINFO si;
  memset(&si, 0, sizeof(si));
  si.cbSize = sizeof(si);
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  si.nMin = 0;
  si.nMax = sw->scroll_content_h > 0 ? (sw->scroll_content_h - 1) : 0;
  si.nPage = pane_h > 0 ? (UINT)pane_h : 1u;
  si.nPos = sw->scroll_y;
  SetScrollInfo(sw->hwnd, SB_VERT, &si, TRUE);

  /* Re-measure client width in case scrollbar visibility changed. */
  if (GetClientRect(sw->hwnd, &crc)) {
    int32_t cw2 = gui_unscale(win, crc.right - crc.left);
    if (cw2 > 0 && cw2 != pane_w) {
      gui_layout_scroll_pass(win, sw, cw2, pad, rx, ry, rw, rh, row_done, NULL,
                             NULL);
    }
  }

  if (child_count > 0) {
    HDWP hdwp = BeginDeferWindowPos(child_count);
    for (int32_t i = 0; i < win->w_len; ++i) {
      GuiWidget* gw = &win->widgets[i];
      if (gw->scroll_owner_id != sw->id || !gw->hwnd) continue;
      int sx, sy, sw_px, sh_px;
      if (gw->kind == GUI_W_SPLITTER) {
        int32_t span = gw->split_vertical ? rw[i] : rh[i];
        gw->split_last_span = span;
        int32_t eff_pos = gui_clamp_split_pos(gw, gw->value, span);
        sx = gui_scale(win, gw->split_vertical ? (rx[i] + eff_pos) : rx[i]);
        sy = gui_scale(win, (gw->split_vertical ? ry[i] : (ry[i] + eff_pos)) -
                                sw->scroll_y);
        sw_px = gui_scale(win, gw->split_vertical ? GUI_SPLIT_BAR : rw[i]);
        sh_px = gui_scale(win, gw->split_vertical ? rh[i] : GUI_SPLIT_BAR);
      } else {
        int32_t win32_h = (gw->kind == GUI_W_SELECT) ? (rh[i] + 180) : rh[i];
        sx = gui_scale(win, rx[i]);
        sy = gui_scale(win, ry[i] - sw->scroll_y);
        sw_px = gui_scale(win, rw[i]);
        sh_px = gui_scale(win, win32_h);
      }
      if (hdwp) {
        hdwp = DeferWindowPos(hdwp, gw->hwnd, NULL, sx, sy, sw_px, sh_px,
                              SWP_NOZORDER | SWP_NOACTIVATE);
      }
      if (!hdwp) {
        MoveWindow(gw->hwnd, sx, sy, sw_px, sh_px, TRUE);
      }
    }
    if (hdwp) EndDeferWindowPos(hdwp);
  }
  InvalidateRect(sw->hwnd, NULL, TRUE);

  mylang_free(rx);
  mylang_free(ry);
  mylang_free(rw);
  mylang_free(rh);
  mylang_free(row_done);
}

static void gui_relayout_widgets(MylangGuiWindow* win) {
  if (!win || !win->hwnd) return;
  if (win->status_hwnd) {
    SendMessageW(win->status_hwnd, WM_SIZE, 0, 0);
  }
  RECT rc;
  int32_t client_w = win->width;
  int32_t client_h = win->height;
  if (GetClientRect(win->hwnd, &rc)) {
    int32_t cw = gui_unscale(win, rc.right - rc.left);
    int32_t ch = gui_unscale(win, rc.bottom - rc.top);
    if (cw > 0) client_w = cw;
    if (ch > 0) client_h = ch;
  }
  int32_t status_h = 0;
  if (win->status_hwnd) {
    RECT src;
    if (GetWindowRect(win->status_hwnd, &src)) {
      status_h = gui_unscale(win, src.bottom - src.top);
    }
  }
  int32_t avail_h = client_h - status_h;
  if (win->w_len <= 0) return;

  int32_t* rx = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* ry = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* rw = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  int32_t* rh = (int32_t*)mylang_alloc((size_t)win->w_len * sizeof(int32_t));
  uint8_t* row_done = (uint8_t*)mylang_calloc((size_t)win->w_len, 1);
  if (!rx || !ry || !rw || !rh || !row_done) exit(1);

  /* Initialize all widget rects to their base layout coordinates. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    rx[i] = gw->x;
    ry[i] = gw->y;
    rw[i] = gw->w;
    rh[i] = gw->h;
  }

  /* Pass 1: top-level widgets (not inside a splitter, tab, or group). */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->split_owner_id > 0 || gw->tab_owner_id > 0 ||
        gw->group_owner_id > 0 || gw->scroll_owner_id > 0 ||
        gw->manual_layout) {
      continue;
    }
    int32_t right_edge = client_w - win->pad;
    int32_t bottom_edge = avail_h - win->pad;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    if (gw->stretch_h) {
      /* Reserve vertical space for any top-level widgets positioned below gw
       * and shift them with gw's height delta so they never get covered. */
      int32_t orig_bottom = gw->y + gw->h;
      int32_t below_max_bottom = orig_bottom;
      for (int32_t j = 0; j < win->w_len; ++j) {
        if (j == i) continue;
        GuiWidget* oj = &win->widgets[j];
        if (oj->split_owner_id > 0 || oj->tab_owner_id > 0 ||
            oj->group_owner_id > 0 || oj->scroll_owner_id > 0) {
          continue;
        }
        if (oj->y >= orig_bottom) {
          int32_t ob = oj->y + oj->h;
          if (ob > below_max_bottom) below_max_bottom = ob;
        }
      }
      int32_t below_reserve = below_max_bottom - orig_bottom;
      int32_t new_h = (bottom_edge - below_reserve) - ry[i];
      if (new_h < 32) new_h = 32;
      int32_t delta_h = new_h - gw->h;
      rh[i] = new_h;
      if (delta_h != 0 && below_reserve > 0) {
        for (int32_t j = 0; j < win->w_len; ++j) {
          if (j == i) continue;
          GuiWidget* oj = &win->widgets[j];
          if (oj->split_owner_id > 0 || oj->tab_owner_id > 0 ||
              oj->group_owner_id > 0 || oj->scroll_owner_id > 0) {
            continue;
          }
          if (oj->y >= orig_bottom) {
            ry[j] += delta_h;
          }
        }
      }
    }
  }

  /* Pass 2: top-level flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->split_owner_id > 0 || first->tab_owner_id > 0 ||
        first->group_owner_id > 0 || first->scroll_owner_id > 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    gui_layout_flex_row(win, i, win->pad, client_w - win->pad, rx, rw,
                        row_done);
  }

  /* Pass 3: split-pane standalone widgets (using final Splitter bounds). */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->split_owner_id <= 0 ||
        gw->tab_owner_id > 0 || gw->group_owner_id > 0) {
      continue;
    }
    int32_t right_edge = client_w - win->pad;
    int32_t dx = 0;
    int32_t dy = 0;
    for (int32_t s = 0; s < win->w_len; ++s) {
      if (win->widgets[s].id == gw->split_owner_id) {
        GuiWidget* sw = &win->widgets[s];
        int32_t span = sw->split_vertical ? rw[s] : rh[s];
        int32_t eff_pos = gui_clamp_split_pos(sw, sw->value, span);
        if (gw->split_pane == 0) {
          dx = rx[s] - sw->x;
          dy = ry[s] - sw->y;
          if (sw->split_vertical) {
            right_edge = rx[s] + eff_pos - GUI_SPLIT_GAP;
          } else {
            right_edge = rx[s] + rw[s];
          }
        } else {
          if (sw->split_vertical) {
            dx = (rx[s] - sw->x) + (eff_pos - sw->split_init_pos);
            dy = ry[s] - sw->y;
          } else {
            dx = rx[s] - sw->x;
            dy = (ry[s] - sw->y) + (eff_pos - sw->split_init_pos);
          }
          right_edge = rx[s] + rw[s];
        }
        break;
      }
    }
    rx[i] = gw->x + dx;
    ry[i] = gw->y + dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->split_owner_id <= 0 ||
        gw->tab_owner_id > 0 || gw->group_owner_id > 0 || !gw->stretch_h) {
      continue;
    }
    int32_t bottom_edge = avail_h - win->pad;
    for (int32_t s = 0; s < win->w_len; ++s) {
      if (win->widgets[s].id == gw->split_owner_id) {
        GuiWidget* sw = &win->widgets[s];
        int32_t span = sw->split_vertical ? rw[s] : rh[s];
        int32_t eff_pos = gui_clamp_split_pos(sw, sw->value, span);
        if (gw->split_pane == 0 && !sw->split_vertical) {
          bottom_edge = ry[s] + eff_pos - GUI_SPLIT_GAP;
        } else {
          bottom_edge = ry[s] + rh[s];
        }
        break;
      }
    }
    /* Reserve vertical space for sibling widgets below gw in the same pane
     * and shift them with gw's height delta so they never get covered. */
    int32_t orig_bottom = gw->y + gw->h;
    int32_t below_max_bottom = orig_bottom;
    for (int32_t j = 0; j < win->w_len; ++j) {
      if (j == i) continue;
      GuiWidget* oj = &win->widgets[j];
      if (oj->scroll_owner_id > 0 || oj->split_owner_id != gw->split_owner_id ||
          oj->split_pane != gw->split_pane || oj->tab_owner_id > 0 ||
          oj->group_owner_id > 0) {
        continue;
      }
      if (oj->y >= orig_bottom) {
        int32_t ob = oj->y + oj->h;
        if (ob > below_max_bottom) below_max_bottom = ob;
      }
    }
    int32_t below_reserve = below_max_bottom - orig_bottom;
    int32_t new_h = (bottom_edge - below_reserve) - ry[i];
    if (new_h < 32) new_h = 32;
    int32_t delta_h = new_h - gw->h;
    rh[i] = new_h;
    if (delta_h != 0 && below_reserve > 0) {
      for (int32_t j = 0; j < win->w_len; ++j) {
        if (j == i) continue;
        GuiWidget* oj = &win->widgets[j];
        if (oj->scroll_owner_id > 0 ||
            oj->split_owner_id != gw->split_owner_id ||
            oj->split_pane != gw->split_pane || oj->tab_owner_id > 0 ||
            oj->group_owner_id > 0) {
          continue;
        }
        if (oj->y >= orig_bottom) {
          ry[j] += delta_h;
        }
      }
    }
  }

  /* Pass 4: split-pane flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id > 0 || first->split_owner_id <= 0 ||
        first->tab_owner_id > 0 || first->group_owner_id > 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    int32_t left_edge = win->pad;
    int32_t right_edge = client_w - win->pad;
    for (int32_t s = 0; s < win->w_len; ++s) {
      if (win->widgets[s].id == first->split_owner_id) {
        GuiWidget* sw = &win->widgets[s];
        int32_t span = sw->split_vertical ? rw[s] : rh[s];
        int32_t eff_pos = gui_clamp_split_pos(sw, sw->value, span);
        if (sw->split_vertical) {
          if (first->split_pane == 0) {
            left_edge = rx[s];
            right_edge = rx[s] + eff_pos - GUI_SPLIT_GAP;
          } else {
            left_edge = rx[s] + eff_pos + GUI_SPLIT_BAR + GUI_SPLIT_GAP;
            right_edge = rx[s] + rw[s];
          }
        } else {
          left_edge = rx[s];
          right_edge = rx[s] + rw[s];
        }
        break;
      }
    }
    gui_layout_flex_row(win, i, left_edge, right_edge, rx, rw, row_done);
  }

  /* Pass 5: tab-owned non-group standalone widgets (using final TabControl bounds). */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->tab_owner_id <= 0 ||
        gw->group_owner_id > 0) {
      continue;
    }
    int32_t right_edge = client_w - win->pad;
    int32_t tab_dx = 0;
    int32_t tab_dy = 0;
    for (int32_t t = 0; t < win->w_len; ++t) {
      if (win->widgets[t].id == gw->tab_owner_id) {
        tab_dx = rx[t] - win->widgets[t].x;
        tab_dy = ry[t] - win->widgets[t].y;
        right_edge = rx[t] + rw[t] - 12;
        break;
      }
    }
    rx[i] = gw->x + tab_dx;
    ry[i] = gw->y + tab_dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->tab_owner_id <= 0 ||
        gw->group_owner_id > 0 || !gw->stretch_h) {
      continue;
    }
    int32_t bottom_edge = avail_h - win->pad;
    for (int32_t t = 0; t < win->w_len; ++t) {
      if (win->widgets[t].id == gw->tab_owner_id) {
        bottom_edge = ry[t] + rh[t] - 12;
        break;
      }
    }
    int32_t orig_bottom = gw->y + gw->h;
    int32_t below_max_bottom = orig_bottom;
    for (int32_t j = 0; j < win->w_len; ++j) {
      if (j == i) continue;
      GuiWidget* oj = &win->widgets[j];
      if (oj->scroll_owner_id > 0 || oj->tab_owner_id != gw->tab_owner_id ||
          oj->tab_page != gw->tab_page || oj->group_owner_id > 0) {
        continue;
      }
      if (oj->y >= orig_bottom) {
        int32_t ob = oj->y + oj->h;
        if (ob > below_max_bottom) below_max_bottom = ob;
      }
    }
    int32_t below_reserve = below_max_bottom - orig_bottom;
    int32_t new_h = (bottom_edge - below_reserve) - ry[i];
    if (new_h < 32) new_h = 32;
    int32_t delta_h = new_h - gw->h;
    rh[i] = new_h;
    if (delta_h != 0 && below_reserve > 0) {
      for (int32_t j = 0; j < win->w_len; ++j) {
        if (j == i) continue;
        GuiWidget* oj = &win->widgets[j];
        if (oj->scroll_owner_id > 0 || oj->tab_owner_id != gw->tab_owner_id ||
            oj->tab_page != gw->tab_page || oj->group_owner_id > 0) {
          continue;
        }
        if (oj->y >= orig_bottom) {
          ry[j] += delta_h;
        }
      }
    }
  }

  /* Pass 6: tab-owned non-group flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id > 0 || first->tab_owner_id <= 0 ||
        first->group_owner_id > 0 || first->row_id <= 0 || row_done[i]) {
      continue;
    }
    int32_t left_edge = win->pad;
    int32_t right_edge = client_w - win->pad;
    for (int32_t t = 0; t < win->w_len; ++t) {
      if (win->widgets[t].id == first->tab_owner_id) {
        left_edge = rx[t] + 12;
        right_edge = rx[t] + rw[t] - 12;
        break;
      }
    }
    gui_layout_flex_row(win, i, left_edge, right_edge, rx, rw, row_done);
  }

  /* Pass 7: group-owned standalone widgets (using final GroupBox bounds). */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->group_owner_id <= 0) continue;
    int32_t right_edge = client_w - win->pad;
    int32_t grp_dx = 0;
    int32_t grp_dy = 0;
    for (int32_t g = 0; g < win->w_len; ++g) {
      if (win->widgets[g].id == gw->group_owner_id) {
        grp_dx = rx[g] - win->widgets[g].x;
        grp_dy = ry[g] - win->widgets[g].y;
        right_edge = rx[g] + rw[g] - 12;
        break;
      }
    }
    rx[i] = gw->x + grp_dx;
    ry[i] = gw->y + grp_dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id > 0 || gw->group_owner_id <= 0 || !gw->stretch_h) {
      continue;
    }
    int32_t bottom_edge = avail_h - win->pad;
    for (int32_t g = 0; g < win->w_len; ++g) {
      if (win->widgets[g].id == gw->group_owner_id) {
        bottom_edge = ry[g] + rh[g] - 12;
        break;
      }
    }
    int32_t orig_bottom = gw->y + gw->h;
    int32_t below_max_bottom = orig_bottom;
    for (int32_t j = 0; j < win->w_len; ++j) {
      if (j == i) continue;
      GuiWidget* oj = &win->widgets[j];
      if (oj->scroll_owner_id > 0 || oj->group_owner_id != gw->group_owner_id) {
        continue;
      }
      if (oj->y >= orig_bottom) {
        int32_t ob = oj->y + oj->h;
        if (ob > below_max_bottom) below_max_bottom = ob;
      }
    }
    int32_t below_reserve = below_max_bottom - orig_bottom;
    int32_t new_h = (bottom_edge - below_reserve) - ry[i];
    if (new_h < 32) new_h = 32;
    int32_t delta_h = new_h - gw->h;
    rh[i] = new_h;
    if (delta_h != 0 && below_reserve > 0) {
      for (int32_t j = 0; j < win->w_len; ++j) {
        if (j == i) continue;
        GuiWidget* oj = &win->widgets[j];
        if (oj->scroll_owner_id > 0 ||
            oj->group_owner_id != gw->group_owner_id) {
          continue;
        }
        if (oj->y >= orig_bottom) {
          ry[j] += delta_h;
        }
      }
    }
  }

  /* Pass 8: group-owned flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id > 0 || first->group_owner_id <= 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    int32_t left_edge = win->pad;
    int32_t right_edge = client_w - win->pad;
    for (int32_t g = 0; g < win->w_len; ++g) {
      if (win->widgets[g].id == first->group_owner_id) {
        left_edge = rx[g] + 12;
        right_edge = rx[g] + rw[g] - 12;
        break;
      }
    }
    gui_layout_flex_row(win, i, left_edge, right_edge, rx, rw, row_done);
  }

  int32_t hwnd_count = 0;
  for (int32_t i = 0; i < win->w_len; ++i) {
    if (win->widgets[i].hwnd && win->widgets[i].scroll_owner_id == 0 &&
        !win->widgets[i].manual_layout)
      hwnd_count++;
  }
  HDWP hdwp = hwnd_count > 0 ? BeginDeferWindowPos(hwnd_count) : NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (!gw->hwnd || gw->scroll_owner_id > 0 || gw->manual_layout) continue;
    int sx, sy, sw, sh;
    if (gw->kind == GUI_W_SPLITTER) {
      int32_t span = gw->split_vertical ? rw[i] : rh[i];
      gw->split_last_span = span;
      int32_t eff_pos = gui_clamp_split_pos(gw, gw->value, span);
      sx = gui_scale(win, gw->split_vertical ? (rx[i] + eff_pos) : rx[i]);
      sy = gui_scale(win, gw->split_vertical ? ry[i] : (ry[i] + eff_pos));
      sw = gui_scale(win, gw->split_vertical ? GUI_SPLIT_BAR : rw[i]);
      sh = gui_scale(win, gw->split_vertical ? rh[i] : GUI_SPLIT_BAR);
    } else {
      int32_t win32_h = (gw->kind == GUI_W_SELECT) ? (rh[i] + 180) : rh[i];
      sx = gui_scale(win, rx[i]);
      sy = gui_scale(win, ry[i]);
      sw = gui_scale(win, rw[i]);
      sh = gui_scale(win, win32_h);
    }
    if (hdwp) {
      hdwp = DeferWindowPos(hdwp, gw->hwnd, NULL, sx, sy, sw, sh,
                            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!hdwp) {
      MoveWindow(gw->hwnd, sx, sy, sw, sh, TRUE);
    }
  }
  if (hdwp) {
    EndDeferWindowPos(hdwp);
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    if (win->widgets[i].kind == GUI_W_SPLITTER && win->widgets[i].hwnd) {
      InvalidateRect(win->widgets[i].hwnd, NULL, FALSE);
    } else if (win->widgets[i].kind == GUI_W_SCROLL && win->widgets[i].hwnd) {
      gui_relayout_scroll_children(win, &win->widgets[i]);
    }
  }

  mylang_free(rx);
  mylang_free(ry);
  mylang_free(rw);
  mylang_free(rh);
  mylang_free(row_done);
}
#endif
