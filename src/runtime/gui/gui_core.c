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
#define GUI_EV_TRAY_CLICK 4
#define GUI_EV_TRAY_DBLCLICK 5
#define GUI_EV_TRAY_RCLICK 6

#define GUI_EVK_PRIMARY 0
#define GUI_EVK_SUBMIT 1
#define GUI_EVK_DBLCLICK 2
#define GUI_EVK_TIMER 3
#define GUI_EVK_CLOSE 4
#define GUI_EVK_RESIZE 5
#define GUI_EVK_DROP_FILES 6
#define GUI_EVK_MOUSE_MOVE 7
#define GUI_EVK_MOUSE_UP 8
#define GUI_EVK_VIEW_CHANGE 9
#define GUI_EVK_CUSTOM_NOTIFY 10
#define GUI_EVK_CUSTOM_MSG 11
#define GUI_EVK_TRAY 12

#ifdef _WIN32
#define GUI_WM_TRAYICON (WM_APP + 0x57)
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
  GUI_W_SEPARATOR = 10,
  GUI_W_RADIO = 11,
  GUI_W_TREEVIEW = 12,
  GUI_W_GRID = 13,
  GUI_W_GROUPBOX = 14,
  GUI_W_TABS = 15,
  GUI_W_SPLITTER = 16,
  GUI_W_SCROLL = 17,
  GUI_W_DATEPICKER = 18,
  GUI_W_CANVAS = 19,
  GUI_W_HTML = 20,
  GUI_W_WEBVIEW = 21,
  GUI_W_CUSTOM = 22
} GuiWidgetKind;

#define GUI_SPLIT_BAR 6
#define GUI_SPLIT_GAP 4

typedef struct {
  int32_t id;
  int32_t kind;
  int32_t code;
  int64_t wparam;
  int64_t lparam;
} GuiEvent;

typedef struct {
  int32_t id;
  int32_t interval_ms;
  int32_t active;
  int32_t oneshot;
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
  int32_t manual_layout;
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
  char* font_family;
  int32_t readonly;
  int32_t password;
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
  void* canvas_state;
  void* html_state;
  void* webview_state;
  void* custom_state;
  int32_t has_mouse_move_handler;
  int32_t has_mouse_up_handler;
  int32_t has_view_change_handler;
#ifdef _WIN32
  HWND hwnd;
  HFONT custom_font;
  HMENU hctx_menu;
  HIMAGELIST tree_imagelist;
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
  int32_t dark_mode;
  int32_t topmost;
  int32_t win_state; /* 0 = normal, 1 = minimized, 2 = maximized */
  int32_t has_close_handler;
  int32_t has_resize_handler;
  int32_t has_drop_handler;
  int32_t suppress_events;
  int32_t last_ev_kind;
  int32_t last_ev_code;
  int64_t last_ev_wparam;
  int64_t last_ev_lparam;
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
  int32_t tray_active;
  int32_t has_tray_rclick_handler;
  int32_t tray_menu_count;
  char* tray_tooltip;
  char* tray_icon_path;
  char* tray_last_notify_title;
  char* tray_last_notify_body;
  void* overlay_cmds;
  int32_t overlay_len;
  int32_t overlay_cap;
  int32_t has_theme_colors;
  int32_t flat_borders;
  uint32_t theme_bg_rgb;
  uint32_t theme_surface_rgb;
  uint32_t theme_text_rgb;
  uint32_t theme_border_rgb;
#ifdef _WIN32
  HWND hwnd;
  HWND overlay_hwnd;
  HDWP layout_hdwp;
  HWND status_hwnd;
  HWND tooltip_hwnd;
  HWND custom_tooltip_hwnd;
  UINT tooltip_cbsize;
  HMENU hmenu;
  HMENU tray_hmenu;
  HICON tray_hicon;
  int tray_hicon_owned;
  HFONT font;
  int font_owned;
  UINT dpi;
  HBRUSH theme_bg_brush;
  HBRUSH theme_surface_brush;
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

static void gui_tray_remove_internal(MylangGuiWindow* win);
void mylang_gui_tray_show_menu(void* wp);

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
  win->ev_queue[win->ev_tail].code = 0;
  win->ev_queue[win->ev_tail].wparam = 0;
  win->ev_queue[win->ev_tail].lparam = 0;
  win->ev_tail++;
}

static void gui_ev_push_custom(MylangGuiWindow* win, int32_t id, int32_t kind,
                               int32_t code, int64_t wp, int64_t lp) {
  if (!win || id <= 0) return;
  gui_ev_push_ex(win, id, kind);
  if (win->ev_tail > 0) {
    win->ev_queue[win->ev_tail - 1].code = code;
    win->ev_queue[win->ev_tail - 1].wparam = wp;
    win->ev_queue[win->ev_tail - 1].lparam = lp;
  }
}

static void gui_ev_push(MylangGuiWindow* win, int32_t id) {
  gui_ev_push_ex(win, id, GUI_EVK_PRIMARY);
}

#ifdef _WIN32
static void gui_ev_push_coalesced_ex(MylangGuiWindow* win, int32_t id,
                                     int32_t kind) {
  if (!win || id <= 0) return;
  if (win->ev_tail > win->ev_head) {
    GuiEvent* last = &win->ev_queue[win->ev_tail - 1];
    if (last->id == id && last->kind == kind) return;
  }
  gui_ev_push_ex(win, id, kind);
}

static void gui_ev_push_coalesced(MylangGuiWindow* win, int32_t id) {
  gui_ev_push_coalesced_ex(win, id, GUI_EVK_PRIMARY);
}
#endif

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
  win->last_ev_code = ev.code;
  win->last_ev_wparam = ev.wparam;
  win->last_ev_lparam = ev.lparam;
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

static int gui_parse_iso_date(const char* s, int* y_out, int* m_out,
                              int* d_out) {
  if (!s) return 0;
  char* end1 = NULL;
  long y = strtol(s, &end1, 10);
  if (!end1 || end1 == s || *end1 != '-') return 0;
  char* end2 = NULL;
  long m = strtol(end1 + 1, &end2, 10);
  if (!end2 || end2 == end1 + 1 || *end2 != '-') return 0;
  char* end3 = NULL;
  long d = strtol(end2 + 1, &end3, 10);
  if (!end3 || end3 == end2 + 1) return 0;
  if (y < 1601 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  if (y_out) *y_out = (int)y;
  if (m_out) *m_out = (int)m;
  if (d_out) *d_out = (int)d;
  return 1;
}

static void gui_set_widget_vis_flag(GuiWidget* gw, int32_t vis) {
  gw->visible = vis;
#ifdef _WIN32
  if (gw->hwnd) ShowWindow(gw->hwnd, vis ? SW_SHOW : SW_HIDE);
#endif
}

static void gui_set_subtree_visible(MylangGuiWindow* win, GuiWidget* root,
                                    int32_t vis) {
  if (!win || !root) return;
  gui_set_widget_vis_flag(root, vis);
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* c = &win->widgets[i];
    if (c->id == root->id) continue;
    if (root->kind == GUI_W_SPLITTER && c->split_owner_id == root->id) {
      gui_set_subtree_visible(win, c, vis);
    } else if (root->kind == GUI_W_GROUPBOX && c->group_owner_id == root->id) {
      gui_set_subtree_visible(win, c, vis);
    } else if (root->kind == GUI_W_TABS && c->tab_owner_id == root->id) {
      int32_t c_vis = (vis && c->tab_page == root->selected) ? 1 : 0;
      gui_set_subtree_visible(win, c, c_vis);
    } else if (root->kind == GUI_W_SCROLL && c->scroll_owner_id == root->id &&
               c->tab_owner_id == 0 && c->split_owner_id == 0 &&
               c->group_owner_id == 0) {
      gui_set_subtree_visible(win, c, vis);
    }
  }
}

static void gui_sync_tab_visibility(MylangGuiWindow* win, GuiWidget* tw) {
  if (!win || !tw || tw->kind != GUI_W_TABS) return;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->tab_owner_id == tw->id) {
      int32_t vis = (gw->tab_page == tw->selected) ? 1 : 0;
      gui_set_subtree_visible(win, gw, vis);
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

void gui_canvas_free(void* ptr);
void gui_html_free(void* ptr);
void gui_custom_free(void* ptr);
#ifdef _WIN32
static LRESULT CALLBACK mylang_gui_canvas_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp);
static LRESULT CALLBACK mylang_gui_html_wndproc(HWND hwnd, UINT msg,
                                                WPARAM wp, LPARAM lp);
static LRESULT CALLBACK mylang_gui_webview_wndproc(HWND hwnd, UINT msg,
                                                   WPARAM wp, LPARAM lp);
#endif

