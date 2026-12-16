/* Dual-HWND tooltips, widget properties/actions, event loop, and window teardown. */

#ifdef _WIN32
static void gui_tooltip_del_from(MylangGuiWindow* win, HWND tt, HWND child) {
  if (!win || !tt || !child) return;
  TOOLINFOW ti;
  memset(&ti, 0, sizeof(ti));
  ti.cbSize = win->tooltip_cbsize ? win->tooltip_cbsize : (UINT)sizeof(ti);
  ti.hwnd = win->hwnd;
  ti.uId = (UINT_PTR)child;
  SendMessageW(tt, TTM_DELTOOLW, 0, (LPARAM)&ti);
}

static HWND gui_ensure_tooltip(MylangGuiWindow* win, int custom) {
  HWND* slot = custom ? &win->custom_tooltip_hwnd : &win->tooltip_hwnd;
  if (!*slot) {
    *slot = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, win->hwnd, NULL, GetModuleHandleW(NULL),
        NULL);
    if (*slot) {
      if (custom) {
        gui_load_uxtheme();
        if (g_pfn_set_window_theme) {
          g_pfn_set_window_theme(*slot, L"", L"");
        }
        RECT tm = {gui_scale(win, 6), gui_scale(win, 4), gui_scale(win, 6),
                   gui_scale(win, 4)};
        SendMessageW(*slot, TTM_SETMARGIN, 0, (LPARAM)&tm);
      }
      SendMessageW(*slot, TTM_SETMAXTIPWIDTH, 0, (LPARAM)gui_scale(win, 320));
    }
  }
  return *slot;
}

static void gui_sync_widget_tooltip(MylangGuiWindow* win, GuiWidget* w) {
  if (!win || !w || !win->hwnd || !w->hwnd) return;
  if (!w->tooltip || !w->tooltip[0]) {
    if (w->has_tooltip) {
      HWND old_tt =
          w->tip_in_custom ? win->custom_tooltip_hwnd : win->tooltip_hwnd;
      gui_tooltip_del_from(win, old_tt, w->hwnd);
      w->has_tooltip = 0;
      w->tip_in_custom = 0;
    }
    return;
  }
  if (w->kind == GUI_W_LABEL) {
    LONG_PTR st = GetWindowLongPtrW(w->hwnd, GWL_STYLE);
    if (!(st & SS_NOTIFY)) {
      SetWindowLongPtrW(w->hwnd, GWL_STYLE, st | SS_NOTIFY);
    }
  }
  int want_custom = (w->has_tip_fg || w->has_tip_bg) ? 1 : 0;
  if (w->has_tooltip && w->tip_in_custom != want_custom) {
    HWND old_tt =
        w->tip_in_custom ? win->custom_tooltip_hwnd : win->tooltip_hwnd;
    gui_tooltip_del_from(win, old_tt, w->hwnd);
    w->has_tooltip = 0;
  }
  HWND tt = gui_ensure_tooltip(win, want_custom);
  if (!tt) return;
  wchar_t* wt = gui_utf8_to_wide(w->tooltip);
  TOOLINFOW ti;
  memset(&ti, 0, sizeof(ti));
  ti.cbSize = win->tooltip_cbsize ? win->tooltip_cbsize : (UINT)sizeof(ti);
  ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  ti.hwnd = win->hwnd;
  ti.uId = (UINT_PTR)w->hwnd;
  ti.lpszText = wt;
  if (w->has_tooltip) {
    SendMessageW(tt, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
  } else {
    if (SendMessageW(tt, TTM_ADDTOOLW, 0, (LPARAM)&ti)) {
      win->tooltip_cbsize = ti.cbSize;
      w->has_tooltip = 1;
      w->tip_in_custom = want_custom;
    } else if (ti.cbSize == (UINT)sizeof(ti)) {
      ti.cbSize = (UINT)(sizeof(ti) - sizeof(void*));
      if (SendMessageW(tt, TTM_ADDTOOLW, 0, (LPARAM)&ti)) {
        win->tooltip_cbsize = ti.cbSize;
        w->has_tooltip = 1;
        w->tip_in_custom = want_custom;
      }
    }
  }
  mylang_free(wt);
}
#endif

void mylang_gui_widget_set_tooltip(void* wp, int32_t id, const char* text) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!win || !w) return;
  mylang_free(w->tooltip);
  w->tooltip = gui_strdup(text ? text : "");
#ifdef _WIN32
  gui_sync_widget_tooltip(win, w);
#endif
}

char* mylang_gui_widget_get_tooltip(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return gui_strdup((w && w->tooltip) ? w->tooltip : "");
}

void mylang_gui_widget_set_tooltip_colors(void* wp, int32_t id, const char* fg,
                                          const char* bg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!win || !w) return;
  uint32_t rgb = 0;
  if (gui_parse_color(fg, &rgb)) {
    w->has_tip_fg = 1;
    w->tip_fg_rgb = rgb;
  } else {
    w->has_tip_fg = 0;
    w->tip_fg_rgb = 0;
  }
  if (gui_parse_color(bg, &rgb)) {
    w->has_tip_bg = 1;
    w->tip_bg_rgb = rgb;
  } else {
    w->has_tip_bg = 0;
    w->tip_bg_rgb = 0;
  }
#ifdef _WIN32
  gui_sync_widget_tooltip(win, w);
#endif
}

char* mylang_gui_widget_get_tooltip_fg(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || !w->has_tip_fg) return gui_strdup("");
  char buf[16];
  snprintf(buf, sizeof(buf), "#%06X", (unsigned)(w->tip_fg_rgb & 0xFFFFFFu));
  return gui_strdup(buf);
}

char* mylang_gui_widget_get_tooltip_bg(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || !w->has_tip_bg) return gui_strdup("");
  char buf[16];
  snprintf(buf, sizeof(buf), "#%06X", (unsigned)(w->tip_bg_rgb & 0xFFFFFFu));
  return gui_strdup(buf);
}

void mylang_gui_widget_add_item(void* wp, int32_t id, const char* item) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX &&
             w->kind != GUI_W_TABS)) {
    return;
  }
  if (w->item_len >= w->item_cap) {
    int32_t ncap = w->item_cap == 0 ? 8 : (w->item_cap * 1618 + 999) / 1000;
    if (ncap <= w->item_cap) ncap = w->item_cap + 4;
    char** ni =
        (char**)mylang_realloc(w->items, (size_t)ncap * sizeof(char*));
    if (!ni) exit(1);
    w->items = ni;
    w->item_cap = ncap;
  }
  int32_t idx = w->item_len;
  char* cp = gui_strdup(item ? item : "");
  w->items[w->item_len++] = cp;
  if (w->kind == GUI_W_TABS && w->selected < 0) w->selected = 0;
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* witem = gui_utf8_to_wide(cp);
    if (w->kind == GUI_W_SELECT) {
      SendMessageW(w->hwnd, CB_ADDSTRING, 0, (LPARAM)witem);
    } else if (w->kind == GUI_W_LISTBOX) {
      SendMessageW(w->hwnd, LB_ADDSTRING, 0, (LPARAM)witem);
    } else if (w->kind == GUI_W_TABS) {
      TCITEMW tci;
      memset(&tci, 0, sizeof(tci));
      tci.mask = TCIF_TEXT;
      tci.pszText = witem;
      SendMessageW(w->hwnd, TCM_INSERTITEMW, (WPARAM)idx, (LPARAM)&tci);
    }
    mylang_free(witem);
  }
#else
  (void)idx;
#endif
}

void mylang_gui_widget_clear_items(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  if (w->kind == GUI_W_TREEVIEW) {
    for (int32_t i = 0; i < w->tree_len; ++i) mylang_free(w->tree_nodes[i].text);
    w->tree_len = 0;
    w->selected = -1;
#ifdef _WIN32
    if (w->hwnd) {
      win->suppress_events++;
      SendMessageW(w->hwnd, TVM_DELETEITEM, 0, (LPARAM)TVI_ROOT);
      win->suppress_events--;
    }
#endif
    return;
  }
  if (w->kind == GUI_W_GRID) {
    for (int32_t r = 0; r < w->grid_row_len; ++r) {
      for (int32_t c = 0; c < w->grid_col_len; ++c) {
        mylang_free(w->grid_rows[r].cells[c]);
      }
      mylang_free(w->grid_rows[r].cells);
    }
    w->grid_row_len = 0;
    w->selected = -1;
    w->grid_sort_col = -1;
#ifdef _WIN32
    if (w->hwnd) {
      win->suppress_events++;
      SendMessageW(w->hwnd, LVM_DELETEALLITEMS, 0, 0);
      gui_grid_update_header_sort(w, -1, 1);
      win->suppress_events--;
    }
#endif
    return;
  }
  if (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX &&
      w->kind != GUI_W_TABS) {
    return;
  }
  for (int32_t i = 0; i < w->item_len; ++i) mylang_free(w->items[i]);
  w->item_len = 0;
  w->selected = -1;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT)
      SendMessageW(w->hwnd, CB_RESETCONTENT, 0, 0);
    else if (w->kind == GUI_W_LISTBOX)
      SendMessageW(w->hwnd, LB_RESETCONTENT, 0, 0);
    else if (w->kind == GUI_W_TABS)
      SendMessageW(w->hwnd, TCM_DELETEALLITEMS, 0, 0);
  }
#endif
  if (w->kind == GUI_W_TABS) gui_sync_tab_visibility(win, w);
}

int32_t mylang_gui_widget_item_count(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return 0;
  if (w->kind == GUI_W_TREEVIEW) return w->tree_len;
  if (w->kind == GUI_W_GRID) return w->grid_row_len;
  return w->item_len;
}

int32_t mylang_gui_widget_get_selected(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return -1;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT) {
      w->selected = (int32_t)SendMessageW(w->hwnd, CB_GETCURSEL, 0, 0);
    } else if (w->kind == GUI_W_LISTBOX) {
      w->selected = (int32_t)SendMessageW(w->hwnd, LB_GETCURSEL, 0, 0);
    } else if (w->kind == GUI_W_TREEVIEW) {
      HTREEITEM hi =
          (HTREEITEM)SendMessageW(w->hwnd, TVM_GETNEXTITEM, TVGN_CARET, 0);
      if (hi) {
        TVITEMW tvi;
        memset(&tvi, 0, sizeof(tvi));
        tvi.mask = TVIF_PARAM;
        tvi.hItem = hi;
        if (SendMessageW(w->hwnd, TVM_GETITEMW, 0, (LPARAM)&tvi)) {
          int32_t nid = (int32_t)tvi.lParam;
          w->selected = nid > 0 ? nid : -1;
        }
      } else {
        w->selected = -1;
      }
    } else if (w->kind == GUI_W_GRID) {
      w->selected = (int32_t)SendMessageW(w->hwnd, LVM_GETNEXTITEM, (WPARAM)-1,
                                          LVNI_SELECTED);
    } else if (w->kind == GUI_W_TABS) {
      w->selected = (int32_t)SendMessageW(w->hwnd, TCM_GETCURSEL, 0, 0);
    }
  }
#endif
  return w->selected;
}

void mylang_gui_widget_set_selected(void* wp, int32_t id, int32_t idx,
                                    int32_t fire_event) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  if (w->kind == GUI_W_TREEVIEW) {
    if (idx <= 0) {
      w->selected = -1;
#ifdef _WIN32
      if (w->hwnd) {
        win->suppress_events++;
        SendMessageW(w->hwnd, TVM_SELECTITEM, TVGN_CARET, 0);
        win->suppress_events--;
      }
#endif
      if (fire_event) gui_ev_push(win, id);
      return;
    }
    GuiTreeNode* tn = gui_tree_find_node(w, idx);
    if (!tn) return;
    w->selected = tn->id;
#ifdef _WIN32
    if (w->hwnd && tn->hitem) {
      win->suppress_events++;
      SendMessageW(w->hwnd, TVM_SELECTITEM, TVGN_CARET, (LPARAM)tn->hitem);
      win->suppress_events--;
    }
#endif
    if (fire_event) gui_ev_push(win, id);
    return;
  }
  if (w->kind == GUI_W_GRID) {
    if (idx < -1 || idx >= w->grid_row_len) return;
    w->selected = idx;
#ifdef _WIN32
    if (w->hwnd) {
      win->suppress_events++;
      LVITEMW clear_lvi;
      memset(&clear_lvi, 0, sizeof(clear_lvi));
      clear_lvi.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
      clear_lvi.state = 0;
      SendMessageW(w->hwnd, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&clear_lvi);
      if (idx >= 0) {
        LVITEMW sel_lvi;
        memset(&sel_lvi, 0, sizeof(sel_lvi));
        sel_lvi.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        sel_lvi.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(w->hwnd, LVM_SETITEMSTATE, (WPARAM)idx, (LPARAM)&sel_lvi);
        SendMessageW(w->hwnd, LVM_ENSUREVISIBLE, (WPARAM)idx, FALSE);
      }
      win->suppress_events--;
    }
#endif
    if (fire_event) gui_ev_push(win, id);
    return;
  }
  if (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX &&
      w->kind != GUI_W_TABS) {
    return;
  }
  if (idx < -1 || idx >= w->item_len) return;
  w->selected = idx;
#ifdef _WIN32
  if (w->hwnd) {
    win->suppress_events++;
    if (w->kind == GUI_W_SELECT)
      SendMessageW(w->hwnd, CB_SETCURSEL, (WPARAM)idx, 0);
    else if (w->kind == GUI_W_LISTBOX)
      SendMessageW(w->hwnd, LB_SETCURSEL, (WPARAM)idx, 0);
    else if (w->kind == GUI_W_TABS)
      SendMessageW(w->hwnd, TCM_SETCURSEL, (WPARAM)idx, 0);
    win->suppress_events--;
  }
#endif
  if (w->kind == GUI_W_TABS) gui_sync_tab_visibility(win, w);
  if (fire_event) gui_ev_push(win, id);
}

char* mylang_gui_widget_selected_text(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return gui_strdup("");
  int32_t idx = mylang_gui_widget_get_selected(wp, id);
  if (w->kind == GUI_W_TREEVIEW) {
    GuiTreeNode* tn = gui_tree_find_node(w, idx);
    return gui_strdup((tn && tn->text) ? tn->text : "");
  }
  if (w->kind == GUI_W_GRID) {
    if (idx < 0 || idx >= w->grid_row_len || w->grid_col_len <= 0) {
      return gui_strdup("");
    }
    const char* s = w->grid_rows[idx].cells[0];
    return gui_strdup(s ? s : "");
  }
  if (idx < 0 || idx >= w->item_len) return gui_strdup("");
  return gui_strdup(w->items[idx] ? w->items[idx] : "");
}

int32_t mylang_gui_widget_get_value(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return 0;
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_SLIDER) {
    w->value = (int32_t)SendMessageW(w->hwnd, TBM_GETPOS, 0, 0);
  }
#endif
  return w->value;
}

void mylang_gui_widget_set_value(void* wp, int32_t id, int32_t val,
                                 int32_t fire_event) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  if (w->kind == GUI_W_SPLITTER) {
    int32_t span = w->split_last_span > 0
                       ? w->split_last_span
                       : (w->split_vertical ? w->w : w->h);
    w->value = gui_clamp_split_pos(w, val, span);
#ifdef _WIN32
    if (win->hwnd && win->shown) gui_relayout_widgets(win);
#endif
    if (fire_event) gui_ev_push(win, id);
    return;
  }
  if (val < w->min_val) val = w->min_val;
  if (val > w->max_val) val = w->max_val;
  w->value = val;
#ifdef _WIN32
  if (w->hwnd) {
    win->suppress_events++;
    if (w->kind == GUI_W_SLIDER) {
      SendMessageW(w->hwnd, TBM_SETPOS, TRUE, (LPARAM)val);
    } else if (w->kind == GUI_W_PROGRESS) {
      SendMessageW(w->hwnd, PBM_SETPOS, (WPARAM)val, 0);
    }
    win->suppress_events--;
  }
#endif
  if (fire_event && w->kind == GUI_W_SLIDER) gui_ev_push(win, id);
}

char* mylang_gui_widget_get_text(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return gui_strdup("");
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_DATEPICKER) {
    SYSTEMTIME st;
    if (SendMessageW(w->hwnd, DTM_GETSYSTEMTIME, 0, (LPARAM)&st) == GDT_VALID) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%04u-%02u-%02u", (unsigned)st.wYear,
               (unsigned)st.wMonth, (unsigned)st.wDay);
      mylang_free(w->text);
      w->text = gui_strdup(buf);
    }
  } else if (w->hwnd) {
    int n = GetWindowTextLengthW(w->hwnd);
    wchar_t* wbuf = (wchar_t*)mylang_alloc(((size_t)n + 1) * sizeof(wchar_t));
    if (!wbuf) exit(1);
    GetWindowTextW(w->hwnd, wbuf, n + 1);
    char* utf8 = gui_wide_to_utf8(wbuf);
    mylang_free(wbuf);
    mylang_free(w->text);
    w->text = utf8;
  }
#endif
  return gui_strdup(w->text ? w->text : "");
}

void mylang_gui_widget_set_text(void* wp, int32_t id, const char* text,
                                int32_t fire_event) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  if (w->kind == GUI_W_DATEPICKER) {
    int yy = 0, mm = 0, dd = 0;
    if (!gui_parse_iso_date(text, &yy, &mm, &dd)) return;
    char iso[32];
    snprintf(iso, sizeof(iso), "%04d-%02d-%02d", yy, mm, dd);
    mylang_free(w->text);
    w->text = gui_strdup(iso);
#ifdef _WIN32
    if (w->hwnd) {
      SYSTEMTIME st;
      memset(&st, 0, sizeof(st));
      st.wYear = (WORD)yy;
      st.wMonth = (WORD)mm;
      st.wDay = (WORD)dd;
      win->suppress_events++;
      SendMessageW(w->hwnd, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&st);
      win->suppress_events--;
    }
#endif
    if (fire_event) gui_ev_push(win, id);
    return;
  }
  mylang_free(w->text);
  w->text = gui_strdup(text ? text : "");
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* wtext = gui_utf8_to_wide(w->text);
    win->suppress_events++;
    SetWindowTextW(w->hwnd, wtext);
    win->suppress_events--;
    mylang_free(wtext);
  }
#endif
  if (fire_event && (w->kind == GUI_W_INPUT || w->kind == GUI_W_TEXTAREA)) {
    gui_ev_push(win, id);
  }
}

int32_t mylang_gui_widget_get_checked(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return 0;
#ifdef _WIN32
  if (w->hwnd && (w->kind == GUI_W_CHECKBOX || w->kind == GUI_W_RADIO)) {
    w->checked =
        (SendMessageW(w->hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
  }
#endif
  return w->checked;
}

void mylang_gui_widget_set_checked(void* wp, int32_t id, int32_t checked,
                                   int32_t fire_event) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->checked = checked ? 1 : 0;
  if (w->kind == GUI_W_RADIO && w->checked) {
    gui_uncheck_radio_siblings(win, w->radio_group, w->id);
  }
#ifdef _WIN32
  if (w->hwnd && (w->kind == GUI_W_CHECKBOX || w->kind == GUI_W_RADIO)) {
    win->suppress_events++;
    SendMessageW(w->hwnd, BM_SETCHECK,
                 w->checked ? BST_CHECKED : BST_UNCHECKED, 0);
    win->suppress_events--;
  }
#endif
  if (fire_event && (w->kind == GUI_W_CHECKBOX || w->kind == GUI_W_RADIO)) {
    gui_ev_push(win, id);
  }
}

void mylang_gui_widget_set_enabled(void* wp, int32_t id, int32_t enabled) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
  w->enabled = enabled ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd) EnableWindow(w->hwnd, w->enabled ? TRUE : FALSE);
#endif
}

int32_t mylang_gui_widget_is_enabled(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->enabled : 0;
}

void mylang_gui_widget_set_visible(void* wp, int32_t id, int32_t visible) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
  int32_t nv = visible ? 1 : 0;
  if (w->visible == nv) return;
  w->visible = nv;
#ifdef _WIN32
  if (w->hwnd) ShowWindow(w->hwnd, w->visible ? SW_SHOW : SW_HIDE);
#endif
}

int32_t mylang_gui_widget_is_visible(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->visible : 0;
}

void mylang_gui_widget_focus(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
#ifdef _WIN32
  if (w->hwnd) SetFocus(w->hwnd);
#endif
}

void mylang_gui_widget_click(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || !w->enabled) return;
  if (w->kind == GUI_W_CHECKBOX) {
    mylang_gui_widget_set_checked(wp, id, !w->checked, 1);
    return;
  }
  if (w->kind == GUI_W_RADIO) {
    mylang_gui_widget_set_checked(wp, id, 1, 1);
    return;
  }
  gui_ev_push(win, id);
}

void mylang_gui_widget_submit(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || !w->enabled || w->kind != GUI_W_INPUT) return;
  gui_ev_push_ex(win, id, GUI_EVK_SUBMIT);
}

void mylang_gui_widget_double_click(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || !w->enabled ||
      (w->kind != GUI_W_LISTBOX && w->kind != GUI_W_TREEVIEW &&
       w->kind != GUI_W_GRID)) {
    return;
  }
  gui_ev_push_ex(win, id, GUI_EVK_DBLCLICK);
}

void mylang_gui_window_set_title(void* wp, const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  mylang_free(win->title);
  win->title = gui_strdup(title ? title : "");
#ifdef _WIN32
  if (win->hwnd) {
    wchar_t* wtitle = gui_utf8_to_wide(win->title);
    SetWindowTextW(win->hwnd, wtitle);
    mylang_free(wtitle);
  }
#endif
}

char* mylang_gui_window_get_title(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return gui_strdup((win && win->title) ? win->title : "");
}

int32_t mylang_gui_window_widget_count(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->w_len : 0;
}

void mylang_gui_window_close(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->force_close = 1;
  win->closed = 1;
#ifdef _WIN32
  if (win->hwnd) DestroyWindow(win->hwnd);
#endif
}

void mylang_gui_window_request_close(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->hwnd) {
    PostMessageW(win->hwnd, WM_CLOSE, 0, 0);
    return;
  }
#endif
  if (win->has_close_handler) {
    gui_ev_push_ex(win, GUI_EV_CLOSE, GUI_EVK_CLOSE);
  } else {
    win->closed = 1;
  }
}

int32_t mylang_gui_last_event_kind(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_kind : 0;
}

int32_t mylang_gui_poll_event(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return -1;
  if (win->visible && !win->shown) mylang_gui_window_show(win);
  int32_t queued = gui_ev_pop(win);
  if (queued > 0) return queued;
  if (win->closed) return -1;
#ifdef _WIN32
  if (win->visible && win->hwnd) {
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
      if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) &&
          win->sc_len > 0 &&
          (msg.hwnd == win->hwnd || IsChild(win->hwnd, msg.hwnd))) {
        int32_t cur_mods = 0;
        if (GetKeyState(VK_CONTROL) & 0x8000) cur_mods |= GUI_MOD_CTRL;
        if (GetKeyState(VK_SHIFT) & 0x8000) cur_mods |= GUI_MOD_SHIFT;
        if (GetKeyState(VK_MENU) & 0x8000) cur_mods |= GUI_MOD_ALT;
        int32_t cur_vk = (int32_t)msg.wParam;
        GuiWidget* fw = gui_find_by_hwnd(win, msg.hwnd);
        int in_text =
            (fw && (fw->kind == GUI_W_INPUT || fw->kind == GUI_W_TEXTAREA));
        int allow_in_text =
            ((cur_mods & (GUI_MOD_CTRL | GUI_MOD_ALT)) != 0) ||
            (cur_vk >= 0x70 && cur_vk <= 0x7B) || cur_vk == 0x1B;
        if (!in_text || allow_in_text) {
          int matched = 0;
          for (int32_t i = 0; i < win->sc_len; ++i) {
            GuiShortcut* sc = &win->shortcuts[i];
            if (sc->active && sc->mods == cur_mods && sc->vk == cur_vk) {
              GuiMenuItem* mi = gui_find_menu_item(win, sc->id);
              if (!mi || mi->enabled) {
                gui_ev_push(win, sc->id);
                matched = 1;
              }
              break;
            }
          }
          if (matched) {
            queued = gui_ev_pop(win);
            if (queued > 0) return queued;
            continue;
          }
        }
      }
      if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
        GuiWidget* fw = gui_find_by_hwnd(win, msg.hwnd);
        if (fw && fw->kind == GUI_W_INPUT) {
          gui_ev_push_ex(win, fw->id, GUI_EVK_SUBMIT);
          queued = gui_ev_pop(win);
          if (queued > 0) return queued;
          continue;
        }
      }
      if (msg.message == WM_KEYDOWN && msg.wParam == 'A' &&
          (GetKeyState(VK_CONTROL) & 0x8000) &&
          !(GetKeyState(VK_MENU) & 0x8000)) {
        GuiWidget* fw = gui_find_by_hwnd(win, msg.hwnd);
        if (fw && (fw->kind == GUI_W_INPUT || fw->kind == GUI_W_TEXTAREA)) {
          SendMessageW(fw->hwnd, EM_SETSEL, 0, -1);
          continue;
        }
      }
      if (msg.message == WM_MOUSEWHEEL) {
        POINT pt = {(int)(short)LOWORD(msg.lParam),
                    (int)(short)HIWORD(msg.lParam)};
        HWND hunder = WindowFromPoint(pt);
        if (!hunder) hunder = msg.hwnd;
        GuiWidget* uw = gui_find_by_hwnd(win, hunder);
        if (uw && uw->kind == GUI_W_CANVAS && uw->canvas_state &&
            ((GuiCanvasState*)uw->canvas_state)->interactive && uw->hwnd) {
          SendMessageW(uw->hwnd, WM_MOUSEWHEEL, msg.wParam, msg.lParam);
          queued = gui_ev_pop(win);
          if (queued > 0) return queued;
          continue;
        }
        if (uw && uw->kind == GUI_W_HTML && uw->hwnd) {
          SendMessageW(uw->hwnd, WM_MOUSEWHEEL, msg.wParam, msg.lParam);
          continue;
        }
        if (uw && uw->kind == GUI_W_CUSTOM && uw->hwnd) {
          SendMessageW(uw->hwnd, WM_MOUSEWHEEL, msg.wParam, msg.lParam);
          queued = gui_ev_pop(win);
          if (queued > 0) return queued;
          continue;
        }
        GuiWidget* target_sw = NULL;
        if (uw && uw->kind == GUI_W_SCROLL) {
          target_sw = uw;
        } else if (uw && uw->scroll_owner_id > 0 &&
                   uw->kind != GUI_W_TEXTAREA && uw->kind != GUI_W_LISTBOX &&
                   uw->kind != GUI_W_TREEVIEW && uw->kind != GUI_W_GRID) {
          target_sw = gui_find_widget(win, uw->scroll_owner_id);
        }
        if (target_sw && target_sw->hwnd) {
          int16_t delta = (int16_t)HIWORD(msg.wParam);
          int32_t step = -(int32_t)delta * 36 / 120;
          gui_scroll_apply_delta(win, target_sw, target_sw->scroll_y + step);
          queued = gui_ev_pop(win);
          if (queued > 0) return queued;
          continue;
        }
      }
      if (!IsDialogMessageW(win->hwnd, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      queued = gui_ev_pop(win);
      if (queued > 0) return queued;
      if (win->closed) return -1;
    }
    win->closed = 1;
    return -1;
  }
#endif
  return -1;
}

void mylang_gui_window_free(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
#ifdef _WIN32
  if (win->overlay_hwnd) {
    DestroyWindow(win->overlay_hwnd);
    win->overlay_hwnd = NULL;
  }
  if (win->hwnd) {
    for (int32_t i = 0; i < win->t_len; ++i) {
      if (win->timers[i].active) {
        KillTimer(win->hwnd, (UINT_PTR)win->timers[i].id);
        win->timers[i].active = 0;
      }
    }
    SetWindowLongPtrW(win->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(win->hwnd);
    win->hwnd = NULL;
    win->status_hwnd = NULL;
    win->tooltip_hwnd = NULL;
    win->custom_tooltip_hwnd = NULL;
  }
  if (win->font && win->font_owned) {
    DeleteObject(win->font);
    win->font = NULL;
  }
  if (win->theme_bg_brush) {
    DeleteObject(win->theme_bg_brush);
    win->theme_bg_brush = NULL;
  }
  if (win->theme_surface_brush) {
    DeleteObject(win->theme_surface_brush);
    win->theme_surface_brush = NULL;
  }
#endif
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
#ifdef _WIN32
    if (gw->custom_font) {
      DeleteObject(gw->custom_font);
      gw->custom_font = NULL;
    }
    if (gw->hctx_menu) {
      DestroyMenu(gw->hctx_menu);
      gw->hctx_menu = NULL;
    }
    if (gw->tree_imagelist) {
      ImageList_Destroy(gw->tree_imagelist);
      gw->tree_imagelist = NULL;
    }
#endif
    mylang_free(gw->text);
    mylang_free(gw->font_family);
    if (gw->canvas_state) {
      gui_canvas_free(gw->canvas_state);
      gw->canvas_state = NULL;
    }
    if (gw->html_state) {
      gui_html_free(gw->html_state);
      gw->html_state = NULL;
    }
    if (gw->webview_state) {
      mylang_wv_destroy(gw->webview_state);
      gw->webview_state = NULL;
    }
    if (gw->custom_state) {
      gui_custom_free(gw->custom_state);
      gw->custom_state = NULL;
    }
    mylang_free(gw->tooltip);
    for (int32_t j = 0; j < gw->item_len; ++j) {
      mylang_free(gw->items[j]);
    }
    mylang_free(gw->items);
    for (int32_t j = 0; j < gw->tree_len; ++j) {
      mylang_free(gw->tree_nodes[j].text);
    }
    mylang_free(gw->tree_nodes);
    for (int32_t c = 0; c < gw->grid_col_len; ++c) {
      mylang_free(gw->grid_cols[c].title);
    }
    mylang_free(gw->grid_cols);
    for (int32_t r = 0; r < gw->grid_row_len; ++r) {
      for (int32_t c = 0; c < gw->grid_col_len; ++c) {
        mylang_free(gw->grid_rows[r].cells[c]);
      }
      mylang_free(gw->grid_rows[r].cells);
    }
    mylang_free(gw->grid_rows);
  }
  for (int32_t i = 0; i < win->m_len; ++i) {
    mylang_free(win->menus[i].title);
  }
  for (int32_t i = 0; i < win->mi_len; ++i) {
    mylang_free(win->menu_items[i].label);
  }
  mylang_free(win->menu_items);
  gui_tray_remove_internal(win);
#ifdef _WIN32
  if (win->tray_hmenu) {
    DestroyMenu(win->tray_hmenu);
    win->tray_hmenu = NULL;
  }
#endif
  mylang_free(win->tray_tooltip);
  mylang_free(win->tray_icon_path);
  mylang_free(win->tray_last_notify_title);
  mylang_free(win->tray_last_notify_body);
  gui_clear_drop_files(win);
  mylang_free(win->drop_files);
  mylang_free(win->headless_clip);
  mylang_free(win->overlay_cmds);
  mylang_free(win->widgets);
  mylang_free(win->timers);
  mylang_free(win->menus);
  mylang_free(win->shortcuts);
  mylang_free(win->ev_queue);
  mylang_free(win->title);
  mylang_free(win->status_text);
  mylang_free(win);
}
