/* Win32 window procedures and subclass hooks (included by mylang_gui.c). */

#ifdef _WIN32
static GuiWidget* gui_find_by_hwnd(MylangGuiWindow* win, HWND h) {
  if (!win || !h) return NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    if (win->widgets[i].hwnd == h) return &win->widgets[i];
  }
  return NULL;
}

static int g_gui_class_registered = 0;
static int g_gui_comctl_init = 0;
static int g_gui_open_windows = 0;

static LRESULT CALLBACK mylang_gui_wndproc(HWND hwnd, UINT msg, WPARAM wp,
                                           LPARAM lp) {
  MylangGuiWindow* win =
      (MylangGuiWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  if (msg == WM_COMMAND && win) {
    if (win->suppress_events) return 0;
    int32_t id = (int32_t)LOWORD(wp);
    int32_t code = (int32_t)HIWORD(wp);
    if (lp == 0 && id >= 100) {
      /* Menu item or accelerator command. */
      GuiMenuItem* mi = gui_find_menu_item(win, id);
      if (mi && !mi->enabled) return 0;
      gui_ev_push(win, id);
      return 0;
    }
    GuiWidget* w = gui_find_widget(win, id);
    if (w) {
      if (w->kind == GUI_W_BUTTON && code == BN_CLICKED) {
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_CHECKBOX && code == BN_CLICKED) {
        LRESULT st = SendMessageW(w->hwnd, BM_GETCHECK, 0, 0);
        w->checked = (st == BST_CHECKED) ? 1 : 0;
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_RADIO && code == BN_CLICKED) {
        LRESULT st = SendMessageW(w->hwnd, BM_GETCHECK, 0, 0);
        w->checked = (st == BST_CHECKED) ? 1 : 0;
        if (w->checked) gui_uncheck_radio_siblings(win, w->radio_group, w->id);
        gui_ev_push(win, id);
      } else if ((w->kind == GUI_W_INPUT || w->kind == GUI_W_TEXTAREA) &&
                 code == EN_CHANGE) {
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_SELECT && code == CBN_SELCHANGE) {
        w->selected = (int32_t)SendMessageW(w->hwnd, CB_GETCURSEL, 0, 0);
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_LISTBOX && code == LBN_SELCHANGE) {
        w->selected = (int32_t)SendMessageW(w->hwnd, LB_GETCURSEL, 0, 0);
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_LISTBOX && code == LBN_DBLCLK) {
        w->selected = (int32_t)SendMessageW(w->hwnd, LB_GETCURSEL, 0, 0);
        gui_ev_push_ex(win, id, GUI_EVK_DBLCLICK);
      } else if (w->kind == GUI_W_CUSTOM) {
        gui_ev_push_custom(win, id, GUI_EVK_CUSTOM_NOTIFY, code, (int64_t)wp,
                           (int64_t)lp);
      }
    }
    return 0;
  }
  if (msg == WM_HSCROLL && win) {
    if (win->suppress_events) return 0;
    GuiWidget* w = gui_find_by_hwnd(win, (HWND)lp);
    if (w && w->kind == GUI_W_SLIDER) {
      w->value = (int32_t)SendMessageW(w->hwnd, TBM_GETPOS, 0, 0);
      gui_ev_push(win, w->id);
    }
    return 0;
  }
  if (msg == WM_NOTIFY && win) {
    if (win->suppress_events) return 0;
    NMHDR* hdr = (NMHDR*)lp;
    if (!hdr) return 0;
    if (win->tooltip_hwnd && hdr->hwndFrom == win->tooltip_hwnd &&
        hdr->code == (UINT)TTN_SHOW) {
      if (win->custom_tooltip_hwnd) {
        SendMessageW(win->custom_tooltip_hwnd, TTM_POP, 0, 0);
      }
      return 0;
    }
    if (win->custom_tooltip_hwnd && hdr->hwndFrom == win->custom_tooltip_hwnd &&
        hdr->code == (UINT)TTN_SHOW) {
      if (win->tooltip_hwnd) {
        SendMessageW(win->tooltip_hwnd, TTM_POP, 0, 0);
      }
      GuiWidget* cw = gui_find_by_hwnd(win, (HWND)hdr->idFrom);
      if (cw) {
        COLORREF fg = cw->has_tip_fg
                          ? RGB((cw->tip_fg_rgb >> 16) & 0xFF,
                                (cw->tip_fg_rgb >> 8) & 0xFF,
                                cw->tip_fg_rgb & 0xFF)
                          : GetSysColor(COLOR_INFOTEXT);
        COLORREF bg = cw->has_tip_bg
                          ? RGB((cw->tip_bg_rgb >> 16) & 0xFF,
                                (cw->tip_bg_rgb >> 8) & 0xFF,
                                cw->tip_bg_rgb & 0xFF)
                          : GetSysColor(COLOR_INFOBK);
        SendMessageW(win->custom_tooltip_hwnd, TTM_SETTIPTEXTCOLOR, (WPARAM)fg,
                     0);
        SendMessageW(win->custom_tooltip_hwnd, TTM_SETTIPBKCOLOR, (WPARAM)bg,
                     0);
      }
      return 0;
    }
    GuiWidget* w = gui_find_by_hwnd(win, hdr->hwndFrom);
    if (!w) return 0;
    if (w->kind == GUI_W_TREEVIEW) {
      if (hdr->code == TVN_SELCHANGEDW) {
        NMTREEVIEWW* nmtv = (NMTREEVIEWW*)lp;
        int32_t nid = (int32_t)nmtv->itemNew.lParam;
        w->selected = nid > 0 ? nid : -1;
        gui_ev_push(win, w->id);
      } else if (hdr->code == TVN_ITEMEXPANDEDW) {
        NMTREEVIEWW* nmtv = (NMTREEVIEWW*)lp;
        int32_t nid = (int32_t)nmtv->itemNew.lParam;
        GuiTreeNode* tn = gui_tree_find_node(w, nid);
        if (tn) {
          tn->expanded = (nmtv->action == TVE_EXPAND) ? 1 : 0;
        }
      } else if (hdr->code == NM_DBLCLK) {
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
        }
        gui_ev_push_ex(win, w->id, GUI_EVK_DBLCLICK);
      }
    } else if (w->kind == GUI_W_GRID) {
      if (hdr->code == LVN_ITEMCHANGED) {
        NMLISTVIEW* nmlv = (NMLISTVIEW*)lp;
        if ((nmlv->uChanged & LVIF_STATE) &&
            ((nmlv->uNewState ^ nmlv->uOldState) & LVIS_SELECTED)) {
          int32_t sel = (int32_t)SendMessageW(w->hwnd, LVM_GETNEXTITEM,
                                              (WPARAM)-1, LVNI_SELECTED);
          w->selected = sel;
          if (nmlv->uNewState & LVIS_SELECTED) {
            gui_ev_push(win, w->id);
          }
        }
      } else if (hdr->code == NM_DBLCLK) {
        NMITEMACTIVATE* nmia = (NMITEMACTIVATE*)lp;
        if (nmia->iItem >= 0) w->selected = nmia->iItem;
        gui_ev_push_ex(win, w->id, GUI_EVK_DBLCLICK);
      } else if (hdr->code == LVN_COLUMNCLICK) {
        NMLISTVIEW* nmlv = (NMLISTVIEW*)lp;
        int32_t col = nmlv->iSubItem;
        int32_t asc = (w->grid_sort_col == col) ? !w->grid_sort_asc : 1;
        mylang_gui_grid_sort(win, w->id, col, asc);
      }
    } else if (w->kind == GUI_W_TABS) {
      if (hdr->code == TCN_SELCHANGE) {
        int32_t sel = (int32_t)SendMessageW(w->hwnd, TCM_GETCURSEL, 0, 0);
        w->selected = sel;
        gui_sync_tab_visibility(win, w);
        gui_ev_push(win, w->id);
      }
    } else if (w->kind == GUI_W_DATEPICKER) {
      if (hdr->code == DTN_DATETIMECHANGE) {
        NMDATETIMECHANGE* dtc = (NMDATETIMECHANGE*)lp;
        if (dtc && dtc->dwFlags == GDT_VALID) {
          char buf[32];
          snprintf(buf, sizeof(buf), "%04u-%02u-%02u",
                   (unsigned)dtc->st.wYear, (unsigned)dtc->st.wMonth,
                   (unsigned)dtc->st.wDay);
          if (!w->text || strcmp(w->text, buf) != 0) {
            mylang_free(w->text);
            w->text = gui_strdup(buf);
            gui_ev_push(win, w->id);
          }
        }
      }
    } else if (w->kind == GUI_W_CUSTOM) {
      gui_ev_push_custom(win, w->id, GUI_EVK_CUSTOM_NOTIFY, (int32_t)hdr->code,
                         (int64_t)wp, (int64_t)lp);
    }
    return 0;
  }
  if (msg == WM_TIMER && win) {
    int32_t tid = (int32_t)wp;
    GuiTimer* tm = gui_find_timer(win, tid);
    if (tm && tm->active) {
      if (tm->oneshot) {
        tm->active = 0;
        KillTimer(hwnd, (UINT_PTR)tid);
      }
      gui_ev_push_ex(win, tid, GUI_EVK_TIMER);
    }
    return 0;
  }
  if (msg == WM_GETMINMAXINFO && win &&
      (win->min_width > 0 || win->min_height > 0)) {
    MINMAXINFO* mmi = (MINMAXINFO*)lp;
    DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
    DWORD ex_style = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    BOOL has_menu = win->hmenu != NULL ? TRUE : FALSE;
    RECT wr = {0, 0, gui_scale(win, win->min_width > 0 ? win->min_width : 120),
               gui_scale(win, win->min_height > 0 ? win->min_height : 80)};
    if (g_pfn_adjust_rect_for_dpi) {
      g_pfn_adjust_rect_for_dpi(&wr, style, has_menu, ex_style, win->dpi);
    } else {
      AdjustWindowRectEx(&wr, style, has_menu, ex_style);
    }
    if (win->min_width > 0) mmi->ptMinTrackSize.x = wr.right - wr.left;
    if (win->min_height > 0) mmi->ptMinTrackSize.y = wr.bottom - wr.top;
    return 0;
  }
  if (msg == WM_SIZE && win && wp != SIZE_MINIMIZED) {
    int32_t cw = gui_unscale(win, (int32_t)LOWORD(lp));
    int32_t ch = gui_unscale(win, (int32_t)HIWORD(lp));
    if (cw > 0) win->width = cw;
    if (ch > 0) win->height = ch;
    gui_relayout_widgets(win);
    if (win->has_resize_handler && win->shown) {
      gui_ev_push_ex(win, GUI_EV_RESIZE, GUI_EVK_RESIZE);
    }
    return 0;
  }
  if (msg == WM_DPICHANGED && win) {
    UINT new_dpi = HIWORD(wp);
    if (new_dpi >= 48) {
      win->dpi = new_dpi;
      if (win->font && win->font_owned) {
        DeleteObject(win->font);
        win->font = NULL;
      }
      win->font = gui_create_font_for_dpi(win->dpi, &win->font_owned);
      for (int32_t i = 0; i < win->w_len; ++i) {
        GuiWidget* gw = &win->widgets[i];
        if (!gw->hwnd) continue;
        int has_fam = (gw->font_family && gw->font_family[0]) ? 1 : 0;
        if (gw->font_size > 0 || gw->font_bold || gw->font_italic || has_fam) {
          LOGFONTW lf;
          memset(&lf, 0, sizeof(lf));
          if (!win->font || GetObjectW(win->font, sizeof(lf), &lf) == 0) {
            lf.lfHeight = -MulDiv(9, (int)win->dpi, 72);
            lf.lfWeight = FW_NORMAL;
            wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
          }
          if (has_fam) {
            const char* fsrc = gw->font_family;
            if (strcmp(fsrc, "monospace") == 0 || strcmp(fsrc, "Monospace") == 0) {
              fsrc = "Consolas";
            }
            wchar_t* wfam = gui_utf8_to_wide(fsrc);
            wcsncpy(lf.lfFaceName, wfam, LF_FACESIZE - 1);
            lf.lfFaceName[LF_FACESIZE - 1] = L'\0';
            mylang_free(wfam);
          }
          if (gw->font_size > 0) {
            lf.lfHeight = -MulDiv(gw->font_size, (int)win->dpi, 72);
          }
          if (gw->font_bold) lf.lfWeight = FW_BOLD;
          lf.lfItalic = gw->font_italic ? TRUE : FALSE;
          HFONT hf = CreateFontIndirectW(&lf);
          if (hf) {
            if (gw->custom_font) DeleteObject(gw->custom_font);
            gw->custom_font = hf;
            SendMessageW(gw->hwnd, WM_SETFONT, (WPARAM)hf, TRUE);
          }
        } else if (win->font) {
          SendMessageW(gw->hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
        }
        if (gw->kind == GUI_W_GRID) {
          for (int32_t c = 0; c < gw->grid_col_len; ++c) {
            SendMessageW(gw->hwnd, LVM_SETCOLUMNWIDTH, (WPARAM)c,
                         (LPARAM)gui_scale(win, gw->grid_cols[c].width));
          }
        }
      }
      if (win->status_hwnd && win->font) {
        SendMessageW(win->status_hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
      }
      if (win->custom_tooltip_hwnd) {
        if (win->font) {
          SendMessageW(win->custom_tooltip_hwnd, WM_SETFONT, (WPARAM)win->font,
                       TRUE);
        }
        RECT tm = {gui_scale(win, 6), gui_scale(win, 4), gui_scale(win, 6),
                   gui_scale(win, 4)};
        SendMessageW(win->custom_tooltip_hwnd, TTM_SETMARGIN, 0, (LPARAM)&tm);
        SendMessageW(win->custom_tooltip_hwnd, TTM_SETMAXTIPWIDTH, 0,
                     (LPARAM)gui_scale(win, 320));
      }
      if (win->tooltip_hwnd) {
        if (win->font) {
          SendMessageW(win->tooltip_hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
        }
        SendMessageW(win->tooltip_hwnd, TTM_SETMAXTIPWIDTH, 0,
                     (LPARAM)gui_scale(win, 320));
      }
    }
    const RECT* r = (const RECT*)lp;
    if (r) {
      SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left,
                   r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    gui_relayout_widgets(win);
    for (int32_t i = 0; i < win->w_len; ++i) {
      if (win->widgets[i].kind == GUI_W_CANVAS && win->widgets[i].hwnd) {
        InvalidateRect(win->widgets[i].hwnd, NULL, FALSE);
      } else if (win->widgets[i].kind == GUI_W_HTML && win->widgets[i].hwnd) {
        InvalidateRect(win->widgets[i].hwnd, NULL, FALSE);
      }
    }
    return 0;
  }
  if (msg == WM_CONTEXTMENU && win) {
    GuiWidget* cw = gui_find_by_hwnd(win, (HWND)wp);
    if (cw && cw->hctx_menu) {
      int sx = (int)(short)LOWORD(lp);
      int sy = (int)(short)HIWORD(lp);
      if (sx == -1 && sy == -1) {
        RECT wr;
        GetWindowRect(cw->hwnd, &wr);
        sx = (wr.left + wr.right) / 2;
        sy = (wr.top + wr.bottom) / 2;
      } else if (cw->kind == GUI_W_TREEVIEW) {
        POINT pt = {sx, sy};
        ScreenToClient(cw->hwnd, &pt);
        TVHITTESTINFO ht;
        memset(&ht, 0, sizeof(ht));
        ht.pt = pt;
        HTREEITEM hhit =
            (HTREEITEM)SendMessageW(cw->hwnd, TVM_HITTEST, 0, (LPARAM)&ht);
        if (hhit) {
          TreeView_SelectItem(cw->hwnd, hhit);
          for (int32_t j = 0; j < cw->tree_len; ++j) {
            if (cw->tree_nodes[j].hitem == hhit) {
              cw->selected = cw->tree_nodes[j].id;
              break;
            }
          }
        }
      } else if (cw->kind == GUI_W_GRID) {
        int sel = (int)SendMessageW(cw->hwnd, LVM_GETNEXTITEM, (WPARAM)-1,
                                    LVNI_SELECTED);
        cw->selected = sel;
      } else if (cw->kind == GUI_W_LISTBOX) {
        int sel = (int)SendMessageW(cw->hwnd, LB_GETCURSEL, 0, 0);
        cw->selected = (sel == LB_ERR) ? -1 : sel;
      }
      SetForegroundWindow(hwnd);
      int cmd = TrackPopupMenu(
          cw->hctx_menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, sx, sy,
          0, hwnd, NULL);
      if (cmd >= 100) {
        gui_ev_push(win, (int32_t)cmd);
      }
      return 0;
    }
  }
  if (msg == WM_ERASEBKGND && win && win->has_theme_colors &&
      win->theme_bg_brush) {
    HDC hdc = (HDC)wp;
    RECT rc;
    GetClientRect(hwnd, &rc);
    FillRect(hdc, &rc, win->theme_bg_brush);
    return 1;
  }
  if ((msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) && win &&
      win->has_theme_colors && win->theme_surface_brush) {
    HDC hdc = (HDC)wp;
    GuiWidget* cw = gui_find_by_hwnd(win, (HWND)lp);
    COLORREF surf_cr =
        RGB((win->theme_surface_rgb >> 16) & 0xFF,
            (win->theme_surface_rgb >> 8) & 0xFF,
            win->theme_surface_rgb & 0xFF);
    COLORREF txt_cr =
        RGB((win->theme_text_rgb >> 16) & 0xFF,
            (win->theme_text_rgb >> 8) & 0xFF, win->theme_text_rgb & 0xFF);
    SetBkMode(hdc, OPAQUE);
    SetBkColor(hdc, surf_cr);
    if (cw && cw->has_text_color) {
      uint32_t c = cw->text_color_rgb;
      SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
    } else {
      SetTextColor(hdc, txt_cr);
    }
    return (LRESULT)win->theme_surface_brush;
  }
  if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
    HDC hdc = (HDC)wp;
    if (win) {
      GuiWidget* cw = gui_find_by_hwnd(win, (HWND)lp);
      if (win->has_theme_colors && win->theme_bg_brush &&
          win->theme_surface_brush) {
        COLORREF bg_cr =
            RGB((win->theme_bg_rgb >> 16) & 0xFF,
                (win->theme_bg_rgb >> 8) & 0xFF, win->theme_bg_rgb & 0xFF);
        COLORREF surf_cr =
            RGB((win->theme_surface_rgb >> 16) & 0xFF,
                (win->theme_surface_rgb >> 8) & 0xFF,
                win->theme_surface_rgb & 0xFF);
        COLORREF txt_cr =
            RGB((win->theme_text_rgb >> 16) & 0xFF,
                (win->theme_text_rgb >> 8) & 0xFF, win->theme_text_rgb & 0xFF);
        if (cw && (cw->kind == GUI_W_TEXTAREA || cw->kind == GUI_W_INPUT)) {
          SetBkMode(hdc, OPAQUE);
          SetBkColor(hdc, surf_cr);
          if (cw->has_text_color) {
            uint32_t c = cw->text_color_rgb;
            SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
          } else {
            SetTextColor(hdc, txt_cr);
          }
          return (LRESULT)win->theme_surface_brush;
        }
        SetBkMode(hdc, OPAQUE);
        SetBkColor(hdc, bg_cr);
        if (cw && cw->has_text_color) {
          uint32_t c = cw->text_color_rgb;
          SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
        } else {
          SetTextColor(hdc, txt_cr);
        }
        return (LRESULT)win->theme_bg_brush;
      }
      if (cw && (cw->kind == GUI_W_TEXTAREA || cw->kind == GUI_W_INPUT)) {
        SetBkMode(hdc, OPAQUE);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        if (cw->has_text_color) {
          uint32_t c = cw->text_color_rgb;
          SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
        }
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
      }
      SetBkMode(hdc, TRANSPARENT);
      if (cw && cw->has_text_color) {
        uint32_t c = cw->text_color_rgb;
        SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
      }
      if (cw && (cw->tab_owner_id > 0 || cw->scroll_owner_id > 0)) {
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
      }
    } else {
      SetBkMode(hdc, TRANSPARENT);
    }
    return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
  }
  if (msg == GUI_WM_TRAYICON && win) {
    UINT sub = (UINT)(lp & 0xFFFFu);
    if (sub == WM_LBUTTONUP) {
      gui_ev_push_ex(win, GUI_EV_TRAY_CLICK, GUI_EVK_TRAY);
    } else if (sub == WM_LBUTTONDBLCLK) {
      gui_ev_push_ex(win, GUI_EV_TRAY_DBLCLICK, GUI_EVK_TRAY);
    } else if (sub == WM_RBUTTONUP || sub == WM_CONTEXTMENU) {
      if (win->has_tray_rclick_handler) {
        gui_ev_push_ex(win, GUI_EV_TRAY_RCLICK, GUI_EVK_TRAY);
      } else if (win->tray_menu_count > 0) {
        mylang_gui_tray_show_menu(win);
      }
    }
    return 0;
  }
  if (msg == WM_DROPFILES && win) {
    HDROP hdrop = (HDROP)wp;
    UINT count = DragQueryFileW(hdrop, 0xFFFFFFFFu, NULL, 0);
    gui_clear_drop_files(win);
    for (UINT i = 0; i < count; ++i) {
      UINT need = DragQueryFileW(hdrop, i, NULL, 0);
      if (need > 0) {
        wchar_t* wbuf =
            (wchar_t*)mylang_alloc(((size_t)need + 1) * sizeof(wchar_t));
        if (!wbuf) exit(1);
        DragQueryFileW(hdrop, i, wbuf, need + 1);
        char* u8 = gui_wide_to_utf8(wbuf);
        mylang_free(wbuf);
        gui_add_drop_file(win, u8);
        mylang_free(u8);
      }
    }
    DragFinish(hdrop);
    if (win->has_drop_handler && win->drop_len > 0) {
      gui_ev_push_ex(win, GUI_EV_DROP_FILES, GUI_EVK_DROP_FILES);
    }
    return 0;
  }
  if (msg == WM_CLOSE && win) {
    if (win->has_close_handler && !win->force_close) {
      gui_ev_push_ex(win, GUI_EV_CLOSE, GUI_EVK_CLOSE);
      return 0;
    }
    win->closed = 1;
    DestroyWindow(hwnd);
    return 0;
  }
  if (msg == WM_DESTROY) {
    if (win) {
      gui_tray_remove_internal(win);
      for (int32_t i = 0; i < win->t_len; ++i) {
        if (win->timers[i].active) {
          KillTimer(hwnd, (UINT_PTR)win->timers[i].id);
          win->timers[i].active = 0;
        }
      }
      win->closed = 1;
      win->hwnd = NULL;
      win->status_hwnd = NULL;
      win->tooltip_hwnd = NULL;
      win->custom_tooltip_hwnd = NULL;
      win->tooltip_cbsize = 0;
    }
    if (g_gui_open_windows > 0) g_gui_open_windows--;
    if (g_gui_open_windows == 0) PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

static void gui_scroll_apply_delta(MylangGuiWindow* win, GuiWidget* sw,
                                   int32_t new_y) {
  if (!win || !sw || sw->kind != GUI_W_SCROLL || !sw->hwnd) return;
  int32_t pane_h = sw->h;
  RECT crc;
  if (GetClientRect(sw->hwnd, &crc)) {
    int32_t ch = gui_unscale(win, crc.bottom - crc.top);
    if (ch > 0) pane_h = ch;
  }
  int32_t max_scroll = sw->scroll_content_h - pane_h;
  if (max_scroll < 0) max_scroll = 0;
  if (new_y < 0) new_y = 0;
  if (new_y > max_scroll) new_y = max_scroll;
  if (new_y != sw->scroll_y) {
    sw->scroll_y = new_y;
    gui_relayout_scroll_children(win, sw);
    gui_ev_push(win, sw->id);
  }
}

static LRESULT CALLBACK mylang_gui_scroll_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  HWND parent = GetParent(hwnd);
  MylangGuiWindow* win =
      parent ? (MylangGuiWindow*)GetWindowLongPtrW(parent, GWLP_USERDATA)
             : NULL;
  if (msg == WM_COMMAND || msg == WM_NOTIFY || msg == WM_HSCROLL ||
      msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN ||
      msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX ||
      msg == WM_CONTEXTMENU) {
    if (parent) return mylang_gui_wndproc(parent, msg, wp, lp);
  }
  if (msg == WM_ERASEBKGND) {
    HDC hdc = (HDC)wp;
    RECT rc;
    GetClientRect(hwnd, &rc);
    FillRect(hdc, &rc, GetSysColorBrush(COLOR_WINDOW));
    return 1;
  }
  if (msg == WM_VSCROLL && win) {
    GuiWidget* sw = gui_find_by_hwnd(win, hwnd);
    if (sw && sw->kind == GUI_W_SCROLL) {
      SCROLLINFO si;
      memset(&si, 0, sizeof(si));
      si.cbSize = sizeof(si);
      si.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_VERT, &si);
      int32_t ny = sw->scroll_y;
      switch (LOWORD(wp)) {
        case SB_LINEUP:
          ny -= 24;
          break;
        case SB_LINEDOWN:
          ny += 24;
          break;
        case SB_PAGEUP:
          ny -= (int32_t)si.nPage;
          break;
        case SB_PAGEDOWN:
          ny += (int32_t)si.nPage;
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          ny = si.nTrackPos;
          break;
        case SB_TOP:
          ny = 0;
          break;
        case SB_BOTTOM:
          ny = sw->scroll_content_h;
          break;
        default:
          break;
      }
      gui_scroll_apply_delta(win, sw, ny);
      return 0;
    }
  }
  if (msg == WM_MOUSEWHEEL && win) {
    GuiWidget* sw = gui_find_by_hwnd(win, hwnd);
    if (sw && sw->kind == GUI_W_SCROLL) {
      int16_t delta = (int16_t)HIWORD(wp);
      int32_t step = -(int32_t)delta * 36 / 120;
      gui_scroll_apply_delta(win, sw, sw->scroll_y + step);
      return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK mylang_gui_splitter_wndproc(HWND hwnd, UINT msg,
                                                    WPARAM wp, LPARAM lp) {
  HWND parent = GetParent(hwnd);
  MylangGuiWindow* win =
      parent ? (MylangGuiWindow*)GetWindowLongPtrW(parent, GWLP_USERDATA)
             : NULL;
  if (!win && parent) {
    HWND gp = GetParent(parent);
    if (gp) win = (MylangGuiWindow*)GetWindowLongPtrW(gp, GWLP_USERDATA);
  }
  GuiWidget* sw = win ? gui_find_by_hwnd(win, hwnd) : NULL;

  if (msg == WM_SETCURSOR && sw) {
    SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(sw->split_vertical ? 32644 : 32645)));
    return TRUE;
  }
  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (sw && (sw->split_hover || sw->split_dragging)) {
      HBRUSH hb = CreateSolidBrush(sw->split_dragging ? RGB(196, 200, 208)
                                                      : RGB(214, 218, 224));
      FillRect(hdc, &rc, hb);
      DeleteObject(hb);
    } else {
      FillRect(hdc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    }
    /* Subtle 3-dot grip centered on the divider bar. */
    HBRUSH dot_br = GetSysColorBrush(COLOR_BTNSHADOW);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    int d = win ? gui_scale(win, 2) : 2;
    if (d < 2) d = 2;
    int step = d * 3;
    for (int k = -1; k <= 1; ++k) {
      RECT dr;
      if (!sw || sw->split_vertical) {
        dr.left = cx - d / 2;
        dr.top = cy + k * step - d / 2;
      } else {
        dr.left = cx + k * step - d / 2;
        dr.top = cy - d / 2;
      }
      dr.right = dr.left + d;
      dr.bottom = dr.top + d;
      FillRect(hdc, &dr, dot_br);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (msg == WM_MOUSEMOVE && win && sw) {
    if (!sw->split_hover) {
      sw->split_hover = 1;
      TRACKMOUSEEVENT tme;
      tme.cbSize = sizeof(tme);
      tme.dwFlags = TME_LEAVE;
      tme.hwndTrack = hwnd;
      tme.dwHoverTime = 0;
      TrackMouseEvent(&tme);
      InvalidateRect(hwnd, NULL, FALSE);
    }
    if (sw->split_dragging) {
      POINT pt;
      GetCursorPos(&pt);
      int32_t delta_px =
          sw->split_vertical ? (pt.x - sw->split_drag_origin)
                             : (pt.y - sw->split_drag_origin);
      int32_t delta_log = gui_unscale(win, delta_px);
      int32_t span = sw->split_last_span > 0
                         ? sw->split_last_span
                         : (sw->split_vertical ? sw->w : sw->h);
      int32_t new_pos =
          gui_clamp_split_pos(sw, sw->split_drag_start_pos + delta_log, span);
      if (new_pos != sw->value) {
        sw->value = new_pos;
        gui_relayout_widgets(win);
        gui_ev_push_coalesced(win, sw->id);
      }
    }
    return 0;
  }
  if (msg == WM_MOUSELEAVE && sw) {
    sw->split_hover = 0;
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }
  if (msg == WM_LBUTTONDOWN && sw) {
    POINT pt;
    GetCursorPos(&pt);
    sw->split_dragging = 1;
    sw->split_drag_origin = sw->split_vertical ? pt.x : pt.y;
    sw->split_drag_start_pos = sw->value;
    SetCapture(hwnd);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }
  if ((msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED) && sw) {
    if (sw->split_dragging) {
      sw->split_dragging = 0;
      if (msg == WM_LBUTTONUP && GetCapture() == hwnd) ReleaseCapture();
      InvalidateRect(hwnd, NULL, FALSE);
    }
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

static WNDPROC g_orig_tab_wndproc = NULL;

static LRESULT CALLBACK mylang_gui_tab_wndproc(HWND hwnd, UINT msg, WPARAM wp,
                                               LPARAM lp) {
  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_PAINT && g_orig_tab_wndproc) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w > 0 && h > 0) {
      HDC memdc = CreateCompatibleDC(hdc);
      HBITMAP membmp = CreateCompatibleBitmap(hdc, w, h);
      if (memdc && membmp) {
        HGDIOBJ old = SelectObject(memdc, membmp);
        FillRect(memdc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        CallWindowProcW(g_orig_tab_wndproc, hwnd, WM_PRINTCLIENT,
                        (WPARAM)memdc, PRF_CLIENT | PRF_ERASEBKGND);
        BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top,
               ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top, memdc, ps.rcPaint.left,
               ps.rcPaint.top, SRCCOPY);
        SelectObject(memdc, old);
      }
      if (membmp) DeleteObject(membmp);
      if (memdc) DeleteDC(memdc);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  return g_orig_tab_wndproc
             ? CallWindowProcW(g_orig_tab_wndproc, hwnd, msg, wp, lp)
             : DefWindowProcW(hwnd, msg, wp, lp);
}

static WNDPROC g_orig_edit_wndproc = NULL;

static LRESULT CALLBACK mylang_gui_edit_wndproc(HWND hwnd, UINT msg, WPARAM wp,
                                                LPARAM lp) {
  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_SIZE && g_orig_edit_wndproc) {
    LRESULT r = CallWindowProcW(g_orig_edit_wndproc, hwnd, msg, wp, lp);
    InvalidateRect(hwnd, NULL, FALSE);
    return r;
  }
  if (msg == WM_PAINT && g_orig_edit_wndproc) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w > 0 && h > 0) {
      HDC memdc = CreateCompatibleDC(hdc);
      HBITMAP membmp = CreateCompatibleBitmap(hdc, w, h);
      if (memdc && membmp) {
        HGDIOBJ old = SelectObject(memdc, membmp);
        LONG st = GetWindowLongW(hwnd, GWL_STYLE);
        HBRUSH bg = GetSysColorBrush((st & ES_READONLY) ? COLOR_BTNFACE
                                                        : COLOR_WINDOW);
        FillRect(memdc, &rc, bg);
        CallWindowProcW(g_orig_edit_wndproc, hwnd, WM_PRINTCLIENT,
                        (WPARAM)memdc, PRF_CLIENT | PRF_ERASEBKGND);
        int had_focus = (GetFocus() == hwnd) ? 1 : 0;
        if (had_focus) HideCaret(hwnd);
        BitBlt(hdc, 0, 0, w, h, memdc, 0, 0, SRCCOPY);
        if (had_focus) ShowCaret(hwnd);
        SelectObject(memdc, old);
      }
      if (membmp) DeleteObject(membmp);
      if (memdc) DeleteDC(memdc);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  return g_orig_edit_wndproc
             ? CallWindowProcW(g_orig_edit_wndproc, hwnd, msg, wp, lp)
             : DefWindowProcW(hwnd, msg, wp, lp);
}
#endif
