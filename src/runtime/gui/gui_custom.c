/* User/custom Win32 controls with registered window classes (included by mylang_gui.c). */

#ifdef _WIN32
#include <usp10.h>
#endif

typedef struct GuiCustomClassEntry {
  char* name;
  int32_t managed;
#ifdef _WIN32
  HBRUSH owned_brush;
#endif
} GuiCustomClassEntry;

static GuiCustomClassEntry* g_gui_custom_classes = NULL;
static int32_t g_gui_custom_class_len = 0;
static int32_t g_gui_custom_class_cap = 0;

#define GUI_FCMD_FILL_RECT 1
#define GUI_FCMD_DRAW_RECT 2
#define GUI_FCMD_DRAW_LINE 3
#define GUI_FCMD_TEXT_AT 4
#define GUI_FCMD_CLIP 5
#define GUI_FCMD_CLEAR_CLIP 6
#define GUI_FCMD_FILL_CIRCLE 7

typedef struct GuiFrameCmd {
  int32_t kind;
  int32_t a;
  int32_t b;
  int32_t c;
  int32_t d;
  int32_t extra;
  uint32_t rgb;
  char* text;
} GuiFrameCmd;

typedef struct GuiCustomState {
  char* class_name;
  void* user_data;
  int32_t* sub_msgs;
  int32_t sub_len;
  int32_t sub_cap;
  int32_t uses_managed;
  int32_t subclassed;
  void* subproc;
  char font_family[64];
  int32_t font_size;
  int32_t font_bold;
  int32_t font_ligatures;
  int32_t char_w;
  int32_t line_h;
  int32_t caret_created;
  int32_t caret_visible;
  char cursor_name[32];
  GuiFrameCmd* frame_cmds;
  int32_t frame_len;
  int32_t frame_cap;
  GuiFrameCmd* build_cmds;
  int32_t build_len;
  int32_t build_cap;
} GuiCustomState;

static void gui_frame_cmds_clear(GuiFrameCmd* cmds, int32_t len) {
  for (int32_t i = 0; i < len; ++i) {
    if (cmds[i].text) {
      free(cmds[i].text);
      cmds[i].text = NULL;
    }
  }
}

void gui_custom_free(void* p) {
  GuiCustomState* cs = (GuiCustomState*)p;
  if (!cs) return;
  gui_frame_cmds_clear(cs->frame_cmds, cs->frame_len);
  free(cs->frame_cmds);
  gui_frame_cmds_clear(cs->build_cmds, cs->build_len);
  free(cs->build_cmds);
  mylang_free(cs->class_name);
  mylang_free(cs->sub_msgs);
  mylang_free(cs);
}

static int gui_custom_parse_hex_rgb(const char* s, uint32_t* out_rgb) {
  if (!s) return 0;
  if (*s == '#') s++;
  if (strlen(s) != 6) return 0;
  uint32_t v = 0;
  for (int i = 0; i < 6; ++i) {
    char c = s[i];
    uint32_t d = 0;
    if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
    else return 0;
    v = (v << 4) | d;
  }
  *out_rgb = v;
  return 1;
}

static int32_t gui_custom_find_class(const char* name) {
  if (!name) return -1;
  for (int32_t i = 0; i < g_gui_custom_class_len; ++i) {
    if (g_gui_custom_classes[i].name &&
        strcmp(g_gui_custom_classes[i].name, name) == 0) {
      return i;
    }
  }
  return -1;
}

#ifdef _WIN32
#define GUI_OT_TAG(a, b, c, d) \
  ((OPENTYPE_TAG)(((uint32_t)(a)) | ((uint32_t)(b) << 8) | \
                  ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24)))

typedef HRESULT (WINAPI *PFN_ScriptItemizeOpenType)(
    const WCHAR*, int, int, const SCRIPT_CONTROL*, const SCRIPT_STATE*,
    SCRIPT_ITEM*, OPENTYPE_TAG*, int*);
typedef HRESULT (WINAPI *PFN_ScriptShapeOpenType)(
    HDC, SCRIPT_CACHE*, SCRIPT_ANALYSIS*, OPENTYPE_TAG, OPENTYPE_TAG, int*,
    TEXTRANGE_PROPERTIES**, int, const WCHAR*, int, int, WORD*,
    SCRIPT_CHARPROP*, WORD*, SCRIPT_GLYPHPROP*, int*);
typedef HRESULT (WINAPI *PFN_ScriptPlaceOpenType)(
    HDC, SCRIPT_CACHE*, SCRIPT_ANALYSIS*, OPENTYPE_TAG, OPENTYPE_TAG, int*,
    TEXTRANGE_PROPERTIES**, int, const WCHAR*, WORD*, SCRIPT_CHARPROP*, int,
    const WORD*, const SCRIPT_GLYPHPROP*, int, int*, GOFFSET*, ABC*);
typedef HRESULT (WINAPI *PFN_ScriptTextOut)(
    const HDC, SCRIPT_CACHE*, int, int, UINT, const RECT*,
    const SCRIPT_ANALYSIS*, const WCHAR*, int, const WORD*, int, const int*,
    const int*, const GOFFSET*);
typedef HRESULT (WINAPI *PFN_ScriptFreeCache)(SCRIPT_CACHE*);

typedef struct GuiUsp10Api {
  int tried;
  int ok;
  PFN_ScriptItemizeOpenType ItemizeOT;
  PFN_ScriptShapeOpenType ShapeOT;
  PFN_ScriptPlaceOpenType PlaceOT;
  PFN_ScriptTextOut TextOut;
  PFN_ScriptFreeCache FreeCache;
} GuiUsp10Api;

static GuiUsp10Api g_gui_usp10 = {0, 0, NULL, NULL, NULL, NULL, NULL};

static int gui_usp10_load(void) {
  if (g_gui_usp10.tried) return g_gui_usp10.ok;
  g_gui_usp10.tried = 1;
  HMODULE mod = GetModuleHandleW(L"usp10.dll");
  if (!mod) mod = LoadLibraryW(L"usp10.dll");
  if (!mod) return 0;
  g_gui_usp10.ItemizeOT = (PFN_ScriptItemizeOpenType)(void*)GetProcAddress(
      mod, "ScriptItemizeOpenType");
  g_gui_usp10.ShapeOT = (PFN_ScriptShapeOpenType)(void*)GetProcAddress(
      mod, "ScriptShapeOpenType");
  g_gui_usp10.PlaceOT = (PFN_ScriptPlaceOpenType)(void*)GetProcAddress(
      mod, "ScriptPlaceOpenType");
  g_gui_usp10.TextOut = (PFN_ScriptTextOut)(void*)GetProcAddress(
      mod, "ScriptTextOut");
  g_gui_usp10.FreeCache = (PFN_ScriptFreeCache)(void*)GetProcAddress(
      mod, "ScriptFreeCache");
  g_gui_usp10.ok = (g_gui_usp10.ItemizeOT && g_gui_usp10.ShapeOT &&
                    g_gui_usp10.PlaceOT && g_gui_usp10.TextOut &&
                    g_gui_usp10.FreeCache) ? 1 : 0;
  return g_gui_usp10.ok;
}

static int gui_wstr_needs_shaping(const wchar_t* s, int len) {
  if (len < 2) return 0;
  for (int i = 0; i < len; ++i) {
    wchar_t ch = s[i];
    if (ch >= 0x80) return 1;
    if (!((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
          (ch >= L'0' && ch <= L'9') || ch == L' ' || ch == L'_')) {
      return 1;
    }
  }
  return 0;
}

static int gui_custom_draw_text_usp(HDC dc, SCRIPT_CACHE* sc, int x, int y,
                                    const wchar_t* wt, int len) {
  if (!gui_usp10_load() || len <= 0 || len > 512) return 0;

  OPENTYPE_FEATURE_RECORD feats[2];
  feats[0].tagFeature = GUI_OT_TAG('c', 'a', 'l', 't');
  feats[0].lParameter = 1;
  feats[1].tagFeature = GUI_OT_TAG('l', 'i', 'g', 'a');
  feats[1].lParameter = 1;
  TEXTRANGE_PROPERTIES trp;
  trp.potfRecords = feats;
  trp.cotfRecords = 2;

  WORD log_clust[512];
  SCRIPT_CHARPROP char_props[512];
  WORD glyphs[1024];
  SCRIPT_GLYPHPROP glyph_props[1024];
  int advances[1024];
  GOFFSET offsets[1024];

  int all_ascii = 1;
  for (int i = 0; i < len; ++i) {
    if (wt[i] >= 0x80) {
      all_ascii = 0;
      break;
    }
  }

  /* For all-ASCII spans, shape as a single DFLT run so ScriptItemizeOpenType
   * does not split operator pairs like '->', '<=', '>=' across script items. */
  if (all_ascii) {
    SCRIPT_ANALYSIS sa;
    memset(&sa, 0, sizeof(sa));
    OPENTYPE_TAG stag = GUI_OT_TAG('D', 'F', 'L', 'T');
    TEXTRANGE_PROPERTIES* prp[1] = {&trp};
    int rc_lens[1] = {len};
    int nglyphs = 0;
    HRESULT hr = g_gui_usp10.ShapeOT(dc, sc, &sa, stag, 0, rc_lens, prp, 1, wt,
                                     len, 1024, log_clust, char_props, glyphs,
                                     glyph_props, &nglyphs);
    if (FAILED(hr) || nglyphs <= 0) return 0;
    ABC abc;
    memset(&abc, 0, sizeof(abc));
    hr = g_gui_usp10.PlaceOT(dc, sc, &sa, stag, 0, rc_lens, prp, 1, wt,
                             log_clust, char_props, len, glyphs, glyph_props,
                             nglyphs, advances, offsets, &abc);
    if (FAILED(hr)) return 0;
    hr = g_gui_usp10.TextOut(dc, sc, x, y, 0, NULL, &sa, NULL, 0, glyphs,
                             nglyphs, advances, NULL, offsets);
    return SUCCEEDED(hr) ? 1 : 0;
  }

  SCRIPT_ITEM items[65];
  OPENTYPE_TAG script_tags[65];
  int n_items = 0;
  HRESULT hr = g_gui_usp10.ItemizeOT(wt, len, 64, NULL, NULL, items,
                                     script_tags, &n_items);
  if (FAILED(hr) || n_items <= 0) return 0;

  int cur_x = x;
  for (int i = 0; i < n_items; ++i) {
    int c0 = items[i].iCharPos;
    int clen = items[i + 1].iCharPos - c0;
    if (clen <= 0) continue;
    TEXTRANGE_PROPERTIES* prp[1] = {&trp};
    int rc_lens[1] = {clen};
    int nglyphs = 0;
    SCRIPT_ANALYSIS sa = items[i].a;
    OPENTYPE_TAG stag = script_tags[i];
    hr = g_gui_usp10.ShapeOT(dc, sc, &sa, stag, 0, rc_lens, prp, 1, wt + c0,
                             clen, 1024, log_clust, char_props, glyphs,
                             glyph_props, &nglyphs);
    if (FAILED(hr) || nglyphs <= 0) return 0;
    ABC abc;
    memset(&abc, 0, sizeof(abc));
    hr = g_gui_usp10.PlaceOT(dc, sc, &sa, stag, 0, rc_lens, prp, 1, wt + c0,
                             log_clust, char_props, clen, glyphs, glyph_props,
                             nglyphs, advances, offsets, &abc);
    if (FAILED(hr)) return 0;
    hr = g_gui_usp10.TextOut(dc, sc, cur_x, y, 0, NULL, &sa, NULL, 0, glyphs,
                             nglyphs, advances, NULL, offsets);
    if (FAILED(hr)) return 0;
    for (int g = 0; g < nglyphs; ++g) cur_x += advances[g];
  }
  return 1;
}

static wchar_t* gui_custom_utf8_to_wide(const char* s) {
  if (!s) s = "";
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  if (n <= 0) return NULL;
  wchar_t* w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (!w) return NULL;
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}

static LPWSTR gui_custom_cursor_id(const char* cursor) {
  if (!cursor || !cursor[0] || strcmp(cursor, "arrow") == 0) return MAKEINTRESOURCEW(32512); /* IDC_ARROW */
  if (strcmp(cursor, "ibeam") == 0) return MAKEINTRESOURCEW(32513);   /* IDC_IBEAM */
  if (strcmp(cursor, "wait") == 0) return MAKEINTRESOURCEW(32514);    /* IDC_WAIT */
  if (strcmp(cursor, "cross") == 0) return MAKEINTRESOURCEW(32515);   /* IDC_CROSS */
  if (strcmp(cursor, "sizewe") == 0) return MAKEINTRESOURCEW(32644);  /* IDC_SIZEWE */
  if (strcmp(cursor, "sizens") == 0) return MAKEINTRESOURCEW(32645);  /* IDC_SIZENS */
  if (strcmp(cursor, "sizeall") == 0) return MAKEINTRESOURCEW(32646); /* IDC_SIZEALL */
  if (strcmp(cursor, "hand") == 0) return MAKEINTRESOURCEW(32649);    /* IDC_HAND */
  return MAKEINTRESOURCEW(32512);
}

static LRESULT CALLBACK mylang_gui_custom_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  MylangGuiWindow* win = (MylangGuiWindow*)GetPropW(hwnd, L"MylangGuiWin");
  int32_t wid = (int32_t)(intptr_t)GetPropW(hwnd, L"MylangGuiWid");
  GuiWidget* gw = (win && wid > 0) ? gui_find_widget(win, wid) : NULL;
  GuiCustomState* cs = (gw && gw->kind == GUI_W_CUSTOM)
                           ? (GuiCustomState*)gw->custom_state
                           : NULL;
  if (cs && msg == WM_GETDLGCODE) {
    int wants_keys = 0;
    for (int32_t i = 0; i < cs->sub_len; ++i) {
      if (cs->sub_msgs[i] == WM_CHAR || cs->sub_msgs[i] == WM_KEYDOWN) {
        wants_keys = 1;
        break;
      }
    }
    if (wants_keys) {
      return DLGC_WANTALLKEYS | DLGC_WANTARROWS | DLGC_WANTCHARS | DLGC_WANTTAB;
    }
  }
  if (cs && msg == WM_LBUTTONDOWN) {
    SetFocus(hwnd);
  }
  if (cs && msg == WM_KILLFOCUS) {
    cs->caret_created = 0;
    cs->caret_visible = 0;
  }
  if (cs && msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT &&
      cs->cursor_name[0]) {
    SetCursor(LoadCursorW(NULL, gui_custom_cursor_id(cs->cursor_name)));
    return TRUE;
  }
  if (cs && !win->suppress_events) {
    for (int32_t i = 0; i < cs->sub_len; ++i) {
      if (cs->sub_msgs[i] == (int32_t)msg) {
        gui_ev_push_custom(win, wid, GUI_EVK_CUSTOM_MSG, (int32_t)msg,
                           (int64_t)wp, (int64_t)lp);
        break;
      }
    }
  }
  if (cs && cs->frame_len > 0) {
    if (msg == WM_ERASEBKGND) {
      return 1;
    }
    if (msg == WM_PAINT) {
      PAINTSTRUCT ps;
      HDC target_dc = BeginPaint(hwnd, &ps);
      RECT rc;
      GetClientRect(hwnd, &rc);
      int32_t w = (int32_t)(rc.right - rc.left);
      int32_t h = (int32_t)(rc.bottom - rc.top);
      HDC draw_dc = target_dc;
      HDC mem_dc = NULL;
      HBITMAP mem_bmp = NULL;
      HGDIOBJ old_bmp = NULL;
      if (target_dc && w > 0 && h > 0) {
        mem_dc = CreateCompatibleDC(target_dc);
        if (mem_dc) {
          mem_bmp = CreateCompatibleBitmap(target_dc, w, h);
          if (mem_bmp) {
            old_bmp = SelectObject(mem_dc, mem_bmp);
            draw_dc = mem_dc;
          } else {
            DeleteDC(mem_dc);
            mem_dc = NULL;
          }
        }
      }
      if (draw_dc) {
        wchar_t wfam[64];
        if (cs->font_family[0]) {
          int n = MultiByteToWideChar(CP_UTF8, 0, cs->font_family, -1, wfam, 64);
          if (n <= 0) wcscpy(wfam, L"Consolas");
        } else {
          wcscpy(wfam, L"Consolas");
        }
        int fsz = cs->font_size > 0 ? cs->font_size : 15;
        HFONT font = CreateFontW(
            -fsz, 0, 0, 0, cs->font_bold ? FW_SEMIBOLD : FW_NORMAL, FALSE,
            FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
            wfam);
        HGDIOBJ old_font = font ? SelectObject(draw_dc, font) : NULL;
        SetBkMode(draw_dc, TRANSPARENT);
        /* Pre-fill full client rect with the frame's background color so
         * widening a custom control during live resize never exposes stale
         * or uninitialized offscreen bitmap pixels. */
        if (cs->frame_len > 0 && cs->frame_cmds[0].kind == GUI_FCMD_FILL_RECT) {
          uint32_t bg_rgb = cs->frame_cmds[0].rgb;
          HBRUSH bg_br = CreateSolidBrush(RGB((bg_rgb >> 16) & 0xFF,
                                              (bg_rgb >> 8) & 0xFF,
                                              bg_rgb & 0xFF));
          if (bg_br) {
            RECT full_rc = {0, 0, w, h};
            FillRect(draw_dc, &full_rc, bg_br);
            DeleteObject(bg_br);
          }
        }
        SCRIPT_CACHE paint_sc = NULL;
        for (int32_t i = 0; i < cs->frame_len; ++i) {
          GuiFrameCmd* c = &cs->frame_cmds[i];
          COLORREF cr = RGB((c->rgb >> 16) & 0xFF, (c->rgb >> 8) & 0xFF,
                            c->rgb & 0xFF);
          if (c->kind == GUI_FCMD_FILL_RECT) {
            HBRUSH br = CreateSolidBrush(cr);
            if (br) {
              RECT r = {c->a, c->b, c->a + c->c, c->b + c->d};
              FillRect(draw_dc, &r, br);
              DeleteObject(br);
            }
          } else if (c->kind == GUI_FCMD_DRAW_RECT) {
            HPEN pen = CreatePen(PS_SOLID, c->extra > 0 ? c->extra : 1, cr);
            if (pen) {
              HGDIOBJ op = SelectObject(draw_dc, pen);
              HGDIOBJ ob = SelectObject(draw_dc, GetStockObject(NULL_BRUSH));
              Rectangle(draw_dc, c->a, c->b, c->a + c->c, c->b + c->d);
              SelectObject(draw_dc, ob);
              SelectObject(draw_dc, op);
              DeleteObject(pen);
            }
          } else if (c->kind == GUI_FCMD_DRAW_LINE) {
            HPEN pen = CreatePen(PS_SOLID, c->extra > 0 ? c->extra : 1, cr);
            if (pen) {
              HGDIOBJ op = SelectObject(draw_dc, pen);
              MoveToEx(draw_dc, c->a, c->b, NULL);
              LineTo(draw_dc, c->c, c->d);
              SelectObject(draw_dc, op);
              DeleteObject(pen);
            }
          } else if (c->kind == GUI_FCMD_TEXT_AT && c->text && c->text[0]) {
            wchar_t stack_buf[256];
            int wlen = MultiByteToWideChar(CP_UTF8, 0, c->text, -1, NULL, 0);
            if (wlen > 1) {
              wchar_t* wt = stack_buf;
              if (wlen > 256) {
                wt = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
              }
              if (wt) {
                MultiByteToWideChar(CP_UTF8, 0, c->text, -1, wt, wlen);
                SetTextColor(draw_dc, cr);
                int clen = wlen - 1;
                if (!cs->font_ligatures || !gui_wstr_needs_shaping(wt, clen) ||
                    !gui_custom_draw_text_usp(draw_dc, &paint_sc, c->a, c->b,
                                              wt, clen)) {
                  TextOutW(draw_dc, c->a, c->b, wt, clen);
                }
                if (wt != stack_buf) free(wt);
              }
            }
          } else if (c->kind == GUI_FCMD_CLIP) {
            HRGN rgn = CreateRectRgn(c->a, c->b, c->a + c->c, c->b + c->d);
            if (rgn) {
              SelectClipRgn(draw_dc, rgn);
              DeleteObject(rgn);
            }
          } else if (c->kind == GUI_FCMD_CLEAR_CLIP) {
            SelectClipRgn(draw_dc, NULL);
          } else if (c->kind == GUI_FCMD_FILL_CIRCLE) {
            HBRUSH br = CreateSolidBrush(cr);
            HPEN pen = CreatePen(PS_SOLID, 1, cr);
            if (br && pen) {
              HGDIOBJ ob = SelectObject(draw_dc, br);
              HGDIOBJ op = SelectObject(draw_dc, pen);
              Ellipse(draw_dc, c->a - c->c, c->b - c->c, c->a + c->c,
                      c->b + c->c);
              SelectObject(draw_dc, op);
              SelectObject(draw_dc, ob);
            }
            if (pen) DeleteObject(pen);
            if (br) DeleteObject(br);
          }
        }
        SelectClipRgn(draw_dc, NULL);
        if (paint_sc && g_gui_usp10.FreeCache) {
          g_gui_usp10.FreeCache(&paint_sc);
        }
        if (old_font) SelectObject(draw_dc, old_font);
        if (font) DeleteObject(font);
      }
      if (mem_dc && target_dc) {
        BitBlt(target_dc, 0, 0, w, h, draw_dc, 0, 0, SRCCOPY);
        SelectObject(mem_dc, old_bmp);
        DeleteObject(mem_bmp);
        DeleteDC(mem_dc);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
  }
  if (msg == WM_NCDESTROY) {
    RemovePropW(hwnd, L"MylangGuiWin");
    RemovePropW(hwnd, L"MylangGuiWid");
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

#define GUI_CUSTOM_SUBCLASS_ID ((UINT_PTR)0x4D594C01u)

static LRESULT CALLBACK mylang_gui_custom_subproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp,
                                                  UINT_PTR uIdSubclass,
                                                  DWORD_PTR dwRefData) {
  (void)dwRefData;
  MylangGuiWindow* win = (MylangGuiWindow*)GetPropW(hwnd, L"MylangGuiWin");
  int32_t wid = (int32_t)(intptr_t)GetPropW(hwnd, L"MylangGuiWid");
  if (win && wid > 0 && !win->suppress_events) {
    GuiWidget* gw = gui_find_widget(win, wid);
    if (gw && gw->kind == GUI_W_CUSTOM && gw->custom_state) {
      GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
      for (int32_t i = 0; i < cs->sub_len; ++i) {
        if (cs->sub_msgs[i] == (int32_t)msg) {
          gui_ev_push_custom(win, wid, GUI_EVK_CUSTOM_MSG, (int32_t)msg,
                             (int64_t)wp, (int64_t)lp);
          break;
        }
      }
    }
  }
  if (msg == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, mylang_gui_custom_subproc, uIdSubclass);
    RemovePropW(hwnd, L"MylangGuiWin");
    RemovePropW(hwnd, L"MylangGuiWid");
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}
#endif

int32_t mylang_gui_register_class(const char* name, void* wndproc,
                                  const char* bg_color, const char* cursor,
                                  int32_t double_clicks) {
  if (!name || !name[0]) return 0;
  if (gui_custom_find_class(name) >= 0) return 1; /* already registered */

#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  if (!wname) return 0;
  HBRUSH owned_brush = NULL;
  HBRUSH hbr = (HBRUSH)(COLOR_WINDOW + 1);
  uint32_t rgb = 0;
  if (bg_color && (strcmp(bg_color, "none") == 0 ||
                   strcmp(bg_color, "transparent") == 0)) {
    hbr = NULL;
  } else if (bg_color && bg_color[0] &&
             gui_custom_parse_hex_rgb(bg_color, &rgb)) {
    owned_brush = CreateSolidBrush(
        RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    if (owned_brush) hbr = owned_brush;
  }
  WNDCLASSEXW wc;
  memset(&wc, 0, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | (double_clicks ? CS_DBLCLKS : 0);
  wc.lpfnWndProc = wndproc ? (WNDPROC)wndproc : mylang_gui_custom_wndproc;
  wc.hInstance = GetModuleHandleW(NULL);
  wc.hCursor = LoadCursorW(NULL, gui_custom_cursor_id(cursor));
  wc.hbrBackground = hbr;
  wc.lpszClassName = wname;
  ATOM atom = RegisterClassExW(&wc);
  free(wname);
  if (!atom) {
    if (owned_brush) DeleteObject(owned_brush);
    return 0;
  }
#else
  (void)wndproc;
  (void)bg_color;
  (void)cursor;
  (void)double_clicks;
#endif

  if (g_gui_custom_class_len >= g_gui_custom_class_cap) {
    int32_t ncap = g_gui_custom_class_cap ? g_gui_custom_class_cap * 2 : 8;
    GuiCustomClassEntry* ne = (GuiCustomClassEntry*)realloc(
        g_gui_custom_classes, (size_t)ncap * sizeof(GuiCustomClassEntry));
    if (!ne) return 0;
    g_gui_custom_classes = ne;
    g_gui_custom_class_cap = ncap;
  }
  GuiCustomClassEntry* e = &g_gui_custom_classes[g_gui_custom_class_len++];
  e->name = (char*)malloc(strlen(name) + 1);
  if (e->name) strcpy(e->name, name);
  e->managed = (wndproc == NULL) ? 1 : 0;
#ifdef _WIN32
  e->owned_brush = owned_brush;
#endif
  return 1;
}

int32_t mylang_gui_is_class_registered(const char* name) {
  if (!name || !name[0]) return 0;
  if (gui_custom_find_class(name) >= 0) return 1;
#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  if (!wname) return 0;
  WNDCLASSEXW wc;
  memset(&wc, 0, sizeof(wc));
  wc.cbSize = sizeof(wc);
  BOOL found = GetClassInfoExW(GetModuleHandleW(NULL), wname, &wc) ||
               GetClassInfoExW(NULL, wname, &wc);
  free(wname);
  return found ? 1 : 0;
#else
  return 0;
#endif
}

int32_t mylang_gui_load_control_dll(const char* dll_name) {
  if (!dll_name || !dll_name[0]) return 0;
#ifdef _WIN32
  wchar_t* wdll = gui_custom_utf8_to_wide(dll_name);
  if (!wdll) return 0;
  HMODULE hmod = LoadLibraryW(wdll);
  free(wdll);
  return hmod ? 1 : 0;
#else
  return 0;
#endif
}

int32_t mylang_gui_unregister_class(const char* name) {
  if (!name || !name[0]) return 0;
  int32_t idx = gui_custom_find_class(name);
#ifdef _WIN32
  wchar_t* wname = gui_custom_utf8_to_wide(name);
  BOOL ok = wname ? UnregisterClassW(wname, GetModuleHandleW(NULL)) : FALSE;
  free(wname);
  if (idx >= 0) {
    if (g_gui_custom_classes[idx].owned_brush) {
      DeleteObject(g_gui_custom_classes[idx].owned_brush);
    }
    free(g_gui_custom_classes[idx].name);
    if (idx + 1 < g_gui_custom_class_len) {
      memmove(&g_gui_custom_classes[idx], &g_gui_custom_classes[idx + 1],
              (size_t)(g_gui_custom_class_len - idx - 1) *
                  sizeof(GuiCustomClassEntry));
    }
    g_gui_custom_class_len--;
  }
  return ok ? 1 : 0;
#else
  if (idx < 0) return 0;
  free(g_gui_custom_classes[idx].name);
  if (idx + 1 < g_gui_custom_class_len) {
    memmove(&g_gui_custom_classes[idx], &g_gui_custom_classes[idx + 1],
            (size_t)(g_gui_custom_class_len - idx - 1) *
                sizeof(GuiCustomClassEntry));
  }
  g_gui_custom_class_len--;
  return 1;
#endif
}

int64_t mylang_gui_def_wndproc(void* hwnd, int32_t msg, int64_t wp, int64_t lp) {
#ifdef _WIN32
  return (int64_t)DefWindowProcW((HWND)hwnd, (UINT)msg, (WPARAM)wp, (LPARAM)lp);
#else
  (void)hwnd;
  (void)msg;
  (void)wp;
  (void)lp;
  return 0;
#endif
}

int64_t mylang_gui_def_subclass_proc(void* hwnd, int32_t msg, int64_t wp,
                                     int64_t lp) {
#ifdef _WIN32
  return (int64_t)DefSubclassProc((HWND)hwnd, (UINT)msg, (WPARAM)wp, (LPARAM)lp);
#else
  (void)hwnd;
  (void)msg;
  (void)wp;
  (void)lp;
  return 0;
#endif
}

void* mylang_gui_hwnd_user_data(void* hwnd) {
#ifdef _WIN32
  if (!hwnd) return NULL;
  return (void*)GetWindowLongPtrW((HWND)hwnd, GWLP_USERDATA);
#else
  (void)hwnd;
  return NULL;
#endif
}

void mylang_gui_hwnd_set_user_data(void* hwnd, void* data) {
#ifdef _WIN32
  if (hwnd) SetWindowLongPtrW((HWND)hwnd, GWLP_USERDATA, (LONG_PTR)data);
#else
  (void)hwnd;
  (void)data;
#endif
}

int32_t mylang_gui_add_custom(void* wp, const char* class_name,
                              const char* text, int32_t x, int32_t y,
                              int32_t w, int32_t h, int32_t style,
                              int32_t ex_style) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || !class_name || !class_name[0]) return 0;
  if (w <= 0) w = 240;
  if (h <= 0) h = 160;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_CUSTOM, text ? text : "", x, y, w, h);
  if (!gw) return 0;
  GuiCustomState* cs = (GuiCustomState*)mylang_calloc(1, sizeof(GuiCustomState));
  if (!cs) exit(1);
  cs->class_name = gui_strdup(class_name);
  strcpy(cs->font_family, "Consolas");
  cs->font_size = 15;
  cs->char_w = 8;
  cs->line_h = 18;
  int32_t cidx = gui_custom_find_class(class_name);
  cs->uses_managed = (cidx >= 0 && g_gui_custom_classes[cidx].managed) ? 1 : 0;
  gw->custom_state = cs;
#ifdef _WIN32
  wchar_t* wcls = gui_custom_utf8_to_wide(class_name);
  if (wcls) {
    gui_create_win32_ctrl(win, gw, wcls,
                          WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | (DWORD)style,
                          (DWORD)ex_style, gw->h);
    free(wcls);
  }
  if (gw->hwnd) {
    SetPropW(gw->hwnd, L"MylangGuiWin", (HANDLE)win);
    SetPropW(gw->hwnd, L"MylangGuiWid", (HANDLE)(intptr_t)gw->id);
  }
#else
  (void)style;
  (void)ex_style;
#endif
  return gw->id;
}

void* mylang_gui_custom_hwnd(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return NULL;
#ifdef _WIN32
  return (void*)gw->hwnd;
#else
  return NULL;
#endif
}

int32_t mylang_gui_custom_width(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) return (int32_t)(rc.right - rc.left);
  }
#endif
  return gw->w;
}

int32_t mylang_gui_custom_height(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) return (int32_t)(rc.bottom - rc.top);
  }
#endif
  return gw->h;
}

int64_t mylang_gui_custom_send_msg(void* wp, int32_t id, int32_t msg,
                                   int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    return (int64_t)SendMessageW(gw->hwnd, (UINT)msg, (WPARAM)wp_arg,
                                 (LPARAM)lp_arg);
  }
#else
  (void)msg;
  (void)wp_arg;
  (void)lp_arg;
#endif
  return 0;
}

int32_t mylang_gui_custom_post_msg(void* wp, int32_t id, int32_t msg,
                                   int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    return PostMessageW(gw->hwnd, (UINT)msg, (WPARAM)wp_arg, (LPARAM)lp_arg)
               ? 1
               : 0;
  }
#else
  (void)msg;
  (void)wp_arg;
  (void)lp_arg;
#endif
  return 0;
}

void mylang_gui_custom_invalidate(void* wp, int32_t id, int32_t erase) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
#ifdef _WIN32
  if (gw->hwnd) InvalidateRect(gw->hwnd, NULL, erase ? TRUE : FALSE);
#else
  (void)erase;
#endif
}

void mylang_gui_custom_set_user_data(void* wp, int32_t id, void* data) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  cs->user_data = data;
#ifdef _WIN32
  if (gw->hwnd) SetWindowLongPtrW(gw->hwnd, GWLP_USERDATA, (LONG_PTR)data);
#endif
}

void* mylang_gui_custom_user_data(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return NULL;
  return ((GuiCustomState*)gw->custom_state)->user_data;
}

int32_t mylang_gui_custom_subclass(void* wp, int32_t id, void* subproc);

void mylang_gui_custom_subscribe_msg(void* wp, int32_t id, int32_t msg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (!cs->uses_managed && !cs->subclassed) {
    mylang_gui_custom_subclass(wp, id, NULL);
  }
  for (int32_t i = 0; i < cs->sub_len; ++i) {
    if (cs->sub_msgs[i] == msg) return;
  }
  if (cs->sub_len >= cs->sub_cap) {
    int32_t ncap = cs->sub_cap ? cs->sub_cap * 2 : 8;
    int32_t* nm = (int32_t*)mylang_realloc(cs->sub_msgs,
                                           (size_t)ncap * sizeof(int32_t));
    if (!nm) exit(1);
    cs->sub_msgs = nm;
    cs->sub_cap = ncap;
  }
  cs->sub_msgs[cs->sub_len++] = msg;
}

void mylang_gui_custom_unsubscribe_msg(void* wp, int32_t id, int32_t msg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  for (int32_t i = 0; i < cs->sub_len; ++i) {
    if (cs->sub_msgs[i] == msg) {
      if (i + 1 < cs->sub_len) {
        memmove(&cs->sub_msgs[i], &cs->sub_msgs[i + 1],
                (size_t)(cs->sub_len - i - 1) * sizeof(int32_t));
      }
      cs->sub_len--;
      return;
    }
  }
}

int32_t mylang_gui_custom_subclass(void* wp, int32_t id, void* subproc) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 0;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
#ifdef _WIN32
  if (gw->hwnd) {
    if (cs->subclassed) {
      SUBCLASSPROC old_proc =
          cs->subproc ? (SUBCLASSPROC)cs->subproc : mylang_gui_custom_subproc;
      RemoveWindowSubclass(gw->hwnd, old_proc, GUI_CUSTOM_SUBCLASS_ID);
      cs->subclassed = 0;
      cs->subproc = NULL;
    }
    SUBCLASSPROC next_proc =
        subproc ? (SUBCLASSPROC)subproc : mylang_gui_custom_subproc;
    if (!SetWindowSubclass(gw->hwnd, next_proc, GUI_CUSTOM_SUBCLASS_ID,
                           (DWORD_PTR)cs->user_data)) {
      return 0;
    }
  }
#endif
  cs->subclassed = 1;
  cs->subproc = subproc;
  return 1;
}

int32_t mylang_gui_custom_unsubclass(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 0;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (!cs->subclassed) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    SUBCLASSPROC old_proc =
        cs->subproc ? (SUBCLASSPROC)cs->subproc : mylang_gui_custom_subproc;
    RemoveWindowSubclass(gw->hwnd, old_proc, GUI_CUSTOM_SUBCLASS_ID);
  }
#endif
  cs->subclassed = 0;
  cs->subproc = NULL;
  return 1;
}

void mylang_gui_custom_simulate_notify(void* wp, int32_t id, int32_t code,
                                       int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  gui_ev_push_custom(win, id, GUI_EVK_CUSTOM_NOTIFY, code, wp_arg, lp_arg);
}

void mylang_gui_custom_simulate_msg(void* wp, int32_t id, int32_t msg,
                                    int64_t wp_arg, int64_t lp_arg) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  gui_ev_push_custom(win, id, GUI_EVK_CUSTOM_MSG, msg, wp_arg, lp_arg);
}

int32_t mylang_gui_last_event_code(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_code : 0;
}

int64_t mylang_gui_last_event_wparam(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_wparam : 0;
}

int64_t mylang_gui_last_event_lparam(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  return win ? win->last_ev_lparam : 0;
}

/* ---------- Flicker-free double-buffered PaintContext for WM_PAINT ---------- */

typedef struct GuiPaintCtx {
  int32_t w;
  int32_t h;
  int32_t char_w;
  int32_t line_h;
#ifdef _WIN32
  HWND hwnd;
  PAINTSTRUCT ps;
  HDC target_dc;
  HDC draw_dc;
  HBITMAP mem_bmp;
  HGDIOBJ old_bmp;
  HFONT cached_font;
  HGDIOBJ old_font;
  int32_t double_buffered;
#endif
} GuiPaintCtx;

#ifdef _WIN32
static COLORREF gui_paint_color(const char* hex) {
  uint32_t rgb = 0;
  if (!gui_custom_parse_hex_rgb(hex, &rgb)) return RGB(0, 0, 0);
  return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}
#endif

void* mylang_gui_paint_begin(void* hwnd_ptr) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)calloc(1, sizeof(GuiPaintCtx));
  if (!ctx) return NULL;
  ctx->char_w = 8;
  ctx->line_h = 16;
#ifdef _WIN32
  if (hwnd_ptr) {
    ctx->hwnd = (HWND)hwnd_ptr;
    ctx->target_dc = BeginPaint(ctx->hwnd, &ctx->ps);
    RECT rc;
    memset(&rc, 0, sizeof(rc));
    GetClientRect(ctx->hwnd, &rc);
    ctx->w = (int32_t)(rc.right - rc.left);
    ctx->h = (int32_t)(rc.bottom - rc.top);
    ctx->draw_dc = ctx->target_dc;
    if (ctx->target_dc && ctx->w > 0 && ctx->h > 0) {
      HDC mem = CreateCompatibleDC(ctx->target_dc);
      if (mem) {
        HBITMAP bmp = CreateCompatibleBitmap(ctx->target_dc, ctx->w, ctx->h);
        if (bmp) {
          ctx->old_bmp = SelectObject(mem, bmp);
          ctx->mem_bmp = bmp;
          ctx->draw_dc = mem;
          ctx->double_buffered = 1;
        } else {
          DeleteDC(mem);
        }
      }
    }
  }
#else
  (void)hwnd_ptr;
#endif
  return (void*)ctx;
}

int32_t mylang_gui_paint_width(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->w : 0;
}

int32_t mylang_gui_paint_height(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->h : 0;
}

void* mylang_gui_paint_hdc(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
#ifdef _WIN32
  return ctx ? (void*)ctx->draw_dc : NULL;
#else
  (void)ctx;
  return NULL;
#endif
}

void mylang_gui_paint_fill_rect(void* p, int32_t x, int32_t y, int32_t w,
                                int32_t h, const char* color) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  HBRUSH br = CreateSolidBrush(gui_paint_color(color));
  if (!br) return;
  RECT rc = {x, y, x + w, y + h};
  FillRect(ctx->draw_dc, &rc, br);
  DeleteObject(br);
#else
  (void)x; (void)y; (void)color;
#endif
}

void mylang_gui_paint_draw_rect(void* p, int32_t x, int32_t y, int32_t w,
                                int32_t h, const char* color,
                                int32_t thickness) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (thickness < 1) thickness = 1;
  HPEN pen = CreatePen(PS_SOLID, thickness, gui_paint_color(color));
  if (!pen) return;
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  HGDIOBJ old_br = SelectObject(ctx->draw_dc, GetStockObject(NULL_BRUSH));
  Rectangle(ctx->draw_dc, x, y, x + w, y + h);
  SelectObject(ctx->draw_dc, old_br);
  SelectObject(ctx->draw_dc, old_pen);
  DeleteObject(pen);
#else
  (void)x; (void)y; (void)color; (void)thickness;
#endif
}

void mylang_gui_paint_fill_round_rect(void* p, int32_t x, int32_t y, int32_t w,
                                      int32_t h, int32_t radius,
                                      const char* color) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || w <= 0 || h <= 0) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (radius < 0) radius = 0;
  COLORREF cr = gui_paint_color(color);
  HBRUSH br = CreateSolidBrush(cr);
  HPEN pen = CreatePen(PS_SOLID, 1, cr);
  HGDIOBJ old_br = SelectObject(ctx->draw_dc, br);
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  RoundRect(ctx->draw_dc, x, y, x + w, y + h, radius * 2, radius * 2);
  SelectObject(ctx->draw_dc, old_pen);
  SelectObject(ctx->draw_dc, old_br);
  DeleteObject(pen);
  DeleteObject(br);
#else
  (void)x; (void)y; (void)radius; (void)color;
#endif
}

void mylang_gui_paint_draw_line(void* p, int32_t x1, int32_t y1, int32_t x2,
                                int32_t y2, const char* color,
                                int32_t thickness) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (thickness < 1) thickness = 1;
  HPEN pen = CreatePen(PS_SOLID, thickness, gui_paint_color(color));
  if (!pen) return;
  HGDIOBJ old_pen = SelectObject(ctx->draw_dc, pen);
  MoveToEx(ctx->draw_dc, x1, y1, NULL);
  LineTo(ctx->draw_dc, x2, y2);
  SelectObject(ctx->draw_dc, old_pen);
  DeleteObject(pen);
#else
  (void)x1; (void)y1; (void)x2; (void)y2; (void)color; (void)thickness;
#endif
}

void mylang_gui_paint_draw_text(void* p, const char* text, int32_t x, int32_t y,
                                int32_t w, int32_t h, const char* color,
                                const char* align, int32_t font_size,
                                int32_t bold) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || !text) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  wchar_t* wtext = gui_custom_utf8_to_wide(text);
  if (!wtext) return;
  HFONT custom_font = NULL;
  HGDIOBJ old_font = NULL;
  if (font_size > 0 || bold) {
    int sz = font_size > 0 ? font_size : 14;
    custom_font = CreateFontW(-sz, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL,
                              FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                              L"Segoe UI");
    if (custom_font) old_font = SelectObject(ctx->draw_dc, custom_font);
  } else {
    old_font = SelectObject(ctx->draw_dc, GetStockObject(DEFAULT_GUI_FONT));
  }
  UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
  if (align && strcmp(align, "center") == 0) fmt |= DT_CENTER;
  else if (align && strcmp(align, "right") == 0) fmt |= DT_RIGHT;
  else fmt |= DT_LEFT;
  SetBkMode(ctx->draw_dc, TRANSPARENT);
  SetTextColor(ctx->draw_dc, gui_paint_color(color));
  RECT rc = {x, y, x + w, y + h};
  DrawTextW(ctx->draw_dc, wtext, -1, &rc, fmt);
  if (old_font) SelectObject(ctx->draw_dc, old_font);
  if (custom_font) DeleteObject(custom_font);
  free(wtext);
#else
  (void)x; (void)y; (void)w; (void)h; (void)color; (void)align;
  (void)font_size; (void)bold;
#endif
}

void mylang_gui_paint_end(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (ctx->cached_font) {
    if (ctx->draw_dc && ctx->old_font) {
      SelectObject(ctx->draw_dc, ctx->old_font);
    }
    DeleteObject(ctx->cached_font);
    ctx->cached_font = NULL;
  }
  if (ctx->draw_dc) {
    SelectClipRgn(ctx->draw_dc, NULL);
  }
  if (ctx->double_buffered && ctx->target_dc && ctx->draw_dc) {
    BitBlt(ctx->target_dc, 0, 0, ctx->w, ctx->h, ctx->draw_dc, 0, 0, SRCCOPY);
    SelectObject(ctx->draw_dc, ctx->old_bmp);
    DeleteObject(ctx->mem_bmp);
    DeleteDC(ctx->draw_dc);
  }
  if (ctx->hwnd) {
    EndPaint(ctx->hwnd, &ctx->ps);
  }
#endif
  free(ctx);
}

void mylang_gui_paint_set_font(void* p, const char* family, int32_t size,
                               int32_t bold) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
  if (size <= 0) size = 15;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  if (ctx->cached_font) {
    if (ctx->old_font) SelectObject(ctx->draw_dc, ctx->old_font);
    DeleteObject(ctx->cached_font);
    ctx->cached_font = NULL;
    ctx->old_font = NULL;
  }
  wchar_t wfam[64];
  if (family && family[0]) {
    int n = MultiByteToWideChar(CP_UTF8, 0, family, -1, wfam, 64);
    if (n <= 0) wcscpy(wfam, L"Consolas");
  } else {
    wcscpy(wfam, L"Consolas");
  }
  HFONT f = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE,
                        FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        FIXED_PITCH | FF_MODERN, wfam);
  if (f) {
    ctx->old_font = SelectObject(ctx->draw_dc, f);
    ctx->cached_font = f;
  }
  TEXTMETRICW tm;
  if (GetTextMetricsW(ctx->draw_dc, &tm)) {
    ctx->char_w = tm.tmAveCharWidth > 0 ? (int32_t)tm.tmAveCharWidth : 8;
    ctx->line_h = (int32_t)(tm.tmHeight + tm.tmExternalLeading);
    if (ctx->line_h < 12) ctx->line_h = 12;
  }
#else
  (void)family;
  ctx->char_w = size / 2 > 4 ? size / 2 : 8;
  ctx->line_h = size + 3;
  (void)bold;
#endif
}

int32_t mylang_gui_paint_char_width(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->char_w : 8;
}

int32_t mylang_gui_paint_line_height(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  return ctx ? ctx->line_h : 16;
}

void mylang_gui_paint_draw_text_at(void* p, const char* text, int32_t x,
                                   int32_t y, const char* color) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx || !text || !text[0]) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  wchar_t stack_buf[256];
  int wlen = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
  if (wlen <= 1) return;
  wchar_t* wtext = stack_buf;
  if (wlen > 256) {
    wtext = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wtext) return;
  }
  MultiByteToWideChar(CP_UTF8, 0, text, -1, wtext, wlen);
  SetBkMode(ctx->draw_dc, TRANSPARENT);
  SetTextColor(ctx->draw_dc, gui_paint_color(color));
  TextOutW(ctx->draw_dc, x, y, wtext, wlen - 1);
  if (wtext != stack_buf) free(wtext);
#else
  (void)x;
  (void)y;
  (void)color;
#endif
}

void mylang_gui_paint_set_clip(void* p, int32_t x, int32_t y, int32_t w,
                               int32_t h) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (!ctx->draw_dc) return;
  HRGN rgn = CreateRectRgn(x, y, x + w, y + h);
  if (rgn) {
    SelectClipRgn(ctx->draw_dc, rgn);
    DeleteObject(rgn);
  }
#else
  (void)x;
  (void)y;
  (void)w;
  (void)h;
#endif
}

void mylang_gui_paint_clear_clip(void* p) {
  GuiPaintCtx* ctx = (GuiPaintCtx*)p;
  if (!ctx) return;
#ifdef _WIN32
  if (ctx->draw_dc) SelectClipRgn(ctx->draw_dc, NULL);
#endif
}

/* ---------- Caret, Scrollbar & Keyboard/Mouse Helpers ---------- */

void mylang_gui_custom_create_caret(void* wp, int32_t id, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
#ifdef _WIN32
  if (gw->hwnd && GetFocus() == gw->hwnd) {
    CreateCaret(gw->hwnd, NULL, w > 0 ? w : 2, h > 0 ? h : 16);
    ShowCaret(gw->hwnd);
    if (cs) {
      cs->caret_created = 1;
      cs->caret_visible = 1;
    }
  }
#else
  (void)cs;
  (void)w;
  (void)h;
#endif
}

void mylang_gui_custom_set_caret_pos(void* wp, int32_t id, int32_t x, int32_t y) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
#ifdef _WIN32
  if (gw->hwnd && GetFocus() == gw->hwnd) {
    SetCaretPos(x, y);
  }
#else
  (void)x;
  (void)y;
#endif
}

void mylang_gui_custom_show_caret(void* wp, int32_t id, int32_t show) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
#ifdef _WIN32
  if (gw->hwnd && GetFocus() == gw->hwnd) {
    if (show) {
      if (cs && !cs->caret_created) {
        int32_t ch = cs->line_h > 0 ? cs->line_h : 16;
        CreateCaret(gw->hwnd, NULL, 2, ch);
        cs->caret_created = 1;
        cs->caret_visible = 0;
      }
      if (!cs || !cs->caret_visible) {
        ShowCaret(gw->hwnd);
        if (cs) cs->caret_visible = 1;
      }
    } else {
      if (!cs || (cs->caret_created && cs->caret_visible)) {
        HideCaret(gw->hwnd);
        if (cs) cs->caret_visible = 0;
      }
    }
  }
#else
  (void)cs;
  (void)show;
#endif
}

void mylang_gui_custom_destroy_caret(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
#ifdef _WIN32
  if (gw->hwnd && (!cs || cs->caret_created)) DestroyCaret();
#endif
  if (cs) {
    cs->caret_created = 0;
    cs->caret_visible = 0;
  }
}

void mylang_gui_custom_set_cursor(void* wp, int32_t id, const char* cursor) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (!cs) return;
  const char* name = (cursor && cursor[0]) ? cursor : "";
  if (strncmp(cs->cursor_name, name, sizeof(cs->cursor_name) - 1) == 0 &&
      strlen(cs->cursor_name) == strlen(name)) {
    return;
  }
  snprintf(cs->cursor_name, sizeof(cs->cursor_name), "%s", name);
#ifdef _WIN32
  if (gw->hwnd && cs->cursor_name[0]) {
    SetCursor(LoadCursorW(NULL, gui_custom_cursor_id(cs->cursor_name)));
  }
#endif
}

int32_t mylang_gui_custom_set_scroll_info(void* wp, int32_t id, int32_t vert,
                                          int32_t min_v, int32_t max_v,
                                          int32_t page, int32_t pos) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return pos;
#ifdef _WIN32
  if (gw->hwnd) {
    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = min_v;
    si.nMax = max_v;
    si.nPage = (UINT)(page > 0 ? page : 1);
    si.nPos = pos;
    return (int32_t)SetScrollInfo(gw->hwnd, vert ? SB_VERT : SB_HORZ, &si, TRUE);
  }
#else
  (void)vert;
  (void)min_v;
  (void)max_v;
  (void)page;
#endif
  return pos;
}

int32_t mylang_gui_custom_scroll_track_pos(void* wp, int32_t id, int32_t vert) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return 0;
#ifdef _WIN32
  if (gw->hwnd) {
    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_TRACKPOS;
    if (GetScrollInfo(gw->hwnd, vert ? SB_VERT : SB_HORZ, &si)) {
      return (int32_t)si.nTrackPos;
    }
  }
#else
  (void)vert;
#endif
  return 0;
}

int32_t mylang_gui_is_ctrl_down(void) {
#ifdef _WIN32
  return (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
#else
  return 0;
#endif
}

int32_t mylang_gui_is_shift_down(void) {
#ifdef _WIN32
  return (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
#else
  return 0;
#endif
}

/* ---------- Retained Double-Buffered Frame API for CustomControl ---------- */

static GuiFrameCmd* gui_frame_push(GuiCustomState* cs, int32_t kind) {
  if (cs->build_len >= cs->build_cap) {
    int32_t ncap = cs->build_cap ? cs->build_cap * 2 : 128;
    GuiFrameCmd* nc = (GuiFrameCmd*)realloc(
        cs->build_cmds, (size_t)ncap * sizeof(GuiFrameCmd));
    if (!nc) exit(1);
    cs->build_cmds = nc;
    cs->build_cap = ncap;
  }
  GuiFrameCmd* cmd = &cs->build_cmds[cs->build_len++];
  memset(cmd, 0, sizeof(*cmd));
  cmd->kind = kind;
  return cmd;
}

void mylang_gui_custom_set_font(void* wp, int32_t id, const char* family,
                                int32_t size, int32_t bold) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  if (family && family[0]) {
    strncpy(cs->font_family, family, sizeof(cs->font_family) - 1);
    cs->font_family[sizeof(cs->font_family) - 1] = '\0';
  }
  cs->font_size = size > 0 ? size : 15;
  cs->font_bold = bold ? 1 : 0;
#ifdef _WIN32
  HWND target = gw->hwnd ? gw->hwnd : (win ? win->hwnd : NULL);
  if (target) {
    HDC hdc = GetDC(target);
    if (hdc) {
      wchar_t wfam[64];
      int n = MultiByteToWideChar(CP_UTF8, 0, cs->font_family, -1, wfam, 64);
      if (n <= 0) wcscpy(wfam, L"Consolas");
      HFONT f = CreateFontW(
          -cs->font_size, 0, 0, 0, cs->font_bold ? FW_SEMIBOLD : FW_NORMAL,
          FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
          wfam);
      if (f) {
        HGDIOBJ old = SelectObject(hdc, f);
        TEXTMETRICW tm;
        if (GetTextMetricsW(hdc, &tm)) {
          cs->char_w = tm.tmAveCharWidth > 0 ? (int32_t)tm.tmAveCharWidth : 8;
          cs->line_h = (int32_t)(tm.tmHeight + tm.tmExternalLeading);
          if (cs->line_h < 12) cs->line_h = 12;
        }
        SelectObject(hdc, old);
        DeleteObject(f);
      }
      ReleaseDC(target, hdc);
    }
  }
#else
  cs->char_w = cs->font_size / 2 > 4 ? cs->font_size / 2 : 8;
  cs->line_h = cs->font_size + 3;
#endif
}

void mylang_gui_custom_set_ligatures(void* wp, int32_t id, int32_t enabled) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  cs->font_ligatures = enabled ? 1 : 0;
}

int32_t mylang_gui_custom_char_width(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 8;
  return ((GuiCustomState*)gw->custom_state)->char_w;
}

int32_t mylang_gui_custom_line_height(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return 18;
  return ((GuiCustomState*)gw->custom_state)->line_h;
}

void mylang_gui_custom_begin_frame(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  gui_frame_cmds_clear(cs->build_cmds, cs->build_len);
  cs->build_len = 0;
}

void mylang_gui_custom_frame_fill_rect(void* wp, int32_t id, int32_t x,
                                       int32_t y, int32_t w, int32_t h,
                                       const char* color) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  if (w <= 0 || h <= 0) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_FILL_RECT);
  c->a = x;
  c->b = y;
  c->c = w;
  c->d = h;
  gui_custom_parse_hex_rgb(color, &c->rgb);
}

void mylang_gui_custom_frame_draw_rect(void* wp, int32_t id, int32_t x,
                                       int32_t y, int32_t w, int32_t h,
                                       const char* color, int32_t thickness) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  if (w <= 0 || h <= 0) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_DRAW_RECT);
  c->a = x;
  c->b = y;
  c->c = w;
  c->d = h;
  c->extra = thickness > 0 ? thickness : 1;
  gui_custom_parse_hex_rgb(color, &c->rgb);
}

void mylang_gui_custom_frame_draw_line(void* wp, int32_t id, int32_t x1,
                                       int32_t y1, int32_t x2, int32_t y2,
                                       const char* color, int32_t thickness) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_DRAW_LINE);
  c->a = x1;
  c->b = y1;
  c->c = x2;
  c->d = y2;
  c->extra = thickness > 0 ? thickness : 1;
  gui_custom_parse_hex_rgb(color, &c->rgb);
}

void mylang_gui_custom_frame_text_at(void* wp, int32_t id, const char* text,
                                     int32_t x, int32_t y, const char* color) {
  if (!text || !text[0]) return;
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_TEXT_AT);
  c->a = x;
  c->b = y;
  gui_custom_parse_hex_rgb(color, &c->rgb);
  c->text = (char*)malloc(strlen(text) + 1);
  if (c->text) strcpy(c->text, text);
}

void mylang_gui_custom_frame_clip(void* wp, int32_t id, int32_t x, int32_t y,
                                  int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_CLIP);
  c->a = x;
  c->b = y;
  c->c = w;
  c->d = h;
}

void mylang_gui_custom_frame_clear_clip(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_CLEAR_CLIP);
}

void mylang_gui_custom_frame_fill_circle(void* wp, int32_t id, int32_t cx,
                                         int32_t cy, int32_t r,
                                         const char* color) {
  if (r <= 0) return;
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiFrameCmd* c =
      gui_frame_push((GuiCustomState*)gw->custom_state, GUI_FCMD_FILL_CIRCLE);
  c->a = cx;
  c->b = cy;
  c->c = r;
  gui_custom_parse_hex_rgb(color, &c->rgb);
}

void mylang_gui_custom_set_capture(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM) return;
#ifdef _WIN32
  if (gw->hwnd) SetCapture(gw->hwnd);
#endif
}

void mylang_gui_release_capture(void) {
#ifdef _WIN32
  ReleaseCapture();
#endif
}

void mylang_gui_custom_end_frame(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CUSTOM || !gw->custom_state) return;
  GuiCustomState* cs = (GuiCustomState*)gw->custom_state;
  GuiFrameCmd* tmp_cmds = cs->frame_cmds;
  int32_t tmp_len = cs->frame_len;
  int32_t tmp_cap = cs->frame_cap;
  cs->frame_cmds = cs->build_cmds;
  cs->frame_len = cs->build_len;
  cs->frame_cap = cs->build_cap;
  cs->build_cmds = tmp_cmds;
  cs->build_len = tmp_len;
  cs->build_cap = tmp_cap;
  gui_frame_cmds_clear(cs->build_cmds, cs->build_len);
  cs->build_len = 0;
#ifdef _WIN32
  if (gw->hwnd) {
    InvalidateRect(gw->hwnd, NULL, FALSE);
    UpdateWindow(gw->hwnd);
  }
#endif
}

/* ---------- Manual Bounds, Layout Batching, Cursor, Popup Menu & Translucent Overlay ---------- */

void mylang_gui_begin_layout_batch(void* wp, int32_t count) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->hwnd) return;
  if (win->layout_hdwp) {
    EndDeferWindowPos(win->layout_hdwp);
    win->layout_hdwp = NULL;
  }
  win->layout_hdwp = BeginDeferWindowPos(count > 0 ? count : 12);
#else
  (void)win;
  (void)count;
#endif
}

void mylang_gui_end_layout_batch(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->layout_hdwp) return;
  EndDeferWindowPos(win->layout_hdwp);
  win->layout_hdwp = NULL;
  for (int32_t i = 0; i < win->w_len; ++i) {
    GuiWidget* gw = &win->widgets[i];
    if (gw->manual_layout && gw->visible && gw->hwnd &&
        gw->kind == GUI_W_TEXTAREA) {
      RedrawWindow(gw->hwnd, NULL, NULL,
                   RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
    }
  }
#else
  (void)win;
#endif
}

void mylang_gui_widget_set_bounds(void* wp, int32_t id, int32_t x, int32_t y,
                                  int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw) return;
  int32_t nw = w > 0 ? w : 1;
  int32_t nh = h > 0 ? h : 1;
  if (gw->manual_layout && gw->x == x && gw->y == y && gw->w == nw &&
      gw->h == nh) {
    return;
  }
  gw->manual_layout = 1;
  gw->x = x;
  gw->y = y;
  gw->w = nw;
  gw->h = nh;
#ifdef _WIN32
  if (gw->hwnd) {
    int32_t win32_h = (gw->kind == GUI_W_SELECT) ? (gw->h + 180) : gw->h;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    if (gw->kind == GUI_W_CUSTOM || gw->kind == GUI_W_TEXTAREA) {
      flags |= SWP_NOCOPYBITS;
    }
    int sx = gui_scale(win, gw->x);
    int sy = gui_scale(win, gw->y);
    int sw = gui_scale(win, gw->w);
    int sh = gui_scale(win, win32_h);
    if (win->layout_hdwp) {
      win->layout_hdwp =
          DeferWindowPos(win->layout_hdwp, gw->hwnd, NULL, sx, sy, sw, sh, flags);
    } else {
      SetWindowPos(gw->hwnd, NULL, sx, sy, sw, sh, flags);
    }
  }
#endif
}

int32_t mylang_gui_cursor_client_x(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->hwnd) return 0;
  POINT pt;
  if (!GetCursorPos(&pt)) return 0;
  ScreenToClient(win->hwnd, &pt);
  return gui_unscale(win, (int32_t)pt.x);
#else
  (void)win;
  return 0;
#endif
}

int32_t mylang_gui_cursor_client_y(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->hwnd) return 0;
  POINT pt;
  if (!GetCursorPos(&pt)) return 0;
  ScreenToClient(win->hwnd, &pt);
  return gui_unscale(win, (int32_t)pt.y);
#else
  (void)win;
  return 0;
#endif
}

int32_t mylang_gui_popup_menu(void* wp, const char* items, int32_t x,
                              int32_t y) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->hwnd || !items || !items[0]) return -1;
  HMENU hm = CreatePopupMenu();
  if (!hm) return -1;
  int32_t idx = 0;
  const char* p = items;
  while (*p) {
    const char* sep = strchr(p, '|');
    size_t len = sep ? (size_t)(sep - p) : strlen(p);
    if (len == 1 && p[0] == '-') {
      AppendMenuW(hm, MF_SEPARATOR, 0, NULL);
    } else {
      UINT flags = MF_STRING;
      const char* lbl = p;
      size_t llen = len;
      if (llen > 0 && lbl[0] == '~') {
        flags |= MF_GRAYED;
        lbl++;
        llen--;
      }
      char* tmp = (char*)mylang_alloc(llen + 1);
      if (!tmp) {
        DestroyMenu(hm);
        return -1;
      }
      memcpy(tmp, lbl, llen);
      tmp[llen] = '\0';
      wchar_t* wlbl = gui_utf8_to_wide(tmp);
      AppendMenuW(hm, flags, (UINT_PTR)(idx + 1), wlbl ? wlbl : L"");
      mylang_free(wlbl);
      mylang_free(tmp);
    }
    idx++;
    if (!sep) break;
    p = sep + 1;
  }
  POINT pt = {gui_scale(win, x), gui_scale(win, y)};
  ClientToScreen(win->hwnd, &pt);
  SetForegroundWindow(win->hwnd);
  int cmd = TrackPopupMenu(hm, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD |
                                   TPM_NONOTIFY | TPM_RIGHTBUTTON,
                           pt.x, pt.y, 0, win->hwnd, NULL);
  DestroyMenu(hm);
  return cmd > 0 ? (int32_t)(cmd - 1) : -1;
#else
  (void)win;
  (void)items;
  (void)x;
  (void)y;
  return -1;
#endif
}

typedef struct {
  int32_t kind; /* 1 = fill_rect, 2 = draw_rect */
  int32_t x, y, w, h;
  uint32_t rgb;
  int32_t alpha;
  int32_t thick;
} GuiOverlayCmd;

static void gui_overlay_push(MylangGuiWindow* win, GuiOverlayCmd cmd) {
  if (!win) return;
  if (win->overlay_len >= win->overlay_cap) {
    int32_t ncap = win->overlay_cap == 0 ? 16 : win->overlay_cap * 2;
    GuiOverlayCmd* nc = (GuiOverlayCmd*)mylang_realloc(
        win->overlay_cmds, (size_t)ncap * sizeof(GuiOverlayCmd));
    if (!nc) exit(1);
    win->overlay_cmds = nc;
    win->overlay_cap = ncap;
  }
  ((GuiOverlayCmd*)win->overlay_cmds)[win->overlay_len++] = cmd;
}

void mylang_gui_overlay_begin(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return;
  win->overlay_len = 0;
}

void mylang_gui_overlay_fill_rect(void* wp, int32_t x, int32_t y, int32_t w,
                                  int32_t h, const char* color, int32_t alpha) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || w <= 0 || h <= 0) return;
  GuiOverlayCmd cmd;
  memset(&cmd, 0, sizeof(cmd));
  cmd.kind = 1;
  cmd.x = x;
  cmd.y = y;
  cmd.w = w;
  cmd.h = h;
  gui_custom_parse_hex_rgb(color, &cmd.rgb);
  if (alpha < 0) alpha = 0;
  if (alpha > 255) alpha = 255;
  cmd.alpha = alpha;
  gui_overlay_push(win, cmd);
}

void mylang_gui_overlay_draw_rect(void* wp, int32_t x, int32_t y, int32_t w,
                                  int32_t h, const char* color, int32_t alpha,
                                  int32_t thickness) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win || w <= 0 || h <= 0) return;
  GuiOverlayCmd cmd;
  memset(&cmd, 0, sizeof(cmd));
  cmd.kind = 2;
  cmd.x = x;
  cmd.y = y;
  cmd.w = w;
  cmd.h = h;
  gui_custom_parse_hex_rgb(color, &cmd.rgb);
  if (alpha < 0) alpha = 0;
  if (alpha > 255) alpha = 255;
  cmd.alpha = alpha;
  cmd.thick = thickness > 0 ? thickness : 1;
  gui_overlay_push(win, cmd);
}

#ifdef _WIN32
static int g_gui_overlay_class_reg = 0;

static void gui_overlay_blend_rect(uint32_t* pixels, int32_t bw, int32_t bh,
                                   int32_t rx, int32_t ry, int32_t rw,
                                   int32_t rh, uint32_t rgb, int32_t alpha) {
  if (!pixels || rw <= 0 || rh <= 0 || alpha <= 0) return;
  int32_t x0 = rx < 0 ? 0 : rx;
  int32_t y0 = ry < 0 ? 0 : ry;
  int32_t x1 = rx + rw;
  int32_t y1 = ry + rh;
  if (x1 > bw) x1 = bw;
  if (y1 > bh) y1 = bh;
  if (x0 >= x1 || y0 >= y1) return;
  uint32_t sr = (rgb >> 16) & 0xFFu;
  uint32_t sg = (rgb >> 8) & 0xFFu;
  uint32_t sb = rgb & 0xFFu;
  uint32_t sa = (uint32_t)alpha;
  uint32_t spr = (sr * sa + 127u) / 255u;
  uint32_t spg = (sg * sa + 127u) / 255u;
  uint32_t spb = (sb * sa + 127u) / 255u;
  uint32_t inv = 255u - sa;
  for (int32_t y = y0; y < y1; ++y) {
    uint32_t* row = pixels + (size_t)y * (size_t)bw;
    for (int32_t x = x0; x < x1; ++x) {
      uint32_t d = row[x];
      uint32_t da = (d >> 24) & 0xFFu;
      uint32_t dr = (d >> 16) & 0xFFu;
      uint32_t dg = (d >> 8) & 0xFFu;
      uint32_t db = d & 0xFFu;
      uint32_t oa = sa + (da * inv + 127u) / 255u;
      uint32_t or_ = spr + (dr * inv + 127u) / 255u;
      uint32_t og = spg + (dg * inv + 127u) / 255u;
      uint32_t ob = spb + (db * inv + 127u) / 255u;
      if (oa > 255u) oa = 255u;
      if (or_ > 255u) or_ = 255u;
      if (og > 255u) og = 255u;
      if (ob > 255u) ob = 255u;
      row[x] = (oa << 24) | (or_ << 16) | (og << 8) | ob;
    }
  }
}
#endif

void mylang_gui_overlay_end(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (!win || !win->hwnd) return;
  if (!g_gui_overlay_class_reg) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"MylangDockOverlay";
    RegisterClassExW(&wc);
    g_gui_overlay_class_reg = 1;
  }
  if (!win->overlay_hwnd) {
    win->overlay_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
            WS_EX_TOOLWINDOW,
        L"MylangDockOverlay", L"", WS_POPUP, 0, 0, 1, 1, win->hwnd, NULL,
        GetModuleHandleW(NULL), NULL);
  }
  if (!win->overlay_hwnd) return;
  RECT crc;
  if (!GetClientRect(win->hwnd, &crc)) return;
  int32_t bw = (int32_t)(crc.right - crc.left);
  int32_t bh = (int32_t)(crc.bottom - crc.top);
  if (bw <= 0 || bh <= 0) return;
  POINT origin = {0, 0};
  ClientToScreen(win->hwnd, &origin);

  BITMAPINFO bmi;
  memset(&bmi, 0, sizeof(bmi));
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = bw;
  bmi.bmiHeader.biHeight = -bh; /* top-down */
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  HDC screen_dc = GetDC(NULL);
  HDC mem_dc = CreateCompatibleDC(screen_dc);
  void* bits = NULL;
  HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
  if (dib && bits) {
    memset(bits, 0, (size_t)bw * (size_t)bh * 4u);
    uint32_t* pixels = (uint32_t*)bits;
    GuiOverlayCmd* cmds = (GuiOverlayCmd*)win->overlay_cmds;
    for (int32_t i = 0; i < win->overlay_len; ++i) {
      int32_t sx = gui_scale(win, cmds[i].x);
      int32_t sy = gui_scale(win, cmds[i].y);
      int32_t sw = gui_scale(win, cmds[i].w);
      int32_t sh = gui_scale(win, cmds[i].h);
      if (cmds[i].kind == 1) {
        gui_overlay_blend_rect(pixels, bw, bh, sx, sy, sw, sh, cmds[i].rgb,
                               cmds[i].alpha);
      } else if (cmds[i].kind == 2) {
        int32_t t = gui_scale(win, cmds[i].thick);
        if (t < 1) t = 1;
        gui_overlay_blend_rect(pixels, bw, bh, sx, sy, sw, t, cmds[i].rgb,
                               cmds[i].alpha);
        gui_overlay_blend_rect(pixels, bw, bh, sx, sy + sh - t, sw, t,
                               cmds[i].rgb, cmds[i].alpha);
        gui_overlay_blend_rect(pixels, bw, bh, sx, sy + t, t, sh - 2 * t,
                               cmds[i].rgb, cmds[i].alpha);
        gui_overlay_blend_rect(pixels, bw, bh, sx + sw - t, sy + t, t,
                               sh - 2 * t, cmds[i].rgb, cmds[i].alpha);
      }
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
    SIZE sz = {bw, bh};
    POINT src_pt = {0, 0};
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(win->overlay_hwnd, screen_dc, &origin, &sz, mem_dc,
                        &src_pt, 0, &bf, ULW_ALPHA);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(dib);
    ShowWindow(win->overlay_hwnd, SW_SHOWNOACTIVATE);
  }
  if (mem_dc) DeleteDC(mem_dc);
  if (screen_dc) ReleaseDC(NULL, screen_dc);
#else
  (void)win;
#endif
}

void mylang_gui_overlay_hide(void* wp) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
#ifdef _WIN32
  if (win && win->overlay_hwnd) {
    ShowWindow(win->overlay_hwnd, SW_HIDE);
  }
#else
  (void)win;
#endif
}
