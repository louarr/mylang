/* Portable GUI runtime for mylang (included by mylang_rt.c).
 * - Windows (visible != 0): native Win32 Common Controls v6 window & widgets
 *   (STATIC, BUTTON, CHECKBOX, EDIT, MULTILINE EDIT, COMBOBOX, LISTBOX,
 *    TRACKBAR, PROGRESSBAR, ETCHED SEPARATOR, MessageBox, Open/Save dialogs).
 * - Headless (visible == 0) or non-Windows: in-memory widget tree + event queue.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <commctrl.h>
#include <commdlg.h>
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
#endif

typedef enum {
  GUI_W_LABEL = 1,
  GUI_W_BUTTON = 2,
  GUI_W_INPUT = 3,
  GUI_W_CHECKBOX = 4,
  GUI_W_TEXTAREA = 5,
  GUI_W_SELECT = 6,
  GUI_W_LISTBOX = 7,
  GUI_W_SLIDER = 8,
  GUI_W_PROGRESS = 9,
  GUI_W_SEPARATOR = 10
} GuiWidgetKind;

typedef struct {
  int32_t id;
  GuiWidgetKind kind;
  char* text;
  int32_t checked;
  int32_t enabled;
  int32_t visible;
  int32_t min_val;
  int32_t max_val;
  int32_t value;
  int32_t selected;
  char** items;
  int32_t item_len;
  int32_t item_cap;
  int32_t x, y, w, h;
#ifdef _WIN32
  HWND hwnd;
#endif
} GuiWidget;

typedef struct {
  char* title;
  int32_t width;
  int32_t height;
  int32_t visible;
  int32_t resizable;
  int32_t closed;
  int32_t next_id;
  int32_t pad;
  int32_t gap;
  int32_t cursor_y;
  int32_t in_row;
  int32_t row_x;
  int32_t row_gap;
  int32_t row_max_h;
  GuiWidget* widgets;
  int32_t w_len;
  int32_t w_cap;
  int32_t* ev_queue;
  int32_t ev_head;
  int32_t ev_tail;
  int32_t ev_cap;
#ifdef _WIN32
  HWND hwnd;
  HFONT font;
  int font_owned;
#endif
} MylangGuiWindow;

static char* gui_strdup(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, s, n + 1);
  return out;
}

static void gui_ev_push(MylangGuiWindow* win, int32_t id) {
  if (!win || id <= 0) return;
  int32_t count = win->ev_tail - win->ev_head;
  if (win->ev_tail >= win->ev_cap) {
    if (win->ev_head > 0) {
      if (count > 0) {
        memmove(win->ev_queue, win->ev_queue + win->ev_head,
                (size_t)count * sizeof(int32_t));
      }
      win->ev_head = 0;
      win->ev_tail = count;
    }
    if (win->ev_tail >= win->ev_cap) {
      int32_t ncap = win->ev_cap == 0 ? 16 : (win->ev_cap * 1618 + 999) / 1000;
      if (ncap <= win->ev_cap) ncap = win->ev_cap + 8;
      int32_t* nq = (int32_t*)mylang_realloc(win->ev_queue,
                                             (size_t)ncap * sizeof(int32_t));
      if (!nq) exit(1);
      win->ev_queue = nq;
      win->ev_cap = ncap;
    }
  }
  win->ev_queue[win->ev_tail++] = id;
}

static int32_t gui_ev_pop(MylangGuiWindow* win) {
  if (!win || win->ev_head >= win->ev_tail) return 0;
  int32_t id = win->ev_queue[win->ev_head++];
  if (win->ev_head == win->ev_tail) {
    win->ev_head = 0;
    win->ev_tail = 0;
  }
  return id;
}

static GuiWidget* gui_find_widget(MylangGuiWindow* win, int32_t id) {
  if (!win || id <= 0) return NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    if (win->widgets[i].id == id) return &win->widgets[i];
  }
  return NULL;
}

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

static LRESULT CALLBACK mylang_gui_wndproc(HWND hwnd, UINT msg, WPARAM wp,
                                           LPARAM lp) {
  MylangGuiWindow* win =
      (MylangGuiWindow*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
  if (msg == WM_COMMAND && win) {
    int32_t id = (int32_t)LOWORD(wp);
    int32_t code = (int32_t)HIWORD(wp);
    GuiWidget* w = gui_find_widget(win, id);
    if (w) {
      if (w->kind == GUI_W_BUTTON && code == BN_CLICKED) {
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_CHECKBOX && code == BN_CLICKED) {
        LRESULT st = SendMessageA(w->hwnd, BM_GETCHECK, 0, 0);
        w->checked = (st == BST_CHECKED) ? 1 : 0;
        gui_ev_push(win, id);
      } else if ((w->kind == GUI_W_INPUT || w->kind == GUI_W_TEXTAREA) &&
                 code == EN_CHANGE) {
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_SELECT && code == CBN_SELCHANGE) {
        w->selected = (int32_t)SendMessageA(w->hwnd, CB_GETCURSEL, 0, 0);
        gui_ev_push(win, id);
      } else if (w->kind == GUI_W_LISTBOX && code == LBN_SELCHANGE) {
        w->selected = (int32_t)SendMessageA(w->hwnd, LB_GETCURSEL, 0, 0);
        gui_ev_push(win, id);
      }
    }
    return 0;
  }
  if (msg == WM_HSCROLL && win) {
    GuiWidget* w = gui_find_by_hwnd(win, (HWND)lp);
    if (w && w->kind == GUI_W_SLIDER) {
      w->value = (int32_t)SendMessageA(w->hwnd, TBM_GETPOS, 0, 0);
      gui_ev_push(win, w->id);
    }
    return 0;
  }
  if (msg == WM_CTLCOLORSTATIC) {
    HDC hdc = (HDC)wp;
    SetBkMode(hdc, TRANSPARENT);
    return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
  }
  if (msg == WM_CLOSE && win) {
    win->closed = 1;
    DestroyWindow(hwnd);
    return 0;
  }
  if (msg == WM_DESTROY) {
    if (win) {
      win->closed = 1;
      win->hwnd = NULL;
    }
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}
#endif

void* mylang_gui_window_new(const char* title, int32_t width, int32_t height,
                            int32_t visible, int32_t resizable) {
  MylangGuiWindow* win = (MylangGuiWindow*)mylang_calloc(1, sizeof(*win));
  if (!win) exit(1);
  win->title = gui_strdup(title ? title : "mylang");
  win->width = width > 0 ? width : 480;
  win->height = height > 0 ? height : 320;
  win->visible = visible ? 1 : 0;
  win->resizable = resizable ? 1 : 0;
  win->next_id = 100;
  win->pad = 16;
  win->gap = 10;
  win->cursor_y = 16;

#ifdef _WIN32
  if (win->visible) {
    if (!g_gui_comctl_init) {
      INITCOMMONCONTROLSEX icc;
      icc.dwSize = sizeof(icc);
      icc.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS;
      InitCommonControlsEx(&icc);
      g_gui_comctl_init = 1;
    }
    HINSTANCE hinst = GetModuleHandleA(NULL);
    if (!g_gui_class_registered) {
      WNDCLASSA wc;
      memset(&wc, 0, sizeof(wc));
      wc.lpfnWndProc = mylang_gui_wndproc;
      wc.hInstance = hinst;
      wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
      wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
      wc.lpszClassName = "MylangGuiWindowClass";
      RegisterClassA(&wc);
      g_gui_class_registered = 1;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (win->resizable) style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    win->hwnd = CreateWindowExA(
        WS_EX_CONTROLPARENT, "MylangGuiWindowClass", win->title, style,
        CW_USEDEFAULT, CW_USEDEFAULT, win->width, win->height, NULL, NULL,
        hinst, NULL);
    if (win->hwnd) {
      SetWindowLongPtrA(win->hwnd, GWLP_USERDATA, (LONG_PTR)win);
      NONCLIENTMETRICSA ncm;
      memset(&ncm, 0, sizeof(ncm));
      ncm.cbSize = sizeof(ncm);
      if (SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        win->font = CreateFontIndirectA(&ncm.lfMessageFont);
        win->font_owned = (win->font != NULL);
      }
      if (!win->font) {
        win->font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        win->font_owned = 0;
      }
      ShowWindow(win->hwnd, SW_SHOW);
      UpdateWindow(win->hwnd);
    }
  }
#endif
  return win;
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
  win->row_x = win->pad;
  win->row_gap = gap >= 0 ? gap : win->gap;
  win->row_max_h = 0;
}

void mylang_gui_end_row(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !win->in_row) return;
  win->in_row = 0;
  if (win->row_max_h > 0) {
    win->cursor_y += win->row_max_h + win->gap;
  }
  win->row_max_h = 0;
}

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
  if (x < 0 && y < 0 && win->in_row) {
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
  gw->x = x;
  gw->y = y;
  gw->w = eff_w;
  gw->h = eff_h;
  return gw;
}

#ifdef _WIN32
static void gui_create_win32_ctrl(MylangGuiWindow* win, GuiWidget* gw,
                                  const char* cls, DWORD style, DWORD ex_style,
                                  int32_t win32_h) {
  if (!win->hwnd) return;
  gw->hwnd = CreateWindowExA(
      ex_style, cls, gw->text, style, gw->x, gw->y, gw->w, win32_h, win->hwnd,
      (HMENU)(intptr_t)gw->id, GetModuleHandleA(NULL), NULL);
  if (gw->hwnd && win->font) {
    SendMessageA(gw->hwnd, WM_SETFONT, (WPARAM)win->font, TRUE);
  }
}
#endif

int32_t mylang_gui_add_label(void* wp, const char* text, int32_t x, int32_t y,
                             int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_LABEL, text, x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, "STATIC",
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
  gui_create_win32_ctrl(win, gw, "BUTTON",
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
  gui_create_win32_ctrl(win, gw, "EDIT",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                        WS_EX_CLIENTEDGE, gw->h);
  if (gw->hwnd && placeholder && placeholder[0]) {
    int wlen = MultiByteToWideChar(CP_UTF8, 0, placeholder, -1, NULL, 0);
    if (wlen > 0) {
      wchar_t* wbuf = (wchar_t*)mylang_alloc((size_t)wlen * sizeof(wchar_t));
      if (wbuf) {
        MultiByteToWideChar(CP_UTF8, 0, placeholder, -1, wbuf, wlen);
        SendMessageW(gw->hwnd, EM_SETCUEBANNER, FALSE, (LPARAM)wbuf);
        mylang_free(wbuf);
      }
    }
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
  gui_create_win32_ctrl(win, gw, "EDIT",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                            ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                        WS_EX_CLIENTEDGE, gw->h);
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
  gui_create_win32_ctrl(win, gw, "BUTTON",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0,
                        gw->h);
  if (gw->hwnd && gw->checked) {
    SendMessageA(gw->hwnd, BM_SETCHECK, BST_CHECKED, 0);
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
      win, gw, "COMBOBOX",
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
      win, gw, "LISTBOX",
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
  gui_create_win32_ctrl(win, gw, TRACKBAR_CLASSA,
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ |
                            TBS_AUTOTICKS,
                        0, gw->h);
  if (gw->hwnd) {
    SendMessageA(gw->hwnd, TBM_SETRANGEMIN, FALSE, (LPARAM)min_v);
    SendMessageA(gw->hwnd, TBM_SETRANGEMAX, FALSE, (LPARAM)max_v);
    SendMessageA(gw->hwnd, TBM_SETPOS, TRUE, (LPARAM)val);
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
  gui_create_win32_ctrl(win, gw, PROGRESS_CLASSA, WS_CHILD | WS_VISIBLE, 0,
                        gw->h);
  if (gw->hwnd) {
    SendMessageA(gw->hwnd, PBM_SETRANGE32, (WPARAM)min_v, (LPARAM)max_v);
    SendMessageA(gw->hwnd, PBM_SETPOS, (WPARAM)val, 0);
  }
#endif
  return gw->id;
}

int32_t mylang_gui_add_separator(void* wp, int32_t x, int32_t y, int32_t w) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_SEPARATOR, "", x, y, w, 2);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, "STATIC",
                        WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ, 0, 2);
#endif
  return gw->id;
}

void mylang_gui_widget_add_item(void* wp, int32_t id, const char* item) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX)) return;
  if (w->item_len >= w->item_cap) {
    int32_t ncap = w->item_cap == 0 ? 8 : (w->item_cap * 1618 + 999) / 1000;
    if (ncap <= w->item_cap) ncap = w->item_cap + 4;
    char** ni =
        (char**)mylang_realloc(w->items, (size_t)ncap * sizeof(char*));
    if (!ni) exit(1);
    w->items = ni;
    w->item_cap = ncap;
  }
  char* cp = gui_strdup(item ? item : "");
  w->items[w->item_len++] = cp;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT)
      SendMessageA(w->hwnd, CB_ADDSTRING, 0, (LPARAM)cp);
    else
      SendMessageA(w->hwnd, LB_ADDSTRING, 0, (LPARAM)cp);
  }
#endif
}

void mylang_gui_widget_clear_items(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w || (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX)) return;
  for (int32_t i = 0; i < w->item_len; ++i) mylang_free(w->items[i]);
  w->item_len = 0;
  w->selected = -1;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT)
      SendMessageA(w->hwnd, CB_RESETCONTENT, 0, 0);
    else
      SendMessageA(w->hwnd, LB_RESETCONTENT, 0, 0);
  }
#endif
}

int32_t mylang_gui_widget_item_count(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  return w ? w->item_len : 0;
}

int32_t mylang_gui_widget_get_selected(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return -1;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT)
      w->selected = (int32_t)SendMessageA(w->hwnd, CB_GETCURSEL, 0, 0);
    else if (w->kind == GUI_W_LISTBOX)
      w->selected = (int32_t)SendMessageA(w->hwnd, LB_GETCURSEL, 0, 0);
  }
#endif
  return w->selected;
}

void mylang_gui_widget_set_selected(void* wp, int32_t id, int32_t idx,
                                    int32_t fire_event) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w || (w->kind != GUI_W_SELECT && w->kind != GUI_W_LISTBOX)) return;
  if (idx < -1 || idx >= w->item_len) return;
  w->selected = idx;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SELECT)
      SendMessageA(w->hwnd, CB_SETCURSEL, (WPARAM)idx, 0);
    else
      SendMessageA(w->hwnd, LB_SETCURSEL, (WPARAM)idx, 0);
  }
#endif
  if (fire_event) gui_ev_push(win, id);
}

const char* mylang_gui_widget_selected_text(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return "";
  int32_t idx = mylang_gui_widget_get_selected(wp, id);
  if (idx < 0 || idx >= w->item_len) return "";
  return w->items[idx] ? w->items[idx] : "";
}

int32_t mylang_gui_widget_get_value(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return 0;
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_SLIDER) {
    w->value = (int32_t)SendMessageA(w->hwnd, TBM_GETPOS, 0, 0);
  }
#endif
  return w->value;
}

void mylang_gui_widget_set_value(void* wp, int32_t id, int32_t val) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  if (val < w->min_val) val = w->min_val;
  if (val > w->max_val) val = w->max_val;
  w->value = val;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->kind == GUI_W_SLIDER) {
      SendMessageA(w->hwnd, TBM_SETPOS, TRUE, (LPARAM)val);
      return;
    }
    if (w->kind == GUI_W_PROGRESS) {
      SendMessageA(w->hwnd, PBM_SETPOS, (WPARAM)val, 0);
      return;
    }
  }
#endif
  if (w->kind == GUI_W_SLIDER) gui_ev_push(win, id);
}

const char* mylang_gui_widget_get_text(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return "";
#ifdef _WIN32
  if (w->hwnd) {
    int n = GetWindowTextLengthA(w->hwnd);
    char* buf = (char*)mylang_alloc((size_t)n + 1);
    if (!buf) exit(1);
    GetWindowTextA(w->hwnd, buf, n + 1);
    mylang_free(w->text);
    w->text = buf;
  }
#endif
  return w->text ? w->text : "";
}

void mylang_gui_widget_set_text(void* wp, int32_t id, const char* text) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  mylang_free(w->text);
  w->text = gui_strdup(text ? text : "");
#ifdef _WIN32
  if (w->hwnd) {
    SetWindowTextA(w->hwnd, w->text);
    return;
  }
#endif
  if (w->kind == GUI_W_INPUT || w->kind == GUI_W_TEXTAREA) gui_ev_push(win, id);
}

int32_t mylang_gui_widget_get_checked(void* wp, int32_t id) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return 0;
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_CHECKBOX) {
    w->checked =
        (SendMessageA(w->hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
  }
#endif
  return w->checked;
}

void mylang_gui_widget_set_checked(void* wp, int32_t id, int32_t checked) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->checked = checked ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd && w->kind == GUI_W_CHECKBOX) {
    SendMessageA(w->hwnd, BM_SETCHECK,
                 w->checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
#endif
  if (w->kind == GUI_W_CHECKBOX) gui_ev_push(win, id);
}

void mylang_gui_widget_set_enabled(void* wp, int32_t id, int32_t enabled) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
  w->enabled = enabled ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd) EnableWindow(w->hwnd, w->enabled ? TRUE : FALSE);
#endif
}

void mylang_gui_widget_set_visible(void* wp, int32_t id, int32_t visible) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
  w->visible = visible ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd) ShowWindow(w->hwnd, w->visible ? SW_SHOW : SW_HIDE);
#endif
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
    mylang_gui_widget_set_checked(wp, id, !w->checked);
    return;
  }
  gui_ev_push(win, id);
}

void mylang_gui_window_set_title(void* wp, const char* title) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  mylang_free(win->title);
  win->title = gui_strdup(title ? title : "");
#ifdef _WIN32
  if (win->hwnd) SetWindowTextA(win->hwnd, win->title);
#endif
}

const char* mylang_gui_window_get_title(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return (win && win->title) ? win->title : "";
}

int32_t mylang_gui_window_widget_count(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->w_len : 0;
}

void mylang_gui_window_close(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->closed = 1;
#ifdef _WIN32
  if (win->hwnd) PostMessageA(win->hwnd, WM_CLOSE, 0, 0);
#endif
}

int32_t mylang_gui_poll_event(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return -1;
  int32_t queued = gui_ev_pop(win);
  if (queued > 0) return queued;
  if (win->closed) return -1;
#ifdef _WIN32
  if (win->visible && win->hwnd) {
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
      if (!IsDialogMessageA(win->hwnd, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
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
  if (win->hwnd) {
    SetWindowLongPtrA(win->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(win->hwnd);
    win->hwnd = NULL;
  }
  if (win->font && win->font_owned) {
    DeleteObject(win->font);
    win->font = NULL;
  }
#endif
  for (int32_t i = 0; i < win->w_len; ++i) {
    mylang_free(win->widgets[i].text);
    for (int32_t j = 0; j < win->widgets[i].item_len; ++j) {
      mylang_free(win->widgets[i].items[j]);
    }
    mylang_free(win->widgets[i].items);
  }
  mylang_free(win->widgets);
  mylang_free(win->ev_queue);
  mylang_free(win->title);
  mylang_free(win);
}

void mylang_gui_alert(const char* title, const char* message) {
  if (!title) title = "mylang";
  if (!message) message = "";
#ifdef _WIN32
  MessageBoxA(NULL, message, title, MB_OK | MB_ICONINFORMATION);
#else
  fprintf(stderr, "[%s] %s\n", title, message);
#endif
}

int32_t mylang_gui_confirm(const char* title, const char* message) {
  if (!title) title = "mylang";
  if (!message) message = "";
#ifdef _WIN32
  return MessageBoxA(NULL, message, title, MB_YESNO | MB_ICONQUESTION) == IDYES
             ? 1
             : 0;
#else
  fprintf(stderr, "[confirm:%s] %s\n", title, message);
  return 0;
#endif
}

#ifdef _WIN32
static char* gui_file_dialog(int is_save, const char* title,
                             const char* filter_desc, const char* filter_pat) {
  char buf[4096];
  buf[0] = '\0';
  char filt[512];
  memset(filt, 0, sizeof(filt));
  const char* fd = (filter_desc && filter_desc[0]) ? filter_desc : "All Files";
  const char* fp = (filter_pat && filter_pat[0]) ? filter_pat : "*.*";
  size_t n1 = strlen(fd);
  size_t n2 = strlen(fp);
  if (n1 + n2 + 3 < sizeof(filt)) {
    memcpy(filt, fd, n1);
    filt[n1] = '\0';
    memcpy(filt + n1 + 1, fp, n2);
    filt[n1 + 1 + n2] = '\0';
    filt[n1 + 1 + n2 + 1] = '\0';
  }
  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFilter = filt;
  ofn.lpstrFile = buf;
  ofn.nMaxFile = (DWORD)sizeof(buf);
  ofn.lpstrTitle = (title && title[0]) ? title : NULL;
  ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR |
              (is_save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  BOOL ok = is_save ? GetSaveFileNameA(&ofn) : GetOpenFileNameA(&ofn);
  return ok ? gui_strdup(buf) : gui_strdup("");
}
#endif

char* mylang_gui_open_file(const char* title, const char* filter_desc,
                           const char* filter_pat) {
#ifdef _WIN32
  return gui_file_dialog(0, title, filter_desc, filter_pat);
#else
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}

char* mylang_gui_save_file(const char* title, const char* filter_desc,
                           const char* filter_pat) {
#ifdef _WIN32
  return gui_file_dialog(1, title, filter_desc, filter_pat);
#else
  (void)title;
  (void)filter_desc;
  (void)filter_pat;
  return gui_strdup("");
#endif
}
