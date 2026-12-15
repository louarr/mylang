/* Widget allocator, 17 widget constructors, TreeView, Grid, Scroll, and styling. */

static GuiWidget* gui_alloc_widget(MylangGuiWindow* win, GuiWidgetKind kind,
                                   const char* text, int32_t x, int32_t y,
                                   int32_t w, int32_t h) {
  if (!win) return NULL;
  if (win->w_len >= win->w_cap) {
    int32_t ncap = win->w_cap == 0 ? 8 : (win->w_cap * 1618 + 999) / 1000;
    if (ncap <= win->w_cap) ncap = win->w_cap + 4;
    GuiWidget* nw = (GuiWidget*)mylang_realloc(
        win->widgets, (size_t)ncap * sizeof(GuiWidget));
    if (!nw) exit(1);
    win->widgets = nw;
    win->w_cap = ncap;
  }
  int32_t eff_h = h > 0 ? h : 28;
  int32_t eff_w = w > 0 ? w : 120;
  int32_t in_auto_row = (x < 0 && y < 0 && win->in_row) ? 1 : 0;
  if (in_auto_row) {
    x = win->row_x;
    y = win->cursor_y;
    win->row_x += eff_w + win->row_gap;
    if (eff_h > win->row_max_h) win->row_max_h = eff_h;
  } else {
    if (x < 0) x = win->pad;
    if (y < 0) {
      y = win->cursor_y;
      win->cursor_y += eff_h + win->gap;
    }
  }
  int32_t id = win->next_id++;
  GuiWidget* gw = &win->widgets[win->w_len++];
  memset(gw, 0, sizeof(*gw));
  gw->id = id;
  gw->kind = kind;
  gw->text = gui_strdup(text ? text : "");
  gw->enabled = 1;
  gw->visible = 1;
  gw->selected = -1;
  gw->row_id = in_auto_row ? win->current_row_id : 0;
  gw->row_gap = (gw->row_id > 0) ? win->row_gap : 0;
  if (win->active_scroll_id > 0 && kind != GUI_W_SCROLL) {
    gw->scroll_owner_id = win->active_scroll_id;
    GuiWidget* sw = gui_find_widget(win, win->active_scroll_id);
    if (sw && !sw->visible) gw->visible = 0;
  }
  if (win->active_tab_id > 0 && kind != GUI_W_TABS) {
    GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
    if (tw && tw->scroll_owner_id == gw->scroll_owner_id) {
      gw->tab_owner_id = win->active_tab_id;
      gw->tab_page = win->active_tab_page;
      if (gw->tab_page != tw->selected) {
        gw->visible = 0;
      }
    }
  }
  if (win->active_split_id > 0 && kind != GUI_W_SPLITTER &&
      gw->tab_owner_id == 0) {
    GuiWidget* sp = gui_find_widget(win, win->active_split_id);
    if (sp && sp->scroll_owner_id == gw->scroll_owner_id) {
      gw->split_owner_id = win->active_split_id;
      gw->split_pane = win->active_split_pane;
    }
  }
  if (win->active_group_id > 0 && kind != GUI_W_GROUPBOX) {
    GuiWidget* grp = gui_find_widget(win, win->active_group_id);
    if (grp && grp->scroll_owner_id == gw->scroll_owner_id) {
      gw->group_owner_id = win->active_group_id;
    }
  }
  gw->x = x;
  gw->y = y;
  gw->w = eff_w;
  gw->h = eff_h;
  return gw;
}

#ifdef _WIN32
static void gui_create_win32_ctrl(MylangGuiWindow* win, GuiWidget* gw,
                                  const wchar_t* cls, DWORD style,
                                  DWORD ex_style, int32_t win32_h) {
  if (!win->hwnd) return;
  if (!gw->visible) style &= ~(DWORD)WS_VISIBLE;
  style |= WS_CLIPSIBLINGS;
  if (gw->kind != GUI_W_RADIO && win->w_len >= 2 &&
      win->widgets[win->w_len - 2].kind == GUI_W_RADIO) {
    style |= WS_GROUP;
  }
  HWND parent_hwnd = win->hwnd;
  if (gw->scroll_owner_id > 0) {
    GuiWidget* sw = gui_find_widget(win, gw->scroll_owner_id);
    if (sw && sw->hwnd) parent_hwnd = sw->hwnd;
  }
  wchar_t* wtext = gui_utf8_to_wide(gw->text);
  win->suppress_events++;
  gw->hwnd = CreateWindowExW(
      ex_style, cls, wtext, style, gui_scale(win, gw->x), gui_scale(win, gw->y),
      gui_scale(win, gw->w), gui_scale(win, win32_h), parent_hwnd,
      (HMENU)(intptr_t)gw->id, GetModuleHandleW(NULL), NULL);
  win->suppress_events--;
  mylang_free(wtext);
  if (gw->hwnd && win->font) {
    SendMessageW(gw->hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
  }
  if (gw->hwnd && (gw->tab_owner_id > 0 || gw->group_owner_id > 0)) {
    SetWindowPos(gw->hwnd, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
}
#endif

int32_t mylang_gui_add_label(void* wp, const char* text, int32_t x, int32_t y,
                             int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_LABEL, text, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"STATIC",
                        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, 0, gw->h);
#endif
  return gw->id;
}

int32_t mylang_gui_add_button(void* wp, const char* text, int32_t x, int32_t y,
                              int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_BUTTON, text, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"BUTTON",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0,
                        gw->h);
#endif
  return gw->id;
}

int32_t mylang_gui_add_input(void* wp, const char* text,
                             const char* placeholder, int32_t x, int32_t y,
                             int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_INPUT, text, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"EDIT",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                        WS_EX_CLIENTEDGE, gw->h);
  if (gw->hwnd && placeholder && placeholder[0]) {
    wchar_t* wbuf = gui_utf8_to_wide(placeholder);
    SendMessageW(gw->hwnd, EM_SETCUEBANNER, FALSE, (LPARAM)wbuf);
    mylang_free(wbuf);
  }
#else
  (void)placeholder;
#endif
  return gw->id;
}

int32_t mylang_gui_add_textarea(void* wp, const char* text, int32_t x,
                                int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_TEXTAREA, text, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"EDIT",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                            ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                        WS_EX_CLIENTEDGE, gw->h);
  if (gw->hwnd) {
    WNDPROC prev = (WNDPROC)SetWindowLongPtrW(
        gw->hwnd, GWLP_WNDPROC, (LONG_PTR)mylang_gui_edit_wndproc);
    if (!g_orig_edit_wndproc && prev && prev != mylang_gui_edit_wndproc) {
      g_orig_edit_wndproc = prev;
    }
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_checkbox(void* wp, const char* text, int32_t checked,
                                int32_t x, int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_CHECKBOX, text, x, y, w, h);
  if (!gw) return 0;
  gw->checked = checked ? 1 : 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"BUTTON",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0,
                        gw->h);
  if (gw->hwnd && gw->checked) {
    SendMessageW(gw->hwnd, BM_SETCHECK, BST_CHECKED, 0);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_radio(void* wp, const char* text, int32_t checked,
                             int32_t new_group, int32_t x, int32_t y, int32_t w,
                             int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  int32_t is_first_in_group = (new_group || win->current_radio_group == 0) ? 1 : 0;
  if (is_first_in_group) win->current_radio_group++;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_RADIO, text, x, y, w, h);
  if (!gw) return 0;
  gw->radio_group = win->current_radio_group;
  gw->checked = checked ? 1 : 0;
  if (gw->checked) gui_uncheck_radio_siblings(win, gw->radio_group, gw->id);
#ifdef _WIN32
  DWORD st = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON;
  if (is_first_in_group) st |= WS_GROUP;
  gui_create_win32_ctrl(win, gw, L"BUTTON", st, 0, gw->h);
  if (gw->hwnd && gw->checked) {
    SendMessageW(gw->hwnd, BM_SETCHECK, BST_CHECKED, 0);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_select(void* wp, int32_t x, int32_t y, int32_t w,
                              int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SELECT, "", x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  /* Win32 COMBOBOX height includes dropdown list height. */
  gui_create_win32_ctrl(
      win, gw, L"COMBOBOX",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0,
      gw->h + 180);
#endif
  return gw->id;
}

int32_t mylang_gui_add_listbox(void* wp, int32_t x, int32_t y, int32_t w,
                               int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_LISTBOX, "", x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(
      win, gw, L"LISTBOX",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY,
      WS_EX_CLIENTEDGE, gw->h);
#endif
  return gw->id;
}

int32_t mylang_gui_add_slider(void* wp, int32_t min_v, int32_t max_v,
                              int32_t val, int32_t x, int32_t y, int32_t w,
                              int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SLIDER, "", x, y, w, h);
  if (!gw) return 0;
  if (max_v < min_v) max_v = min_v;
  if (val < min_v) val = min_v;
  if (val > max_v) val = max_v;
  gw->min_val = min_v;
  gw->max_val = max_v;
  gw->value = val;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, TRACKBAR_CLASSW,
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ |
                            TBS_AUTOTICKS,
                        0, gw->h);
  if (gw->hwnd) {
    SendMessageW(gw->hwnd, TBM_SETRANGEMIN, FALSE, (LPARAM)min_v);
    SendMessageW(gw->hwnd, TBM_SETRANGEMAX, FALSE, (LPARAM)max_v);
    SendMessageW(gw->hwnd, TBM_SETPOS, TRUE, (LPARAM)val);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_progress(void* wp, int32_t min_v, int32_t max_v,
                                int32_t val, int32_t x, int32_t y, int32_t w,
                                int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_PROGRESS, "", x, y, w, h);
  if (!gw) return 0;
  if (max_v < min_v) max_v = min_v;
  if (val < min_v) val = min_v;
  if (val > max_v) val = max_v;
  gw->min_val = min_v;
  gw->max_val = max_v;
  gw->value = val;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, PROGRESS_CLASSW, WS_CHILD | WS_VISIBLE, 0,
                        gw->h);
  if (gw->hwnd) {
    SendMessageW(gw->hwnd, PBM_SETRANGE32, (WPARAM)min_v, (LPARAM)max_v);
    SendMessageW(gw->hwnd, PBM_SETPOS, (WPARAM)val, 0);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_separator(void* wp, int32_t x, int32_t y, int32_t w) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SEPARATOR, "", x, y, w, 2);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"STATIC",
                        WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ, 0, 2);
#endif
  return gw->id;
}

int32_t mylang_gui_add_treeview(void* wp, int32_t x, int32_t y, int32_t w,
                                int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_TREEVIEW, "", x, y, w, h);
  if (!gw) return 0;
  gw->tree_next_id = 1;
#ifdef _WIN32
  gui_create_win32_ctrl(
      win, gw, WC_TREEVIEWW,
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES |
          TVS_LINESATROOT | TVS_SHOWSELALWAYS,
      WS_EX_CLIENTEDGE, gw->h);
  gui_apply_explorer_theme(gw->hwnd);
#endif
  return gw->id;
}

#ifdef _WIN32
static void gui_icon_put_px(uint32_t* px, int32_t x, int32_t y, uint8_t r,
                            uint8_t g, uint8_t b, uint8_t a) {
  if (x < 0 || x >= 16 || y < 0 || y >= 16) return;
  /* Top-down 32-bit BGRA premultiplied alpha for ILC_COLOR32 ImageList */
  uint32_t pr = ((uint32_t)r * a) / 255u;
  uint32_t pg = ((uint32_t)g * a) / 255u;
  uint32_t pb = ((uint32_t)b * a) / 255u;
  px[y * 16 + x] = ((uint32_t)a << 24) | (pr << 16) | (pg << 8) | pb;
}

static void gui_icon_fill_rect(uint32_t* px, int32_t x0, int32_t y0, int32_t w,
                               int32_t h, uint8_t r, uint8_t g, uint8_t b,
                               uint8_t a) {
  for (int32_t y = y0; y < y0 + h; ++y) {
    for (int32_t x = x0; x < x0 + w; ++x) {
      gui_icon_put_px(px, x, y, r, g, b, a);
    }
  }
}

static void gui_icon_add_bitmap(HIMAGELIST himl, int32_t kind) {
  BITMAPINFO bi;
  memset(&bi, 0, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = 16;
  bi.bmiHeader.biHeight = -16; /* top-down */
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = NULL;
  HDC hdc = GetDC(NULL);
  HBITMAP hbm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
  ReleaseDC(NULL, hdc);
  if (!hbm || !bits) {
    if (hbm) DeleteObject(hbm);
    return;
  }
  uint32_t* px = (uint32_t*)bits;
  memset(px, 0, 16 * 16 * sizeof(uint32_t));

  if (kind == 0) {
    /* Golden-amber folder icon */
    gui_icon_fill_rect(px, 1, 3, 6, 2, 217, 119, 6, 255);
    gui_icon_fill_rect(px, 1, 5, 14, 9, 217, 119, 6, 255);
    gui_icon_fill_rect(px, 2, 6, 12, 7, 251, 191, 36, 255);
    gui_icon_fill_rect(px, 2, 4, 4, 2, 251, 191, 36, 255);
    /* Subtle top highlight inside folder */
    gui_icon_fill_rect(px, 2, 6, 12, 1, 253, 224, 71, 255);
  } else {
    /* Crisp document page icon with folded corner + accent color by file type */
    uint8_t ar = 148, ag = 163, ab = 184; /* slate generic */
    if (kind == 1) {
      ar = 56; ag = 189; ab = 248; /* sky-blue .myl */
    } else if (kind == 2) {
      ar = 52; ag = 211; ab = 153; /* emerald .toml/.json/.yaml */
    } else if (kind == 3) {
      ar = 167; ag = 139; ab = 250; /* violet .md/.txt */
    }
    /* Outer page frame */
    gui_icon_fill_rect(px, 3, 1, 7, 1, ar, ag, ab, 255);
    gui_icon_fill_rect(px, 3, 14, 10, 1, ar, ag, ab, 255);
    gui_icon_fill_rect(px, 3, 1, 1, 14, ar, ag, ab, 255);
    gui_icon_fill_rect(px, 12, 4, 1, 11, ar, ag, ab, 255);
    /* Folded top-right corner */
    gui_icon_fill_rect(px, 9, 2, 1, 3, ar, ag, ab, 255);
    gui_icon_fill_rect(px, 9, 4, 3, 1, ar, ag, ab, 255);
    gui_icon_put_px(px, 10, 2, ar, ag, ab, 255);
    gui_icon_put_px(px, 11, 3, ar, ag, ab, 255);
    /* Subtle translucent fill inside page */
    gui_icon_fill_rect(px, 4, 2, 5, 12, ar, ag, ab, 40);
    gui_icon_fill_rect(px, 9, 5, 3, 9, ar, ag, ab, 40);
    /* Crisp inner code/text lines */
    gui_icon_fill_rect(px, 5, 7, 6, 1, ar, ag, ab, 220);
    gui_icon_fill_rect(px, 5, 9, 4, 1, ar, ag, ab, 220);
    gui_icon_fill_rect(px, 5, 11, 6, 1, ar, ag, ab, 220);
  }

  ImageList_Add(himl, hbm, NULL);
  DeleteObject(hbm);
}
#endif

void mylang_gui_tree_enable_file_icons(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_TREEVIEW) return;
#ifdef _WIN32
  if (!w->hwnd) return;
  if (w->tree_imagelist) {
    ImageList_Destroy(w->tree_imagelist);
    w->tree_imagelist = NULL;
  }
  HIMAGELIST himl = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 5, 1);
  if (!himl) return;
  for (int32_t k = 0; k < 5; ++k) {
    gui_icon_add_bitmap(himl, k);
  }
  w->tree_imagelist = himl;
  SendMessageW(w->hwnd, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)himl);
#endif
}

void mylang_gui_tree_set_node_icon(void* wp, int32_t id, int32_t node_id,
                                   int32_t icon_idx) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_TREEVIEW) return;
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  if (!tn) return;
#ifdef _WIN32
  if (w->hwnd && tn->hitem) {
    TVITEMW tvi;
    memset(&tvi, 0, sizeof(tvi));
    tvi.mask = TVIF_IMAGE | TVIF_SELECTEDIMAGE;
    tvi.hItem = tn->hitem;
    tvi.iImage = icon_idx;
    tvi.iSelectedImage = icon_idx;
    SendMessageW(w->hwnd, TVM_SETITEMW, 0, (LPARAM)&tvi);
  }
#endif
}

int32_t mylang_gui_tree_add_node(void* wp, int32_t id, int32_t parent_id,
                                 const char* text) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_TREEVIEW) return 0;
  GuiTreeNode* parent = NULL;
  if (parent_id > 0) {
    parent = gui_tree_find_node(w, parent_id);
    if (!parent) return 0;
  }
  if (w->tree_len >= w->tree_cap) {
    int32_t ncap = w->tree_cap == 0 ? 8 : (w->tree_cap * 1618 + 999) / 1000;
    if (ncap <= w->tree_cap) ncap = w->tree_cap + 4;
    GuiTreeNode* nn = (GuiTreeNode*)mylang_realloc(
        w->tree_nodes, (size_t)ncap * sizeof(GuiTreeNode));
    if (!nn) exit(1);
    w->tree_nodes = nn;
    w->tree_cap = ncap;
    if (parent_id > 0) parent = gui_tree_find_node(w, parent_id);
  }
  int32_t nid = w->tree_next_id++;
  GuiTreeNode* tn = &w->tree_nodes[w->tree_len++];
  memset(tn, 0, sizeof(*tn));
  tn->id = nid;
  tn->parent_id = parent ? parent->id : 0;
  tn->text = gui_strdup(text ? text : "");
  tn->expanded = 0;
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* wt = gui_utf8_to_wide(tn->text);
    TVINSERTSTRUCTW tvis;
    memset(&tvis, 0, sizeof(tvis));
    tvis.hParent = (parent && parent->hitem) ? parent->hitem : TVI_ROOT;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM;
    tvis.item.pszText = wt;
    tvis.item.lParam = (LPARAM)nid;
    win->suppress_events++;
    tn->hitem = (HTREEITEM)SendMessageW(w->hwnd, TVM_INSERTITEMW, 0,
                                        (LPARAM)&tvis);
    win->suppress_events--;
    mylang_free(wt);
  }
#endif
  return nid;
}

static int32_t gui_tree_is_descendant_or_self(GuiWidget* w, int32_t node_id,
                                              int32_t target_id) {
  int32_t cur = node_id;
  int32_t guard = w->tree_len + 2;
  while (cur > 0 && guard-- > 0) {
    if (cur == target_id) return 1;
    GuiTreeNode* tn = gui_tree_find_node(w, cur);
    if (!tn) break;
    cur = tn->parent_id;
  }
  return 0;
}

void mylang_gui_tree_remove_node(void* wp, int32_t id, int32_t node_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_TREEVIEW || node_id <= 0) return;
  GuiTreeNode* target = gui_tree_find_node(w, node_id);
  if (!target) return;
#ifdef _WIN32
  if (w->hwnd && target->hitem) {
    win->suppress_events++;
    SendMessageW(w->hwnd, TVM_DELETEITEM, 0, (LPARAM)target->hitem);
    win->suppress_events--;
  }
#endif
  if (w->selected > 0 &&
      gui_tree_is_descendant_or_self(w, w->selected, node_id)) {
    w->selected = -1;
#ifdef _WIN32
    if (w->hwnd) {
      win->suppress_events++;
      SendMessageW(w->hwnd, TVM_SELECTITEM, TVGN_CARET, 0);
      win->suppress_events--;
    }
#endif
  }
  /* Compact out node_id and all descendants. */
  uint8_t* remove_mask = (uint8_t*)mylang_calloc((size_t)w->tree_len, 1);
  if (!remove_mask) exit(1);
  for (int32_t i = 0; i < w->tree_len; ++i) {
    if (gui_tree_is_descendant_or_self(w, w->tree_nodes[i].id, node_id)) {
      remove_mask[i] = 1;
    }
  }
  int32_t dst = 0;
  for (int32_t i = 0; i < w->tree_len; ++i) {
    if (remove_mask[i]) {
      mylang_free(w->tree_nodes[i].text);
    } else {
      if (dst != i) w->tree_nodes[dst] = w->tree_nodes[i];
      dst++;
    }
  }
  w->tree_len = dst;
  mylang_free(remove_mask);
}

char* mylang_gui_tree_node_text(void* wp, int32_t id, int32_t node_id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  if (!tn) return gui_strdup("");
  return gui_strdup(tn->text ? tn->text : "");
}

void mylang_gui_tree_set_node_text(void* wp, int32_t id, int32_t node_id,
                                   const char* text) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  if (!tn) return;
  mylang_free(tn->text);
  tn->text = gui_strdup(text ? text : "");
#ifdef _WIN32
  if (w->hwnd && tn->hitem) {
    wchar_t* wt = gui_utf8_to_wide(tn->text);
    TVITEMW tvi;
    memset(&tvi, 0, sizeof(tvi));
    tvi.mask = TVIF_TEXT;
    tvi.hItem = tn->hitem;
    tvi.pszText = wt;
    SendMessageW(w->hwnd, TVM_SETITEMW, 0, (LPARAM)&tvi);
    mylang_free(wt);
  }
#endif
}

int32_t mylang_gui_tree_node_parent(void* wp, int32_t id, int32_t node_id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  return tn ? tn->parent_id : -1;
}

int32_t mylang_gui_tree_node_child_count(void* wp, int32_t id,
                                         int32_t node_id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || w->kind != GUI_W_TREEVIEW || node_id < 0) return 0;
  int32_t count = 0;
  for (int32_t i = 0; i < w->tree_len; ++i) {
    if (w->tree_nodes[i].parent_id == node_id) count++;
  }
  return count;
}

void mylang_gui_tree_expand(void* wp, int32_t id, int32_t node_id,
                            int32_t expanded) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  if (!tn) return;
  tn->expanded = expanded ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd && tn->hitem) {
    win->suppress_events++;
    SendMessageW(w->hwnd, TVM_EXPAND,
                 tn->expanded ? TVE_EXPAND : TVE_COLLAPSE, (LPARAM)tn->hitem);
    win->suppress_events--;
  }
#endif
}

int32_t mylang_gui_tree_is_expanded(void* wp, int32_t id, int32_t node_id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  GuiTreeNode* tn = gui_tree_find_node(w, node_id);
  if (!tn) return 0;
#ifdef _WIN32
  if (w->hwnd && tn->hitem) {
    TVITEMW tvi;
    memset(&tvi, 0, sizeof(tvi));
    tvi.mask = TVIF_STATE;
    tvi.hItem = tn->hitem;
    tvi.stateMask = TVIS_EXPANDED;
    if (SendMessageW(w->hwnd, TVM_GETITEMW, 0, (LPARAM)&tvi)) {
      tn->expanded = (tvi.state & TVIS_EXPANDED) ? 1 : 0;
    }
  }
#endif
  return tn->expanded;
}

int32_t mylang_gui_add_grid(void* wp, int32_t x, int32_t y, int32_t w,
                            int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_GRID, "", x, y, w, h);
  if (!gw) return 0;
  gw->grid_sort_col = -1;
  gw->grid_sort_asc = 1;
#ifdef _WIN32
  gui_create_win32_ctrl(
      win, gw, WC_LISTVIEWW,
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL |
          LVS_SHOWSELALWAYS,
      WS_EX_CLIENTEDGE, gw->h);
  if (gw->hwnd) {
    DWORD ex = LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER;
    SendMessageW(gw->hwnd, LVM_SETEXTENDEDLISTVIEWSTYLE, ex, ex);
    gui_apply_explorer_theme(gw->hwnd);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_grid_add_column(void* wp, int32_t id, const char* title,
                                   int32_t width) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID) return -1;
  if (width <= 0) width = 120;
  if (w->grid_col_len >= w->grid_col_cap) {
    int32_t ncap =
        w->grid_col_cap == 0 ? 4 : (w->grid_col_cap * 1618 + 999) / 1000;
    if (ncap <= w->grid_col_cap) ncap = w->grid_col_cap + 2;
    GuiGridCol* nc = (GuiGridCol*)mylang_realloc(
        w->grid_cols, (size_t)ncap * sizeof(GuiGridCol));
    if (!nc) exit(1);
    w->grid_cols = nc;
    w->grid_col_cap = ncap;
  }
  int32_t col_idx = w->grid_col_len++;
  w->grid_cols[col_idx].title = gui_strdup(title ? title : "");
  w->grid_cols[col_idx].width = width;
  for (int32_t r = 0; r < w->grid_row_len; ++r) {
    char** nc = (char**)mylang_realloc(w->grid_rows[r].cells,
                                       (size_t)w->grid_col_len * sizeof(char*));
    if (!nc) exit(1);
    nc[col_idx] = gui_strdup("");
    w->grid_rows[r].cells = nc;
  }
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* wt = gui_utf8_to_wide(w->grid_cols[col_idx].title);
    LVCOLUMNW lvc;
    memset(&lvc, 0, sizeof(lvc));
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    lvc.pszText = wt;
    lvc.cx = gui_scale(win, width);
    lvc.iSubItem = col_idx;
    SendMessageW(w->hwnd, LVM_INSERTCOLUMNW, (WPARAM)col_idx, (LPARAM)&lvc);
    mylang_free(wt);
  }
#endif
  return col_idx;
}

int32_t mylang_gui_grid_column_count(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return (w && w->kind == GUI_W_GRID) ? w->grid_col_len : 0;
}

void mylang_gui_grid_set_column_width(void* wp, int32_t id, int32_t col,
                                      int32_t width) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID || col < 0 || col >= w->grid_col_len) return;
  if (width < 20) width = 20;
  w->grid_cols[col].width = width;
#ifdef _WIN32
  if (w->hwnd) {
    SendMessageW(w->hwnd, LVM_SETCOLUMNWIDTH, (WPARAM)col,
                 (LPARAM)gui_scale(win, width));
  }
#endif
}

void mylang_gui_grid_set_column_title(void* wp, int32_t id, int32_t col,
                                      const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID || col < 0 || col >= w->grid_col_len) return;
  mylang_free(w->grid_cols[col].title);
  w->grid_cols[col].title = gui_strdup(title ? title : "");
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* wt = gui_utf8_to_wide(w->grid_cols[col].title);
    LVCOLUMNW lvc;
    memset(&lvc, 0, sizeof(lvc));
    lvc.mask = LVCF_TEXT;
    lvc.pszText = wt;
    SendMessageW(w->hwnd, LVM_SETCOLUMNW, (WPARAM)col, (LPARAM)&lvc);
    mylang_free(wt);
  }
#endif
}

int32_t mylang_gui_grid_add_row(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID) return -1;
  if (w->grid_row_len >= w->grid_row_cap) {
    int32_t ncap =
        w->grid_row_cap == 0 ? 8 : (w->grid_row_cap * 1618 + 999) / 1000;
    if (ncap <= w->grid_row_cap) ncap = w->grid_row_cap + 4;
    GuiGridRow* nr = (GuiGridRow*)mylang_realloc(
        w->grid_rows, (size_t)ncap * sizeof(GuiGridRow));
    if (!nr) exit(1);
    w->grid_rows = nr;
    w->grid_row_cap = ncap;
  }
  int32_t row_idx = w->grid_row_len++;
  int32_t ncols = w->grid_col_len;
  char** cells = NULL;
  if (ncols > 0) {
    cells = (char**)mylang_alloc((size_t)ncols * sizeof(char*));
    if (!cells) exit(1);
    for (int32_t c = 0; c < ncols; ++c) cells[c] = gui_strdup("");
  }
  w->grid_rows[row_idx].cells = cells;
#ifdef _WIN32
  if (w->hwnd) {
    LVITEMW lvi;
    memset(&lvi, 0, sizeof(lvi));
    lvi.mask = LVIF_TEXT;
    lvi.iItem = row_idx;
    lvi.iSubItem = 0;
    lvi.pszText = (LPWSTR)L"";
    win->suppress_events++;
    SendMessageW(w->hwnd, LVM_INSERTITEMW, 0, (LPARAM)&lvi);
    win->suppress_events--;
  }
#endif
  return row_idx;
}

void mylang_gui_grid_remove_row(void* wp, int32_t id, int32_t row) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID || row < 0 || row >= w->grid_row_len) return;
  for (int32_t c = 0; c < w->grid_col_len; ++c) {
    mylang_free(w->grid_rows[row].cells[c]);
  }
  mylang_free(w->grid_rows[row].cells);
  for (int32_t r = row + 1; r < w->grid_row_len; ++r) {
    w->grid_rows[r - 1] = w->grid_rows[r];
  }
  w->grid_row_len--;
  if (w->selected == row)
    w->selected = -1;
  else if (w->selected > row)
    w->selected--;
#ifdef _WIN32
  if (w->hwnd) {
    win->suppress_events++;
    SendMessageW(w->hwnd, LVM_DELETEITEM, (WPARAM)row, 0);
    win->suppress_events--;
  }
#endif
}

int32_t mylang_gui_grid_row_count(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return (w && w->kind == GUI_W_GRID) ? w->grid_row_len : 0;
}

char* mylang_gui_grid_get_cell(void* wp, int32_t id, int32_t row, int32_t col) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || w->kind != GUI_W_GRID || row < 0 || row >= w->grid_row_len ||
      col < 0 || col >= w->grid_col_len) {
    return gui_strdup("");
  }
  const char* s = w->grid_rows[row].cells[col];
  return gui_strdup(s ? s : "");
}

void mylang_gui_grid_set_cell(void* wp, int32_t id, int32_t row, int32_t col,
                              const char* text) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || w->kind != GUI_W_GRID || row < 0 || row >= w->grid_row_len ||
      col < 0 || col >= w->grid_col_len) {
    return;
  }
  mylang_free(w->grid_rows[row].cells[col]);
  w->grid_rows[row].cells[col] = gui_strdup(text ? text : "");
#ifdef _WIN32
  if (w->hwnd) {
    wchar_t* wt = gui_utf8_to_wide(w->grid_rows[row].cells[col]);
    LVITEMW lvi;
    memset(&lvi, 0, sizeof(lvi));
    lvi.iSubItem = col;
    lvi.pszText = wt;
    SendMessageW(w->hwnd, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&lvi);
    mylang_free(wt);
  }
#endif
}

static int32_t g_grid_sort_col = 0;
static int32_t g_grid_sort_asc = 1;

static int gui_parse_number(const char* s, double* out) {
  if (!s) return 0;
  while (*s == ' ' || *s == '\t') s++;
  if (*s == '\0') return 0;
  char* end = NULL;
  double v = strtod(s, &end);
  if (!end || end == s) return 0;
  while (*end == ' ' || *end == '\t') end++;
  if (*end != '\0') return 0;
  *out = v;
  return 1;
}

static int gui_stricmp_ascii(const char* a, const char* b) {
  while (*a && *b) {
    unsigned char ca = (unsigned char)*a;
    unsigned char cb = (unsigned char)*b;
    if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
    if (ca != cb) return (int)ca - (int)cb;
    a++;
    b++;
  }
  return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int gui_grid_row_cmp(const void* a, const void* b) {
  const GuiGridRow* ra = (const GuiGridRow*)a;
  const GuiGridRow* rb = (const GuiGridRow*)b;
  const char* sa = ra->cells[g_grid_sort_col] ? ra->cells[g_grid_sort_col] : "";
  const char* sb = rb->cells[g_grid_sort_col] ? rb->cells[g_grid_sort_col] : "";
  double na = 0.0, nb = 0.0;
  int d = 0;
  if (gui_parse_number(sa, &na) && gui_parse_number(sb, &nb)) {
    if (na < nb)
      d = -1;
    else if (na > nb)
      d = 1;
    else
      d = strcmp(sa, sb);
  } else {
    d = gui_stricmp_ascii(sa, sb);
    if (d == 0) d = strcmp(sa, sb);
  }
  return g_grid_sort_asc ? d : -d;
}

#ifdef _WIN32
static void gui_grid_update_header_sort(GuiWidget* w, int32_t sort_col,
                                        int32_t asc) {
  if (!w || !w->hwnd || w->kind != GUI_W_GRID) return;
  HWND hdr = (HWND)SendMessageW(w->hwnd, LVM_GETHEADER, 0, 0);
  if (!hdr) return;
  for (int32_t c = 0; c < w->grid_col_len; ++c) {
    HDITEMW hdi;
    memset(&hdi, 0, sizeof(hdi));
    hdi.mask = HDI_FORMAT;
    if (SendMessageW(hdr, HDM_GETITEMW, (WPARAM)c, (LPARAM)&hdi)) {
      hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
      if (c == sort_col) {
        hdi.fmt |= asc ? HDF_SORTUP : HDF_SORTDOWN;
      }
      SendMessageW(hdr, HDM_SETITEMW, (WPARAM)c, (LPARAM)&hdi);
    }
  }
}
#endif

void mylang_gui_grid_sort(void* wp, int32_t id, int32_t col,
                          int32_t ascending) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || w->kind != GUI_W_GRID || col < 0 || col >= w->grid_col_len) return;
  w->grid_sort_col = col;
  w->grid_sort_asc = ascending ? 1 : 0;
#ifdef _WIN32
  gui_grid_update_header_sort(w, col, w->grid_sort_asc);
#endif
  if (w->grid_row_len <= 1) return;
  g_grid_sort_col = col;
  g_grid_sort_asc = w->grid_sort_asc;
  qsort(w->grid_rows, (size_t)w->grid_row_len, sizeof(GuiGridRow),
        gui_grid_row_cmp);
  w->selected = -1;
#ifdef _WIN32
  if (w->hwnd) {
    win->suppress_events++;
    SendMessageW(w->hwnd, WM_SETREDRAW, FALSE, 0);
    SendMessageW(w->hwnd, LVM_DELETEALLITEMS, 0, 0);
    for (int32_t r = 0; r < w->grid_row_len; ++r) {
      wchar_t* wt0 =
          gui_utf8_to_wide(w->grid_col_len > 0 ? w->grid_rows[r].cells[0] : "");
      LVITEMW lvi;
      memset(&lvi, 0, sizeof(lvi));
      lvi.mask = LVIF_TEXT;
      lvi.iItem = r;
      lvi.iSubItem = 0;
      lvi.pszText = wt0;
      SendMessageW(w->hwnd, LVM_INSERTITEMW, 0, (LPARAM)&lvi);
      mylang_free(wt0);
      for (int32_t c = 1; c < w->grid_col_len; ++c) {
        wchar_t* wtc = gui_utf8_to_wide(w->grid_rows[r].cells[c]);
        LVITEMW sub;
        memset(&sub, 0, sizeof(sub));
        sub.iSubItem = c;
        sub.pszText = wtc;
        SendMessageW(w->hwnd, LVM_SETITEMTEXTW, (WPARAM)r, (LPARAM)&sub);
        mylang_free(wtc);
      }
    }
    SendMessageW(w->hwnd, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(w->hwnd, NULL, TRUE);
    win->suppress_events--;
  }
#endif
}

int32_t mylang_gui_begin_scroll(void* wp, int32_t x, int32_t y, int32_t w,
                                int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (win->in_row) mylang_gui_end_row(wp);
  if (win->active_scroll_id > 0) mylang_gui_end_scroll(wp);
  if (w <= 0) w = 320;
  if (h <= 0) h = 200;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SCROLL, "", x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  if (win->hwnd) {
    DWORD st = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |
               WS_VSCROLL | WS_BORDER;
    if (!gw->visible) st &= ~(DWORD)WS_VISIBLE;
    gw->hwnd = CreateWindowExW(
        WS_EX_CONTROLPARENT, L"MylangScrollPane", L"", st,
        gui_scale(win, gw->x), gui_scale(win, gw->y), gui_scale(win, gw->w),
        gui_scale(win, gw->h), win->hwnd, (HMENU)(intptr_t)gw->id,
        GetModuleHandleW(NULL), NULL);
    if (gw->hwnd && (gw->tab_owner_id > 0 || gw->group_owner_id > 0)) {
      SetWindowPos(gw->hwnd, HWND_TOP, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
  }
#endif
  win->scroll_saved_pad = win->pad;
  win->scroll_saved_cursor_y = win->cursor_y;
  win->active_scroll_id = gw->id;
  win->pad = 10;
  win->cursor_y = 10;
  return gw->id;
}

int32_t mylang_gui_widget_scroll_y(void* wp, int32_t id) {
  GuiWidget* sw = gui_find_widget((MylangGuiWindow*)wp, id);
  return (sw && sw->kind == GUI_W_SCROLL) ? sw->scroll_y : 0;
}

void mylang_gui_widget_set_scroll_y(void* wp, int32_t id, int32_t y,
                                    int32_t fire) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* sw = gui_find_widget(win, id);
  if (!win || !sw || sw->kind != GUI_W_SCROLL) return;
  gui_scroll_recompute_content(win, sw);
  int32_t pane_h = sw->h;
#ifdef _WIN32
  if (sw->hwnd) {
    RECT crc;
    if (GetClientRect(sw->hwnd, &crc)) {
      int32_t ch = gui_unscale(win, crc.bottom - crc.top);
      if (ch > 0) pane_h = ch;
    }
  }
#endif
  int32_t max_scroll = sw->scroll_content_h - pane_h;
  if (max_scroll < 0) max_scroll = 0;
  if (y < 0) y = 0;
  if (y > max_scroll) y = max_scroll;
  sw->scroll_y = y;
#ifdef _WIN32
  if (sw->hwnd) gui_relayout_scroll_children(win, sw);
#endif
  if (fire) gui_ev_push(win, sw->id);
}

int32_t mylang_gui_widget_scroll_content_height(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* sw = gui_find_widget(win, id);
  if (!win || !sw || sw->kind != GUI_W_SCROLL) return 0;
  gui_scroll_recompute_content(win, sw);
  return sw->scroll_content_h;
}

void mylang_gui_widget_set_stretch(void* wp, int32_t id, int32_t stretch) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->stretch = stretch ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd && win->shown) gui_relayout_widgets(win);
#endif
}

int32_t mylang_gui_add_groupbox(void* wp, const char* title, int32_t x,
                                int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_GROUPBOX, title, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"BUTTON",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_GROUPBOX,
                        WS_EX_TRANSPARENT, gw->h);
#endif
  return gw->id;
}

int32_t mylang_gui_begin_group(void* wp, const char* title, int32_t x,
                               int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (win->in_row) mylang_gui_end_row(wp);
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  int32_t init_h = h > 0 ? h : 48;
  int32_t gid = mylang_gui_add_groupbox(wp, title, x, y, w, init_h);
  if (gid <= 0) return 0;
  GuiWidget* gw = gui_find_widget(win, gid);
  if (!gw) return gid;
  win->group_saved_pad = win->pad;
  win->active_group_id = gw->id;
  win->group_auto_h = (h <= 0) ? 1 : 0;
  win->pad = gw->x + 12;
  win->cursor_y = gw->y + 22;
  return gid;
}

int32_t mylang_gui_add_tabs(void* wp, int32_t x, int32_t y, int32_t w,
                            int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_TABS, "", x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(
      win, gw, WC_TABCONTROLW,
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, gw->h);
  if (gw->hwnd) {
    WNDPROC prev = (WNDPROC)SetWindowLongPtrW(
        gw->hwnd, GWLP_WNDPROC, (LONG_PTR)mylang_gui_tab_wndproc);
    if (!g_orig_tab_wndproc && prev && prev != mylang_gui_tab_wndproc) {
      g_orig_tab_wndproc = prev;
    }
  }
#endif
  return gw->id;
}

#include <time.h>

int32_t mylang_gui_add_datepicker(void* wp, const char* date_str, int32_t x,
                                  int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  int yy = 2026, mm = 1, dd = 1;
  if (!gui_parse_iso_date(date_str, &yy, &mm, &dd)) {
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    yy = (int)st.wYear;
    mm = (int)st.wMonth;
    dd = (int)st.wDay;
#else
    time_t now = time(NULL);
    struct tm* lt = localtime(&now);
    if (lt) {
      yy = lt->tm_year + 1900;
      mm = lt->tm_mon + 1;
      dd = lt->tm_mday;
    }
#endif
  }
  char iso[32];
  snprintf(iso, sizeof(iso), "%04d-%02d-%02d", yy, mm, dd);
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_DATEPICKER, iso, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, DATETIMEPICK_CLASSW,
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                            DTS_SHORTDATECENTURYFORMAT,
                        0, gw->h);
  if (gw->hwnd) {
    SYSTEMTIME st;
    memset(&st, 0, sizeof(st));
    st.wYear = (WORD)yy;
    st.wMonth = (WORD)mm;
    st.wDay = (WORD)dd;
    win->suppress_events++;
    SendMessageW(gw->hwnd, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&st);
    win->suppress_events--;
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_splitter(void* wp, int32_t vertical, int32_t pos,
                                int32_t min_first, int32_t min_second,
                                int32_t x, int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SPLITTER, "", x, y, w, h);
  if (!gw) return 0;
  gw->split_vertical = vertical ? 1 : 0;
  gw->min_val = min_first > 0 ? min_first : 60;
  gw->max_val = min_second > 0 ? min_second : 60;
  int32_t span = gw->split_vertical ? gw->w : gw->h;
  gw->split_last_span = span;
  int32_t init_pos = pos > 0 ? pos : (span / 3);
  init_pos = gui_clamp_split_pos(gw, init_pos, span);
  gw->value = init_pos;
  gw->split_init_pos = init_pos;
#ifdef _WIN32
  if (win->hwnd) {
    HWND parent_hwnd = win->hwnd;
    if (gw->scroll_owner_id > 0) {
      GuiWidget* sp_owner = gui_find_widget(win, gw->scroll_owner_id);
      if (sp_owner && sp_owner->hwnd) parent_hwnd = sp_owner->hwnd;
    }
    DWORD st = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS;
    if (!gw->visible) st &= ~(DWORD)WS_VISIBLE;
    int32_t bx = gw->split_vertical ? (gw->x + init_pos) : gw->x;
    int32_t by = gw->split_vertical ? gw->y : (gw->y + init_pos);
    int32_t bw = gw->split_vertical ? GUI_SPLIT_BAR : gw->w;
    int32_t bh = gw->split_vertical ? gw->h : GUI_SPLIT_BAR;
    gw->hwnd = CreateWindowExW(
        0, L"MylangSplitterBar", L"", st,
        gui_scale(win, bx), gui_scale(win, by), gui_scale(win, bw),
        gui_scale(win, bh), parent_hwnd, (HMENU)(intptr_t)gw->id,
        GetModuleHandleW(NULL), NULL);
  }
#endif
  return gw->id;
}

void mylang_gui_tab_attach(void* wp, int32_t tab_id, int32_t page_idx,
                           int32_t child_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* tw = gui_find_widget(win, tab_id);
  GuiWidget* cw = gui_find_widget(win, child_id);
  if (!tw || !cw || tw->kind != GUI_W_TABS || cw->id == tw->id) return;
  cw->tab_owner_id = tw->id;
  cw->tab_page = page_idx;
  int32_t vis = (page_idx == tw->selected) ? 1 : 0;
  cw->visible = vis;
#ifdef _WIN32
  if (cw->hwnd) {
    SetWindowPos(cw->hwnd, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ShowWindow(cw->hwnd, vis ? SW_SHOW : SW_HIDE);
  }
#endif
}

void mylang_gui_widget_set_stretch_h(void* wp, int32_t id, int32_t stretch_h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->stretch_h = stretch_h ? 1 : 0;
#ifdef _WIN32
  if (win->hwnd && win->shown) gui_relayout_widgets(win);
#endif
}

void mylang_gui_widget_set_font_ex(void* wp, int32_t id, const char* family,
                                   int32_t size, int32_t bold, int32_t italic) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->font_size = size > 0 ? size : 0;
  w->font_bold = bold ? 1 : 0;
  w->font_italic = italic ? 1 : 0;
  mylang_free(w->font_family);
  w->font_family = (family && family[0]) ? gui_strdup(family) : NULL;
  int has_fam = (w->font_family && w->font_family[0]) ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->font_size == 0 && !w->font_bold && !w->font_italic && !has_fam) {
      if (w->custom_font) {
        DeleteObject(w->custom_font);
        w->custom_font = NULL;
      }
      if (win->font) {
        SendMessageW(w->hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
      }
    } else {
      LOGFONTW lf;
      memset(&lf, 0, sizeof(lf));
      if (!win->font || GetObjectW(win->font, sizeof(lf), &lf) == 0) {
        lf.lfHeight = -MulDiv(9, (int)win->dpi, 72);
        lf.lfWeight = FW_NORMAL;
        wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
      }
      if (has_fam) {
        const char* fsrc = w->font_family;
        if (strcmp(fsrc, "monospace") == 0 || strcmp(fsrc, "Monospace") == 0) {
          fsrc = "Consolas";
        }
        wchar_t* wfam = gui_utf8_to_wide(fsrc);
        wcsncpy(lf.lfFaceName, wfam, LF_FACESIZE - 1);
        lf.lfFaceName[LF_FACESIZE - 1] = L'\0';
        mylang_free(wfam);
      }
      if (w->font_size > 0) {
        lf.lfHeight = -MulDiv(w->font_size, (int)win->dpi, 72);
      }
      if (w->font_bold) lf.lfWeight = FW_BOLD;
      lf.lfItalic = w->font_italic ? TRUE : FALSE;
      HFONT hf = CreateFontIndirectW(&lf);
      if (hf) {
        if (w->custom_font) DeleteObject(w->custom_font);
        w->custom_font = hf;
        SendMessageW(w->hwnd, WM_SETFONT, (WPARAM)hf, TRUE);
      }
    }
    InvalidateRect(w->hwnd, NULL, TRUE);
  }
#else
  (void)has_fam;
#endif
}

void mylang_gui_widget_set_font(void* wp, int32_t id, int32_t size,
                                int32_t bold, int32_t italic) {
  mylang_gui_widget_set_font_ex(wp, id, "", size, bold, italic);
}

char* mylang_gui_widget_font_family(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return gui_strdup((w && w->font_family) ? w->font_family : "");
}

void mylang_gui_widget_set_readonly(void* wp, int32_t id, int32_t ro) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->readonly = ro ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd && (w->kind == GUI_W_INPUT || w->kind == GUI_W_TEXTAREA)) {
    SendMessageW(w->hwnd, EM_SETREADONLY, (WPARAM)(w->readonly ? TRUE : FALSE),
                 0);
  }
#endif
}

int32_t mylang_gui_widget_is_readonly(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->readonly : 0;
}

void mylang_gui_widget_set_password(void* wp, int32_t id, int32_t pw) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->password = pw ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_INPUT) {
    SendMessageW(w->hwnd, EM_SETPASSWORDCHAR, (WPARAM)(w->password ? 0x25CF : 0),
                 0);
    InvalidateRect(w->hwnd, NULL, TRUE);
  }
#endif
}

int32_t mylang_gui_widget_is_password(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->password : 0;
}

void mylang_gui_widget_set_color(void* wp, int32_t id, const char* color) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  uint32_t rgb = 0;
  if (gui_parse_color(color, &rgb)) {
    w->has_text_color = 1;
    w->text_color_rgb = rgb;
  } else {
    w->has_text_color = 0;
    w->text_color_rgb = 0;
  }
#ifdef _WIN32
  if (w->hwnd) {
    InvalidateRect(w->hwnd, NULL, TRUE);
  }
#endif
}

int32_t mylang_gui_widget_font_size(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->font_size : 0;
}

char* mylang_gui_widget_color(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || !w->has_text_color) return gui_strdup("");
  char buf[16];
  snprintf(buf, sizeof(buf), "#%06X", (unsigned)(w->text_color_rgb & 0xFFFFFFu));
  return gui_strdup(buf);
}
