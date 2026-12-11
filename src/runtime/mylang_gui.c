/* Portable GUI runtime for mylang (included by mylang_rt.c).
 * - Windows (visible != 0): native Win32 Common Controls v6 UTF-16 (*W) window
 *   & widgets with PerMonitorV2 DPI scaling, WM_DPICHANGED & WM_SIZE reflow
 *   (horizontal & vertical stretch), deferred ShowWindow, owned modal dialogs,
 *   menu bar, status bar, timers, radio buttons, on_submit, on_double_click,
 *   on_resize, and on_close interception.
 * - Headless (visible == 0) or non-Windows: in-memory widget tree + event queue.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef LVS_EX_DOUBLEBUFFER
#define LVS_EX_DOUBLEBUFFER 0x00010000
#endif
#ifndef HDF_SORTUP
#define HDF_SORTUP 0x0400
#endif
#ifndef HDF_SORTDOWN
#define HDF_SORTDOWN 0x0200
#endif
#endif

#define GUI_EV_CLOSE 1
#define GUI_EV_RESIZE 2
#define GUI_EV_DROP_FILES 3

#define GUI_EVK_PRIMARY 0
#define GUI_EVK_SUBMIT 1
#define GUI_EVK_DBLCLICK 2
#define GUI_EVK_TIMER 3
#define GUI_EVK_CLOSE 4
#define GUI_EVK_RESIZE 5
#define GUI_EVK_DROP_FILES 6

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
  GUI_W_SEPARATOR = 10,
  GUI_W_RADIO = 11,
  GUI_W_TREEVIEW = 12,
  GUI_W_GRID = 13,
  GUI_W_GROUPBOX = 14,
  GUI_W_TABS = 15,
  GUI_W_SPLITTER = 16,
  GUI_W_SCROLL = 17
} GuiWidgetKind;

#define GUI_SPLIT_BAR 6
#define GUI_SPLIT_GAP 4

typedef struct {
  int32_t id;
  int32_t kind;
} GuiEvent;

typedef struct {
  int32_t id;
  int32_t interval_ms;
  int32_t active;
} GuiTimer;

typedef struct {
  int32_t id;
  int32_t mods;
  int32_t vk;
  int32_t active;
} GuiShortcut;

#define GUI_MOD_CTRL 1
#define GUI_MOD_SHIFT 2
#define GUI_MOD_ALT 4

typedef struct {
  int32_t id;
  char* title;
#ifdef _WIN32
  HMENU hpopup;
#endif
} GuiMenu;

typedef struct {
  int32_t id;
  int32_t enabled;
  int32_t checked;
  char* label;
  int32_t owner_menu_id;
  int32_t owner_widget_id;
} GuiMenuItem;

typedef struct {
  int32_t id;
  int32_t parent_id;
  char* text;
  int32_t expanded;
#ifdef _WIN32
  HTREEITEM hitem;
#endif
} GuiTreeNode;

typedef struct {
  char* title;
  int32_t width;
} GuiGridCol;

typedef struct {
  char** cells;
} GuiGridRow;

typedef struct {
  int32_t id;
  GuiWidgetKind kind;
  char* text;
  int32_t checked;
  int32_t radio_group;
  int32_t enabled;
  int32_t visible;
  int32_t stretch;
  int32_t stretch_h;
  int32_t min_val;
  int32_t max_val;
  int32_t value;
  int32_t selected;
  char** items;
  int32_t item_len;
  int32_t item_cap;
  GuiTreeNode* tree_nodes;
  int32_t tree_len;
  int32_t tree_cap;
  int32_t tree_next_id;
  GuiGridCol* grid_cols;
  int32_t grid_col_len;
  int32_t grid_col_cap;
  GuiGridRow* grid_rows;
  int32_t grid_row_len;
  int32_t grid_row_cap;
  int32_t grid_sort_col;
  int32_t grid_sort_asc;
  int32_t row_id;
  int32_t row_gap;
  int32_t tab_owner_id;
  int32_t tab_page;
  int32_t group_owner_id;
  int32_t split_owner_id;
  int32_t split_pane;
  int32_t scroll_owner_id;
  int32_t scroll_y;
  int32_t scroll_content_h;
  int32_t split_vertical;
  int32_t split_init_pos;
  int32_t split_last_span;
  int32_t split_hover;
  int32_t split_dragging;
  int32_t split_drag_origin;
  int32_t split_drag_start_pos;
  int32_t font_size;
  int32_t font_bold;
  int32_t font_italic;
  int32_t has_text_color;
  uint32_t text_color_rgb;
  char* tooltip;
  int32_t has_tooltip;
  int32_t tip_in_custom;
  int32_t has_tip_fg;
  uint32_t tip_fg_rgb;
  int32_t has_tip_bg;
  uint32_t tip_bg_rgb;
  int32_t x, y, w, h;
#ifdef _WIN32
  HWND hwnd;
  HFONT custom_font;
  HMENU hctx_menu;
#endif
} GuiWidget;

typedef struct {
  char* title;
  char* status_text;
  int32_t width;
  int32_t height;
  int32_t min_width;
  int32_t min_height;
  int32_t visible;
  int32_t resizable;
  int32_t shown;
  int32_t closed;
  int32_t force_close;
  int32_t has_close_handler;
  int32_t has_resize_handler;
  int32_t has_drop_handler;
  int32_t suppress_events;
  int32_t last_ev_kind;
  int32_t next_id;
  int32_t next_timer_id;
  int32_t current_radio_group;
  int32_t pad;
  int32_t gap;
  int32_t cursor_y;
  int32_t in_row;
  int32_t row_x;
  int32_t row_gap;
  int32_t row_max_h;
  int32_t next_row_id;
  int32_t current_row_id;
  int32_t active_tab_id;
  int32_t active_tab_page;
  int32_t saved_pad;
  int32_t saved_cursor_y;
  int32_t active_group_id;
  int32_t group_saved_pad;
  int32_t group_auto_h;
  int32_t active_split_id;
  int32_t active_split_pane;
  int32_t split_saved_pad;
  int32_t split_saved_cursor_y;
  int32_t active_scroll_id;
  int32_t scroll_saved_pad;
  int32_t scroll_saved_cursor_y;
  GuiWidget* widgets;
  int32_t w_len;
  int32_t w_cap;
  GuiTimer* timers;
  int32_t t_len;
  int32_t t_cap;
  GuiMenu* menus;
  int32_t m_len;
  int32_t m_cap;
  GuiMenuItem* menu_items;
  int32_t mi_len;
  int32_t mi_cap;
  GuiShortcut* shortcuts;
  int32_t sc_len;
  int32_t sc_cap;
  GuiEvent* ev_queue;
  int32_t ev_head;
  int32_t ev_tail;
  int32_t ev_cap;
  char** drop_files;
  int32_t drop_len;
  int32_t drop_cap;
  char* headless_clip;
#ifdef _WIN32
  HWND hwnd;
  HWND status_hwnd;
  HWND tooltip_hwnd;
  HWND custom_tooltip_hwnd;
  UINT tooltip_cbsize;
  HMENU hmenu;
  HFONT font;
  int font_owned;
  UINT dpi;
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

static void gui_clear_drop_files(MylangGuiWindow* win) {
  if (!win) return;
  for (int32_t i = 0; i < win->drop_len; ++i) {
    mylang_free(win->drop_files[i]);
  }
  win->drop_len = 0;
}

static void gui_add_drop_file(MylangGuiWindow* win, const char* path) {
  if (!win || !path || !path[0]) return;
  if (win->drop_len >= win->drop_cap) {
    int32_t ncap = win->drop_cap == 0 ? 4 : (win->drop_cap * 1618 + 999) / 1000;
    if (ncap <= win->drop_cap) ncap = win->drop_cap + 2;
    char** nf = (char**)mylang_realloc(win->drop_files,
                                       (size_t)ncap * sizeof(char*));
    if (!nf) exit(1);
    win->drop_files = nf;
    win->drop_cap = ncap;
  }
  win->drop_files[win->drop_len++] = gui_strdup(path);
}

static GuiMenuItem* gui_find_menu_item(MylangGuiWindow* win, int32_t item_id) {
  if (!win || item_id <= 0) return NULL;
  for (int32_t i = 0; i < win->mi_len; ++i) {
    if (win->menu_items[i].id == item_id) return &win->menu_items[i];
  }
  return NULL;
}

static GuiMenuItem* gui_register_menu_item(MylangGuiWindow* win,
                                           int32_t item_id, const char* label,
                                           int32_t owner_menu_id,
                                           int32_t owner_widget_id) {
  if (win->mi_len >= win->mi_cap) {
    int32_t ncap = win->mi_cap == 0 ? 8 : (win->mi_cap * 1618 + 999) / 1000;
    if (ncap <= win->mi_cap) ncap = win->mi_cap + 4;
    GuiMenuItem* nmi = (GuiMenuItem*)mylang_realloc(
        win->menu_items, (size_t)ncap * sizeof(GuiMenuItem));
    if (!nmi) exit(1);
    win->menu_items = nmi;
    win->mi_cap = ncap;
  }
  GuiMenuItem* mi = &win->menu_items[win->mi_len++];
  mi->id = item_id;
  mi->enabled = 1;
  mi->checked = 0;
  mi->label = gui_strdup(label ? label : "");
  mi->owner_menu_id = owner_menu_id;
  mi->owner_widget_id = owner_widget_id;
  return mi;
}

#ifdef _WIN32
static GuiWidget* gui_find_widget(MylangGuiWindow* win, int32_t id);
static HMENU gui_item_hmenu(MylangGuiWindow* win, GuiMenuItem* mi) {
  if (!win || !mi) return NULL;
  if (mi->owner_menu_id > 0 && mi->owner_menu_id <= win->m_len) {
    return win->menus[mi->owner_menu_id - 1].hpopup;
  }
  if (mi->owner_widget_id > 0) {
    GuiWidget* gw = gui_find_widget(win, mi->owner_widget_id);
    return gw ? gw->hctx_menu : NULL;
  }
  return NULL;
}
#endif

static void gui_ev_push_ex(MylangGuiWindow* win, int32_t id, int32_t kind) {
  if (!win || id <= 0) return;
  int32_t count = win->ev_tail - win->ev_head;
  if (win->ev_tail >= win->ev_cap) {
    if (win->ev_head > 0) {
      if (count > 0) {
        memmove(win->ev_queue, win->ev_queue + win->ev_head,
                (size_t)count * sizeof(GuiEvent));
      }
      win->ev_head = 0;
      win->ev_tail = count;
    }
    if (win->ev_tail >= win->ev_cap) {
      int32_t ncap = win->ev_cap == 0 ? 16 : (win->ev_cap * 1618 + 999) / 1000;
      if (ncap <= win->ev_cap) ncap = win->ev_cap + 8;
      GuiEvent* nq = (GuiEvent*)mylang_realloc(win->ev_queue,
                                               (size_t)ncap * sizeof(GuiEvent));
      if (!nq) exit(1);
      win->ev_queue = nq;
      win->ev_cap = ncap;
    }
  }
  win->ev_queue[win->ev_tail].id = id;
  win->ev_queue[win->ev_tail].kind = kind;
  win->ev_tail++;
}

static void gui_ev_push(MylangGuiWindow* win, int32_t id) {
  gui_ev_push_ex(win, id, GUI_EVK_PRIMARY);
}

static void gui_ev_push_coalesced(MylangGuiWindow* win, int32_t id) {
  if (!win || id <= 0) return;
  if (win->ev_tail > win->ev_head) {
    GuiEvent* last = &win->ev_queue[win->ev_tail - 1];
    if (last->id == id && last->kind == GUI_EVK_PRIMARY) return;
  }
  gui_ev_push(win, id);
}

static int gui_ci_eq(const char* a, size_t n, const char* b) {
  if (strlen(b) != n) return 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned char ca = (unsigned char)a[i];
    unsigned char cb = (unsigned char)b[i];
    if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
    if (ca != cb) return 0;
  }
  return 1;
}

static int gui_parse_shortcut(const char* combo, int32_t* mods_out,
                              int32_t* vk_out) {
  if (!combo || !combo[0]) return 0;
  int32_t mods = 0;
  int32_t vk = 0;
  const char* p = combo;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '+') p++;
    if (!*p) break;
    const char* start = p;
    while (*p && *p != '+') p++;
    const char* end = p;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
    size_t len = (size_t)(end - start);
    if (len == 0) continue;
    if (gui_ci_eq(start, len, "ctrl") || gui_ci_eq(start, len, "control")) {
      mods |= GUI_MOD_CTRL;
    } else if (gui_ci_eq(start, len, "shift")) {
      mods |= GUI_MOD_SHIFT;
    } else if (gui_ci_eq(start, len, "alt")) {
      mods |= GUI_MOD_ALT;
    } else if (len == 1) {
      unsigned char ch = (unsigned char)start[0];
      if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
      if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) {
        vk = (int32_t)ch;
      } else if (ch == '=') {
        vk = 0xBB;
      } else if (ch == '-') {
        vk = 0xBD;
      } else {
        return 0;
      }
    } else if ((start[0] == 'F' || start[0] == 'f') && len >= 2 && len <= 3) {
      int fnum = 0;
      int ok = 1;
      for (size_t i = 1; i < len; ++i) {
        if (start[i] < '0' || start[i] > '9') {
          ok = 0;
          break;
        }
        fnum = fnum * 10 + (start[i] - '0');
      }
      if (!ok || fnum < 1 || fnum > 12) return 0;
      vk = 0x70 + (fnum - 1);
    } else if (gui_ci_eq(start, len, "enter") ||
               gui_ci_eq(start, len, "return")) {
      vk = 0x0D;
    } else if (gui_ci_eq(start, len, "esc") ||
               gui_ci_eq(start, len, "escape")) {
      vk = 0x1B;
    } else if (gui_ci_eq(start, len, "tab")) {
      vk = 0x09;
    } else if (gui_ci_eq(start, len, "space")) {
      vk = 0x20;
    } else if (gui_ci_eq(start, len, "backspace") ||
               gui_ci_eq(start, len, "back")) {
      vk = 0x08;
    } else if (gui_ci_eq(start, len, "delete") ||
               gui_ci_eq(start, len, "del")) {
      vk = 0x2E;
    } else if (gui_ci_eq(start, len, "insert") ||
               gui_ci_eq(start, len, "ins")) {
      vk = 0x2D;
    } else if (gui_ci_eq(start, len, "home")) {
      vk = 0x24;
    } else if (gui_ci_eq(start, len, "end")) {
      vk = 0x23;
    } else if (gui_ci_eq(start, len, "pageup") ||
               gui_ci_eq(start, len, "pgup")) {
      vk = 0x21;
    } else if (gui_ci_eq(start, len, "pagedown") ||
               gui_ci_eq(start, len, "pgdn")) {
      vk = 0x22;
    } else if (gui_ci_eq(start, len, "up")) {
      vk = 0x26;
    } else if (gui_ci_eq(start, len, "down")) {
      vk = 0x28;
    } else if (gui_ci_eq(start, len, "left")) {
      vk = 0x25;
    } else if (gui_ci_eq(start, len, "right")) {
      vk = 0x27;
    } else if (gui_ci_eq(start, len, "plus")) {
      vk = 0xBB;
    } else if (gui_ci_eq(start, len, "minus")) {
      vk = 0xBD;
    } else {
      return 0;
    }
  }
  if (vk == 0) return 0;
  *mods_out = mods;
  *vk_out = vk;
  return 1;
}

static int gui_parse_hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

static int gui_parse_color(const char* s, uint32_t* rgb_out) {
  if (!s || !s[0]) return 0;
  if (strcmp(s, "default") == 0) return 0;
  if (strcmp(s, "muted") == 0 || strcmp(s, "secondary") == 0) {
    *rgb_out = 0x5F6368u;
    return 1;
  }
  if (strcmp(s, "accent") == 0 || strcmp(s, "primary") == 0) {
    *rgb_out = 0x0067C0u;
    return 1;
  }
  if (strcmp(s, "success") == 0) {
    *rgb_out = 0x107C10u;
    return 1;
  }
  if (strcmp(s, "warning") == 0) {
    *rgb_out = 0x9D5D00u;
    return 1;
  }
  if (strcmp(s, "danger") == 0 || strcmp(s, "error") == 0) {
    *rgb_out = 0xC42B1Cu;
    return 1;
  }
  if (s[0] == '#') s++;
  if (strlen(s) != 6) return 0;
  uint32_t val = 0;
  for (int i = 0; i < 6; ++i) {
    int n = gui_parse_hex_nibble(s[i]);
    if (n < 0) return 0;
    val = (val << 4) | (uint32_t)n;
  }
  *rgb_out = val;
  return 1;
}

static int32_t gui_clamp_split_pos(const GuiWidget* sw, int32_t pos,
                                   int32_t span) {
  int32_t min_a = sw->min_val > 0 ? sw->min_val : 40;
  int32_t min_b = sw->max_val > 0 ? sw->max_val : 40;
  int32_t max_pos = span - GUI_SPLIT_BAR - min_b;
  if (max_pos < min_a) {
    int32_t half = (span - GUI_SPLIT_BAR) / 2;
    return half > 20 ? half : 20;
  }
  if (pos < min_a) pos = min_a;
  if (pos > max_pos) pos = max_pos;
  return pos;
}

static int32_t gui_ev_pop(MylangGuiWindow* win) {
  if (!win || win->ev_head >= win->ev_tail) return 0;
  GuiEvent ev = win->ev_queue[win->ev_head++];
  if (win->ev_head == win->ev_tail) {
    win->ev_head = 0;
    win->ev_tail = 0;
  }
  win->last_ev_kind = ev.kind;
  return ev.id;
}

static GuiWidget* gui_find_widget(MylangGuiWindow* win, int32_t id) {
  if (!win || id <= 0) return NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    if (win->widgets[i].id == id) return &win->widgets[i];
  }
  return NULL;
}

static GuiTimer* gui_find_timer(MylangGuiWindow* win, int32_t tid) {
  if (!win || tid <= 0) return NULL;
  for (int32_t i = 0; i < win->t_len; ++i) {
    if (win->timers[i].id == tid) return &win->timers[i];
  }
  return NULL;
}

static GuiTreeNode* gui_tree_find_node(GuiWidget* w, int32_t node_id) {
  if (!w || w->kind != GUI_W_TREEVIEW || node_id <= 0) return NULL;
  for (int32_t i = 0; i < w->tree_len; ++i) {
    if (w->tree_nodes[i].id == node_id) return &w->tree_nodes[i];
  }
  return NULL;
}

static void gui_sync_tab_visibility(MylangGuiWindow* win, GuiWidget* tw) {
  if (!win || !tw || tw->kind != GUI_W_TABS) return;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->tab_owner_id == tw->id) {
      int32_t vis = (gw->tab_page == tw->selected) ? 1 : 0;
      gw->visible = vis;
#ifdef _WIN32
      if (gw->hwnd) ShowWindow(gw->hwnd, vis ? SW_SHOW : SW_HIDE);
#endif
    }
  }
}

void mylang_gui_grid_sort(void* wp, int32_t id, int32_t col, int32_t ascending);

static void gui_uncheck_radio_siblings(MylangGuiWindow* win, int32_t group,
                                       int32_t except_id) {
  if (!win || group <= 0) return;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* sw = &win->widgets[i];
    if (sw->kind == GUI_W_RADIO && sw->radio_group == group &&
        sw->id != except_id) {
      sw->checked = 0;
#ifdef _WIN32
      if (sw->hwnd) {
        win->suppress_events++;
        SendMessageW(sw->hwnd, BM_SETCHECK, BST_UNCHECKED, 0);
        win->suppress_events--;
      }
#endif
    }
  }
}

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

static void gui_scroll_recompute_content(MylangGuiWindow* win, GuiWidget* sw) {
  if (!win || !sw || sw->kind != GUI_W_SCROLL) return;
  int32_t max_b = 0;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* c = &win->widgets[i];
    if (c->scroll_owner_id != sw->id) continue;
    int32_t b = c->y + c->h;
    if (b > max_b) max_b = b;
  }
  sw->scroll_content_h = max_b > 0 ? (max_b + 10) : 0;
  int32_t max_scroll = sw->scroll_content_h - sw->h;
  if (max_scroll < 0) max_scroll = 0;
  if (sw->scroll_y < 0) sw->scroll_y = 0;
  if (sw->scroll_y > max_scroll) sw->scroll_y = max_scroll;
}

#ifdef _WIN32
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
    if (gw->group_owner_id == 0 && gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    int32_t b = ry[i] + rh[i];
    if (b > max_b) max_b = b;
  }
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->scroll_owner_id != sw->id || first->group_owner_id != 0 ||
        first->row_id <= 0 || row_done[i]) {
      continue;
    }
    gui_layout_flex_row(win, i, pad, right_edge, rx, rw, row_done);
  }
  /* Grouped children inside the scroll pane stretch/flex within their group. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->scroll_owner_id != sw->id || gw->group_owner_id <= 0) continue;
    GuiWidget* grp = gui_find_widget(win, gw->group_owner_id);
    if (!grp) continue;
    int32_t gi = (int32_t)(grp - win->widgets);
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
      int32_t win32_h = (gw->kind == GUI_W_SELECT) ? (rh[i] + 180) : rh[i];
      int sx = gui_scale(win, rx[i]);
      int sy = gui_scale(win, ry[i] - sw->scroll_y);
      int sw_px = gui_scale(win, rw[i]);
      int sh_px = gui_scale(win, win32_h);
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
#endif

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

  /* Pass 1: top-level widgets (not inside a splitter, tab, or group). */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    rx[i] = gw->x;
    ry[i] = gw->y;
    rw[i] = gw->w;
    rh[i] = gw->h;
    if (gw->split_owner_id > 0 || gw->tab_owner_id > 0 ||
        gw->group_owner_id > 0 || gw->scroll_owner_id > 0) {
      continue;
    }
    int32_t right_edge = client_w - win->pad;
    int32_t bottom_edge = avail_h - win->pad;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    if (gw->stretch_h) {
      rh[i] = bottom_edge - ry[i];
      if (rh[i] < 32) rh[i] = 32;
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
    if (gw->split_owner_id <= 0 || gw->tab_owner_id > 0 ||
        gw->group_owner_id > 0) {
      continue;
    }
    int32_t right_edge = client_w - win->pad;
    int32_t bottom_edge = avail_h - win->pad;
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
            bottom_edge = ry[s] + rh[s];
          } else {
            right_edge = rx[s] + rw[s];
            bottom_edge = ry[s] + eff_pos - GUI_SPLIT_GAP;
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
          bottom_edge = ry[s] + rh[s];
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
    if (gw->stretch_h) {
      rh[i] = bottom_edge - ry[i];
      if (rh[i] < 32) rh[i] = 32;
    }
  }

  /* Pass 4: split-pane flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->split_owner_id <= 0 || first->tab_owner_id > 0 ||
        first->group_owner_id > 0 || first->row_id <= 0 || row_done[i]) {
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
    if (gw->tab_owner_id <= 0 || gw->group_owner_id > 0) continue;
    int32_t right_edge = client_w - win->pad;
    int32_t bottom_edge = avail_h - win->pad;
    int32_t tab_dx = 0;
    int32_t tab_dy = 0;
    for (int32_t t = 0; t < win->w_len; ++t) {
      if (win->widgets[t].id == gw->tab_owner_id) {
        tab_dx = rx[t] - win->widgets[t].x;
        tab_dy = ry[t] - win->widgets[t].y;
        right_edge = rx[t] + rw[t] - 12;
        bottom_edge = ry[t] + rh[t] - 12;
        break;
      }
    }
    rx[i] = gw->x + tab_dx;
    ry[i] = gw->y + tab_dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    if (gw->stretch_h) {
      rh[i] = bottom_edge - ry[i];
      if (rh[i] < 32) rh[i] = 32;
    }
  }

  /* Pass 6: tab-owned non-group flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->tab_owner_id <= 0 || first->group_owner_id > 0 ||
        first->row_id <= 0 || row_done[i]) {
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
    if (gw->group_owner_id <= 0) continue;
    int32_t right_edge = client_w - win->pad;
    int32_t bottom_edge = avail_h - win->pad;
    int32_t grp_dx = 0;
    int32_t grp_dy = 0;
    for (int32_t g = 0; g < win->w_len; ++g) {
      if (win->widgets[g].id == gw->group_owner_id) {
        grp_dx = rx[g] - win->widgets[g].x;
        grp_dy = ry[g] - win->widgets[g].y;
        right_edge = rx[g] + rw[g] - 12;
        bottom_edge = ry[g] + rh[g] - 12;
        break;
      }
    }
    rx[i] = gw->x + grp_dx;
    ry[i] = gw->y + grp_dy;
    if (gw->stretch && gw->row_id == 0) {
      rw[i] = right_edge - rx[i];
      if (rw[i] < 40) rw[i] = 40;
    }
    if (gw->stretch_h) {
      rh[i] = bottom_edge - ry[i];
      if (rh[i] < 32) rh[i] = 32;
    }
  }

  /* Pass 8: group-owned flex rows. */
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* first = &win->widgets[i];
    if (first->group_owner_id <= 0 || first->row_id <= 0 || row_done[i]) continue;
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
    if (win->widgets[i].hwnd && win->widgets[i].scroll_owner_id == 0)
      hwnd_count++;
  }
  HDWP hdwp = hwnd_count > 0 ? BeginDeferWindowPos(hwnd_count) : NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (!gw->hwnd || gw->scroll_owner_id > 0) continue;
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
    }
    return 0;
  }
  if (msg == WM_TIMER && win) {
    int32_t tid = (int32_t)wp;
    GuiTimer* tm = gui_find_timer(win, tid);
    if (tm && tm->active) {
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
        if (gw->font_size > 0 || gw->font_bold || gw->font_italic) {
          LOGFONTW lf;
          memset(&lf, 0, sizeof(lf));
          if (!win->font || GetObjectW(win->font, sizeof(lf), &lf) == 0) {
            lf.lfHeight = -MulDiv(9, (int)win->dpi, 72);
            lf.lfWeight = FW_NORMAL;
            wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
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
  if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
    HDC hdc = (HDC)wp;
    SetBkMode(hdc, TRANSPARENT);
    if (win) {
      GuiWidget* cw = gui_find_by_hwnd(win, (HWND)lp);
      if (cw && cw->has_text_color) {
        uint32_t c = cw->text_color_rgb;
        SetTextColor(hdc, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
      }
      if (cw && (cw->tab_owner_id > 0 || cw->scroll_owner_id > 0)) {
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
      }
    }
    return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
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
#endif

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
                  ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES;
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
  if (!win || !win->visible || win->shown) return;
  win->shown = 1;
#ifdef _WIN32
  if (win->hwnd) {
    gui_relayout_widgets(win);
    ShowWindow(win->hwnd, SW_SHOW);
    UpdateWindow(win->hwnd);
  }
#endif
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
  if (win->active_scroll_id > 0) mylang_gui_end_scroll(wp);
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
  if (win->active_scroll_id > 0) mylang_gui_end_scroll(wp);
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
  if (win->active_scroll_id > 0) mylang_gui_end_scroll(wp);
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  if (win->active_tab_id > 0) mylang_gui_end_tab(wp);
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
  if (win->active_scroll_id > 0) mylang_gui_end_scroll(wp);
  if (win->active_group_id > 0) mylang_gui_end_group(wp);
  if (win->active_tab_id > 0) mylang_gui_end_tab(wp);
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
int32_t mylang_gui_set_interval(void* wp, int32_t ms) {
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
#ifdef _WIN32
  if (win->hwnd) {
    SetTimer(win->hwnd, (UINT_PTR)tid, (UINT)ms, NULL);
  }
#endif
  return tid;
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
  gui_ev_push_ex(win, tid, GUI_EVK_TIMER);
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
    if (win->active_group_id > 0 && kind != GUI_W_GROUPBOX) {
      gw->group_owner_id = win->active_group_id;
    }
  } else {
    if (win->active_tab_id > 0 && kind != GUI_W_TABS) {
      gw->tab_owner_id = win->active_tab_id;
      gw->tab_page = win->active_tab_page;
      GuiWidget* tw = gui_find_widget(win, win->active_tab_id);
      if (tw && gw->tab_page != tw->selected) {
        gw->visible = 0;
      }
    }
    if (win->active_split_id > 0 && kind != GUI_W_SPLITTER &&
        win->active_tab_id == 0) {
      gw->split_owner_id = win->active_split_id;
      gw->split_pane = win->active_split_pane;
    }
    if (win->active_group_id > 0 && kind != GUI_W_GROUPBOX) {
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
  if (gw->tab_owner_id > 0 || gw->group_owner_id > 0) style |= WS_CLIPSIBLINGS;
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
    int32_t bx = gw->split_vertical ? (gw->x + init_pos) : gw->x;
    int32_t by = gw->split_vertical ? gw->y : (gw->y + init_pos);
    int32_t bw = gw->split_vertical ? GUI_SPLIT_BAR : gw->w;
    int32_t bh = gw->split_vertical ? gw->h : GUI_SPLIT_BAR;
    gw->hwnd = CreateWindowExW(
        0, L"MylangSplitterBar", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        gui_scale(win, bx), gui_scale(win, by), gui_scale(win, bw),
        gui_scale(win, bh), win->hwnd, (HMENU)(intptr_t)gw->id,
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

void mylang_gui_widget_set_font(void* wp, int32_t id, int32_t size,
                                int32_t bold, int32_t italic) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* w = gui_find_widget(win, id);
  if (!w) return;
  w->font_size = size > 0 ? size : 0;
  w->font_bold = bold ? 1 : 0;
  w->font_italic = italic ? 1 : 0;
#ifdef _WIN32
  if (w->hwnd) {
    if (w->font_size == 0 && !w->font_bold && !w->font_italic) {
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
#endif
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
  if (w->hwnd) {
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

void mylang_gui_widget_set_visible(void* wp, int32_t id, int32_t visible) {
  GuiWidget* w = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!w) return;
  w->visible = visible ? 1 : 0;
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
#endif
    mylang_free(gw->text);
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
  gui_clear_drop_files(win);
  mylang_free(win->drop_files);
  mylang_free(win->headless_clip);
  mylang_free(win->widgets);
  mylang_free(win->timers);
  mylang_free(win->menus);
  mylang_free(win->shortcuts);
  mylang_free(win->ev_queue);
  mylang_free(win->title);
  mylang_free(win->status_text);
  mylang_free(win);
}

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

#ifndef _WIN32
static char* g_gui_fallback_clip = NULL;
#else
static int32_t gui_win32_clipboard_set(HWND owner, const char* text) {
  wchar_t* wt = gui_utf8_to_wide(text ? text : "");
  size_t wlen = wcslen(wt) + 1;
  if (!OpenClipboard(owner)) {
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
  if (!OpenClipboard(owner)) return gui_strdup("");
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
  if (OpenClipboard(owner)) {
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
