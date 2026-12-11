/* 2D retained-mode Canvas widget with affine transforms & double-buffered GDI. */

#include <math.h>

#define GUI_CANVAS_PI 3.14159265358979323846
#define GUI_CANVAS_XFORM_STACK_MAX 32

typedef enum {
  CANVAS_CMD_POINT = 1,
  CANVAS_CMD_LINE = 2,
  CANVAS_CMD_POLYLINE = 3,
  CANVAS_CMD_RECT = 4,
  CANVAS_CMD_ELLIPSE = 5,
  CANVAS_CMD_POLYGON = 6,
  CANVAS_CMD_QUAD = 7,
  CANVAS_CMD_BEZIER = 8,
  CANVAS_CMD_TEXT = 9,
  CANVAS_CMD_SAVE = 10,
  CANVAS_CMD_RESTORE = 11,
  CANVAS_CMD_RESET_XFORM = 12,
  CANVAS_CMD_TRANSLATE = 13,
  CANVAS_CMD_SCALE = 14,
  CANVAS_CMD_ROTATE = 15
} CanvasCmdKind;

typedef struct {
  double a, b, c, d, tx, ty;
} CanvasMat;

typedef struct {
  CanvasCmdKind kind;
  double p[8];
  double* pts_x;
  double* pts_y;
  int32_t pts_len;
  char* text;
  uint32_t stroke_rgb;
  int32_t has_stroke;
  uint32_t fill_rgb;
  int32_t has_fill;
  double size;
  int32_t bold;
  int32_t italic;
} CanvasCmd;

typedef struct {
  uint32_t bg_rgb;
  CanvasCmd* cmds;
  int32_t cmd_len;
  int32_t cmd_cap;
  double* staged_x;
  double* staged_y;
  int32_t staged_len;
  int32_t staged_cap;
  int32_t mouse_x;
  int32_t mouse_y;
} GuiCanvasState;

#ifdef _WIN32
static CanvasMat gui_mat_identity(void) {
  CanvasMat m = {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
  return m;
}

static CanvasMat gui_mat_mul(CanvasMat m, CanvasMat r) {
  CanvasMat o;
  o.a = m.a * r.a + m.c * r.b;
  o.b = m.b * r.a + m.d * r.b;
  o.c = m.a * r.c + m.c * r.d;
  o.d = m.b * r.c + m.d * r.d;
  o.tx = m.a * r.tx + m.c * r.ty + m.tx;
  o.ty = m.b * r.tx + m.d * r.ty + m.ty;
  return o;
}
#endif

static void gui_canvas_clear_cmds(GuiCanvasState* cs) {
  if (!cs) return;
  for (int32_t i = 0; i < cs->cmd_len; ++i) {
    mylang_free(cs->cmds[i].pts_x);
    mylang_free(cs->cmds[i].pts_y);
    mylang_free(cs->cmds[i].text);
  }
  cs->cmd_len = 0;
}

void gui_canvas_free(void* ptr) {
  GuiCanvasState* cs = (GuiCanvasState*)ptr;
  if (!cs) return;
  gui_canvas_clear_cmds(cs);
  mylang_free(cs->cmds);
  mylang_free(cs->staged_x);
  mylang_free(cs->staged_y);
  mylang_free(cs);
}

static GuiCanvasState* gui_canvas_state(MylangGuiWindow* win, int32_t id,
                                        GuiWidget** out_gw) {
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_CANVAS || !gw->canvas_state) return NULL;
  if (out_gw) *out_gw = gw;
  return (GuiCanvasState*)gw->canvas_state;
}

static CanvasCmd* gui_canvas_push(GuiCanvasState* cs, CanvasCmdKind kind) {
  if (cs->cmd_len >= cs->cmd_cap) {
    int32_t ncap = cs->cmd_cap == 0 ? 16 : (cs->cmd_cap * 1618 + 999) / 1000;
    if (ncap <= cs->cmd_cap) ncap = cs->cmd_cap + 8;
    CanvasCmd* nc = (CanvasCmd*)mylang_realloc(cs->cmds, (size_t)ncap * sizeof(CanvasCmd));
    if (!nc) exit(1);
    cs->cmds = nc;
    cs->cmd_cap = ncap;
  }
  CanvasCmd* cmd = &cs->cmds[cs->cmd_len++];
  memset(cmd, 0, sizeof(*cmd));
  cmd->kind = kind;
  return cmd;
}

static void gui_canvas_invalidate(GuiWidget* gw) {
#ifdef _WIN32
  if (gw && gw->hwnd) InvalidateRect(gw->hwnd, NULL, FALSE);
#else
  (void)gw;
#endif
}

static int32_t gui_canvas_parse_opt_color(const char* s, uint32_t* out_rgb) {
  if (!s || !s[0]) return 0;
  return gui_parse_color(s, out_rgb) ? 1 : 0;
}

#ifdef _WIN32
static COLORREF gui_rgb_to_colorref(uint32_t rgb) {
  return RGB((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu);
}

static POINT gui_canvas_xform_pt(CanvasMat m, double dpi_s, double x,
                                 double y) {
  POINT pt;
  double nx = (m.a * x + m.c * y + m.tx) * dpi_s;
  double ny = (m.b * x + m.d * y + m.ty) * dpi_s;
  pt.x = (LONG)llround(nx);
  pt.y = (LONG)llround(ny);
  return pt;
}

static void gui_canvas_render(MylangGuiWindow* win, GuiWidget* gw,
                              GuiCanvasState* cs, HDC hdc, int w_px, int h_px) {
  RECT rc = {0, 0, w_px, h_px};
  HBRUSH bg_br = CreateSolidBrush(gui_rgb_to_colorref(cs->bg_rgb));
  FillRect(hdc, &rc, bg_br);
  DeleteObject(bg_br);

  double dpi_s = (win && win->dpi >= 48) ? ((double)win->dpi / 96.0) : 1.0;
  CanvasMat stack[GUI_CANVAS_XFORM_STACK_MAX];
  int32_t sp = 0;
  CanvasMat cur = gui_mat_identity();

  for (int32_t i = 0; i < cs->cmd_len; ++i) {
    const CanvasCmd* c = &cs->cmds[i];
    if (c->kind == CANVAS_CMD_SAVE) {
      if (sp < GUI_CANVAS_XFORM_STACK_MAX) stack[sp++] = cur;
      continue;
    }
    if (c->kind == CANVAS_CMD_RESTORE) {
      if (sp > 0) cur = stack[--sp];
      continue;
    }
    if (c->kind == CANVAS_CMD_RESET_XFORM) {
      cur = gui_mat_identity();
      continue;
    }
    if (c->kind == CANVAS_CMD_TRANSLATE) {
      CanvasMat t = {1.0, 0.0, 0.0, 1.0, c->p[0], c->p[1]};
      cur = gui_mat_mul(cur, t);
      continue;
    }
    if (c->kind == CANVAS_CMD_SCALE) {
      CanvasMat s = {c->p[0], 0.0, 0.0, c->p[1], 0.0, 0.0};
      cur = gui_mat_mul(cur, s);
      continue;
    }
    if (c->kind == CANVAS_CMD_ROTATE) {
      double rad = c->p[0] * GUI_CANVAS_PI / 180.0;
      double cs_a = cos(rad);
      double sn_a = sin(rad);
      CanvasMat r = {cs_a, sn_a, -sn_a, cs_a, 0.0, 0.0};
      cur = gui_mat_mul(cur, r);
      continue;
    }

    double scale_est = 0.5 * (hypot(cur.a, cur.b) + hypot(cur.c, cur.d));
    if (scale_est < 0.05) scale_est = 0.05;
    int pen_w = (int)llround(c->size * scale_est * dpi_s);
    if (pen_w < 1) pen_w = 1;

    if (c->kind == CANVAS_CMD_POINT) {
      POINT pt = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      int rad = (int)llround(0.5 * c->size * scale_est * dpi_s);
      COLORREF cr = gui_rgb_to_colorref(c->stroke_rgb);
      if (rad <= 0) {
        SetPixel(hdc, pt.x, pt.y, cr);
      } else {
        HBRUSH br = CreateSolidBrush(cr);
        HPEN pn = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pn);
        Ellipse(hdc, pt.x - rad, pt.y - rad, pt.x + rad + 1, pt.y + rad + 1);
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(br);
      }
    } else if (c->kind == CANVAS_CMD_LINE) {
      POINT p1 = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      POINT p2 = gui_canvas_xform_pt(cur, dpi_s, c->p[2], c->p[3]);
      HPEN pn = CreatePen(PS_SOLID, pen_w, gui_rgb_to_colorref(c->stroke_rgb));
      HGDIOBJ op = SelectObject(hdc, pn);
      MoveToEx(hdc, p1.x, p1.y, NULL);
      LineTo(hdc, p2.x, p2.y);
      SelectObject(hdc, op);
      DeleteObject(pn);
    } else if (c->kind == CANVAS_CMD_POLYLINE && c->pts_len >= 2) {
      POINT* pts = (POINT*)mylang_alloc((size_t)c->pts_len * sizeof(POINT));
      if (!pts) exit(1);
      for (int32_t k = 0; k < c->pts_len; ++k) {
        pts[k] = gui_canvas_xform_pt(cur, dpi_s, c->pts_x[k], c->pts_y[k]);
      }
      HPEN pn = CreatePen(PS_SOLID, pen_w, gui_rgb_to_colorref(c->stroke_rgb));
      HGDIOBJ op = SelectObject(hdc, pn);
      Polyline(hdc, pts, c->pts_len);
      SelectObject(hdc, op);
      DeleteObject(pn);
      mylang_free(pts);
    } else if (c->kind == CANVAS_CMD_RECT) {
      double x = c->p[0], y = c->p[1], w = c->p[2], h = c->p[3];
      POINT pts[4];
      pts[0] = gui_canvas_xform_pt(cur, dpi_s, x, y);
      pts[1] = gui_canvas_xform_pt(cur, dpi_s, x + w, y);
      pts[2] = gui_canvas_xform_pt(cur, dpi_s, x + w, y + h);
      pts[3] = gui_canvas_xform_pt(cur, dpi_s, x, y + h);
      HPEN pn = c->has_stroke
                    ? CreatePen(PS_SOLID, pen_w,
                                gui_rgb_to_colorref(c->stroke_rgb))
                    : NULL;
      HBRUSH br = c->has_fill
                      ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                      : NULL;
      HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
      HGDIOBJ ob =
          SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
      Polygon(hdc, pts, 4);
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      if (pn) DeleteObject(pn);
      if (br) DeleteObject(br);
    } else if (c->kind == CANVAS_CMD_ELLIPSE) {
      double cx = c->p[0], cy = c->p[1], rx = c->p[2], ry = c->p[3];
      HPEN pn = c->has_stroke
                    ? CreatePen(PS_SOLID, pen_w,
                                gui_rgb_to_colorref(c->stroke_rgb))
                    : NULL;
      HBRUSH br = c->has_fill
                      ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                      : NULL;
      HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
      HGDIOBJ ob =
          SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
      if (fabs(cur.b) < 1e-9 && fabs(cur.c) < 1e-9) {
        POINT p1 = gui_canvas_xform_pt(cur, dpi_s, cx - rx, cy - ry);
        POINT p2 = gui_canvas_xform_pt(cur, dpi_s, cx + rx, cy + ry);
        int l = p1.x < p2.x ? p1.x : p2.x;
        int r = p1.x > p2.x ? p1.x : p2.x;
        int t = p1.y < p2.y ? p1.y : p2.y;
        int b = p1.y > p2.y ? p1.y : p2.y;
        Ellipse(hdc, l, t, r, b);
      } else {
        enum { NSEG = 64 };
        POINT pts[NSEG];
        for (int k = 0; k < NSEG; ++k) {
          double ang = (2.0 * GUI_CANVAS_PI * (double)k) / (double)NSEG;
          pts[k] = gui_canvas_xform_pt(cur, dpi_s, cx + rx * cos(ang),
                                       cy + ry * sin(ang));
        }
        Polygon(hdc, pts, NSEG);
      }
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      if (pn) DeleteObject(pn);
      if (br) DeleteObject(br);
    } else if (c->kind == CANVAS_CMD_POLYGON && c->pts_len >= 3) {
      POINT* pts = (POINT*)mylang_alloc((size_t)c->pts_len * sizeof(POINT));
      if (!pts) exit(1);
      for (int32_t k = 0; k < c->pts_len; ++k) {
        pts[k] = gui_canvas_xform_pt(cur, dpi_s, c->pts_x[k], c->pts_y[k]);
      }
      HPEN pn = c->has_stroke
                    ? CreatePen(PS_SOLID, pen_w,
                                gui_rgb_to_colorref(c->stroke_rgb))
                    : NULL;
      HBRUSH br = c->has_fill
                      ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                      : NULL;
      HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
      HGDIOBJ ob =
          SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
      Polygon(hdc, pts, c->pts_len);
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      if (pn) DeleteObject(pn);
      if (br) DeleteObject(br);
      mylang_free(pts);
    } else if (c->kind == CANVAS_CMD_QUAD) {
      /* Elevate quadratic Bezier (P0, C, P1) to exact cubic Bezier. */
      double x0 = c->p[0], y0 = c->p[1];
      double cx = c->p[2], cy = c->p[3];
      double x1 = c->p[4], y1 = c->p[5];
      POINT bpts[4];
      bpts[0] = gui_canvas_xform_pt(cur, dpi_s, x0, y0);
      bpts[1] = gui_canvas_xform_pt(cur, dpi_s, x0 + (2.0 / 3.0) * (cx - x0),
                                    y0 + (2.0 / 3.0) * (cy - y0));
      bpts[2] = gui_canvas_xform_pt(cur, dpi_s, x1 + (2.0 / 3.0) * (cx - x1),
                                    y1 + (2.0 / 3.0) * (cy - y1));
      bpts[3] = gui_canvas_xform_pt(cur, dpi_s, x1, y1);
      HPEN pn = CreatePen(PS_SOLID, pen_w, gui_rgb_to_colorref(c->stroke_rgb));
      HGDIOBJ op = SelectObject(hdc, pn);
      PolyBezier(hdc, bpts, 4);
      SelectObject(hdc, op);
      DeleteObject(pn);
    } else if (c->kind == CANVAS_CMD_BEZIER) {
      POINT bpts[4];
      bpts[0] = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      bpts[1] = gui_canvas_xform_pt(cur, dpi_s, c->p[2], c->p[3]);
      bpts[2] = gui_canvas_xform_pt(cur, dpi_s, c->p[4], c->p[5]);
      bpts[3] = gui_canvas_xform_pt(cur, dpi_s, c->p[6], c->p[7]);
      HPEN pn = CreatePen(PS_SOLID, pen_w, gui_rgb_to_colorref(c->stroke_rgb));
      HGDIOBJ op = SelectObject(hdc, pn);
      PolyBezier(hdc, bpts, 4);
      SelectObject(hdc, op);
      DeleteObject(pn);
    } else if (c->kind == CANVAS_CMD_TEXT && c->text && c->text[0]) {
      POINT pt = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      double pt_sz = c->size > 0.0 ? c->size : 12.0;
      double sy = hypot(cur.c, cur.d);
      if (sy < 0.05) sy = 0.05;
      double angle_deg = -atan2(cur.b, cur.a) * 180.0 / GUI_CANVAS_PI;
      LOGFONTW lf;
      memset(&lf, 0, sizeof(lf));
      lf.lfHeight = -(LONG)llround((pt_sz * sy * dpi_s * 96.0) / 72.0);
      if (lf.lfHeight == 0) lf.lfHeight = -1;
      lf.lfWeight = c->bold ? FW_BOLD : FW_NORMAL;
      lf.lfItalic = c->italic ? TRUE : FALSE;
      lf.lfEscapement = (LONG)llround(angle_deg * 10.0);
      lf.lfOrientation = lf.lfEscapement;
      lf.lfQuality = CLEARTYPE_QUALITY;
      wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
      HFONT hf = CreateFontIndirectW(&lf);
      HGDIOBJ of = hf ? SelectObject(hdc, hf) : NULL;
      SetBkMode(hdc, TRANSPARENT);
      SetTextColor(hdc, gui_rgb_to_colorref(c->stroke_rgb));
      wchar_t* wt = gui_utf8_to_wide(c->text);
      TextOutW(hdc, pt.x, pt.y, wt, (int)wcslen(wt));
      mylang_free(wt);
      if (of) SelectObject(hdc, of);
      if (hf) DeleteObject(hf);
    }
  }
  (void)gw;
}

static LRESULT CALLBACK mylang_gui_canvas_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  HWND parent = GetParent(hwnd);
  MylangGuiWindow* win =
      parent ? (MylangGuiWindow*)GetWindowLongPtrW(parent, GWLP_USERDATA)
             : NULL;
  if (!win && parent) {
    HWND gp = GetParent(parent);
    if (gp) win = (MylangGuiWindow*)GetWindowLongPtrW(gp, GWLP_USERDATA);
  }
  GuiWidget* gw = win ? gui_find_by_hwnd(win, hwnd) : NULL;
  GuiCanvasState* cs =
      (gw && gw->kind == GUI_W_CANVAS) ? (GuiCanvasState*)gw->canvas_state : NULL;

  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_PAINT && cs) {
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
        gui_canvas_render(win, gw, cs, memdc, w, h);
        BitBlt(hdc, 0, 0, w, h, memdc, 0, 0, SRCCOPY);
        SelectObject(memdc, old);
      }
      if (membmp) DeleteObject(membmp);
      if (memdc) DeleteDC(memdc);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (msg == WM_LBUTTONDOWN && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    cs->mouse_x = gui_unscale(win, mx);
    cs->mouse_y = gui_unscale(win, my);
    SetFocus(hwnd);
    gui_ev_push(win, gw->id);
    return 0;
  }
  if (msg == WM_MOUSEMOVE && win && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    cs->mouse_x = gui_unscale(win, mx);
    cs->mouse_y = gui_unscale(win, my);
    return 0;
  }
  if (msg == WM_CONTEXTMENU && win && win->hwnd) {
    return SendMessageW(win->hwnd, msg, (WPARAM)hwnd, lp);
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}
#endif

int32_t mylang_gui_add_canvas(void* wp, const char* bg, int32_t x, int32_t y,
                              int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (w <= 0) w = 360;
  if (h <= 0) h = 240;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_CANVAS, "", x, y, w, h);
  if (!gw) return 0;
  GuiCanvasState* cs = (GuiCanvasState*)mylang_calloc(1, sizeof(GuiCanvasState));
  if (!cs) exit(1);
  cs->bg_rgb = 0xFFFFFFu;
  if (bg && bg[0]) gui_parse_color(bg, &cs->bg_rgb);
  gw->canvas_state = cs;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"MylangCanvas",
                        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_CLIPSIBLINGS, 0,
                        gw->h);
#endif
  return gw->id;
}

void mylang_gui_canvas_clear(void* wp, int32_t id, const char* bg) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  gui_canvas_clear_cmds(cs);
  if (bg && bg[0]) gui_parse_color(bg, &cs->bg_rgb);
  gui_canvas_invalidate(gw);
}

int32_t mylang_gui_canvas_count(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->cmd_len : 0;
}

int32_t mylang_gui_canvas_mouse_x(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_x : 0;
}

int32_t mylang_gui_canvas_mouse_y(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_y : 0;
}

void mylang_gui_canvas_save(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) gui_canvas_push(cs, CANVAS_CMD_SAVE);
}

void mylang_gui_canvas_restore(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) gui_canvas_push(cs, CANVAS_CMD_RESTORE);
}

void mylang_gui_canvas_reset_transform(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) gui_canvas_push(cs, CANVAS_CMD_RESET_XFORM);
}

void mylang_gui_canvas_translate(void* wp, int32_t id, double dx, double dy) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_TRANSLATE);
  c->p[0] = dx;
  c->p[1] = dy;
}

void mylang_gui_canvas_scale(void* wp, int32_t id, double sx, double sy) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_SCALE);
  c->p[0] = sx;
  c->p[1] = sy;
}

void mylang_gui_canvas_rotate(void* wp, int32_t id, double deg) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_ROTATE);
  c->p[0] = deg;
}

void mylang_gui_canvas_point(void* wp, int32_t id, double x, double y,
                             const char* color, double size) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_POINT);
  c->p[0] = x;
  c->p[1] = y;
  c->stroke_rgb = 0x000000u;
  c->has_stroke = 1;
  gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->size = size > 0.0 ? size : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_line(void* wp, int32_t id, double x1, double y1,
                            double x2, double y2, const char* color,
                            double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_LINE);
  c->p[0] = x1;
  c->p[1] = y1;
  c->p[2] = x2;
  c->p[3] = y2;
  c->stroke_rgb = 0x000000u;
  c->has_stroke = 1;
  gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_rect(void* wp, int32_t id, double x, double y, double w,
                            double h, const char* color, const char* fill,
                            double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_RECT);
  c->p[0] = x;
  c->p[1] = y;
  c->p[2] = w;
  c->p[3] = h;
  c->has_stroke = gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->has_fill = gui_canvas_parse_opt_color(fill, &c->fill_rgb);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_ellipse(void* wp, int32_t id, double cx, double cy,
                               double rx, double ry, const char* color,
                               const char* fill, double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_ELLIPSE);
  c->p[0] = cx;
  c->p[1] = cy;
  c->p[2] = rx;
  c->p[3] = ry;
  c->has_stroke = gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->has_fill = gui_canvas_parse_opt_color(fill, &c->fill_rgb);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_pts_begin(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) cs->staged_len = 0;
}

void mylang_gui_canvas_pts_push(void* wp, int32_t id, double x, double y) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  if (cs->staged_len >= cs->staged_cap) {
    int32_t ncap = cs->staged_cap == 0 ? 16 : (cs->staged_cap * 1618 + 999) / 1000;
    if (ncap <= cs->staged_cap) ncap = cs->staged_cap + 8;
    double* nx = (double*)mylang_realloc(cs->staged_x, (size_t)ncap * sizeof(double));
    double* ny = (double*)mylang_realloc(cs->staged_y, (size_t)ncap * sizeof(double));
    if (!nx || !ny) exit(1);
    cs->staged_x = nx;
    cs->staged_y = ny;
    cs->staged_cap = ncap;
  }
  cs->staged_x[cs->staged_len] = x;
  cs->staged_y[cs->staged_len] = y;
  cs->staged_len++;
}

static void gui_canvas_commit_pts(void* wp, int32_t id, CanvasCmdKind kind,
                                  const char* color, const char* fill,
                                  double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs || cs->staged_len < (kind == CANVAS_CMD_POLYGON ? 3 : 2)) return;
  CanvasCmd* c = gui_canvas_push(cs, kind);
  c->pts_len = cs->staged_len;
  c->pts_x = (double*)mylang_alloc((size_t)c->pts_len * sizeof(double));
  c->pts_y = (double*)mylang_alloc((size_t)c->pts_len * sizeof(double));
  if (!c->pts_x || !c->pts_y) exit(1);
  memcpy(c->pts_x, cs->staged_x, (size_t)c->pts_len * sizeof(double));
  memcpy(c->pts_y, cs->staged_y, (size_t)c->pts_len * sizeof(double));
  c->has_stroke = gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->has_fill = gui_canvas_parse_opt_color(fill, &c->fill_rgb);
  if (kind == CANVAS_CMD_POLYLINE && !c->has_stroke) {
    c->stroke_rgb = 0x000000u;
    c->has_stroke = 1;
  }
  c->size = width > 0.0 ? width : 1.0;
  cs->staged_len = 0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_polyline(void* wp, int32_t id, const char* color,
                                double width) {
  gui_canvas_commit_pts(wp, id, CANVAS_CMD_POLYLINE, color, "", width);
}

void mylang_gui_canvas_polygon(void* wp, int32_t id, const char* color,
                               const char* fill, double width) {
  gui_canvas_commit_pts(wp, id, CANVAS_CMD_POLYGON, color, fill, width);
}

void mylang_gui_canvas_quad(void* wp, int32_t id, double x0, double y0,
                            double cx, double cy, double x1, double y1,
                            const char* color, double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_QUAD);
  c->p[0] = x0;
  c->p[1] = y0;
  c->p[2] = cx;
  c->p[3] = cy;
  c->p[4] = x1;
  c->p[5] = y1;
  c->stroke_rgb = 0x000000u;
  c->has_stroke = 1;
  gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_bezier(void* wp, int32_t id, double x0, double y0,
                              double cx1, double cy1, double cx2, double cy2,
                              double x1, double y1, const char* color,
                              double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_BEZIER);
  c->p[0] = x0;
  c->p[1] = y0;
  c->p[2] = cx1;
  c->p[3] = cy1;
  c->p[4] = cx2;
  c->p[5] = cy2;
  c->p[6] = x1;
  c->p[7] = y1;
  c->stroke_rgb = 0x000000u;
  c->has_stroke = 1;
  gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_text(void* wp, int32_t id, double x, double y,
                            const char* text, const char* color, int32_t size,
                            int32_t bold, int32_t italic) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_TEXT);
  c->p[0] = x;
  c->p[1] = y;
  c->text = gui_strdup(text ? text : "");
  c->stroke_rgb = 0x000000u;
  c->has_stroke = 1;
  gui_canvas_parse_opt_color(color, &c->stroke_rgb);
  c->size = size > 0 ? (double)size : 12.0;
  c->bold = bold ? 1 : 0;
  c->italic = italic ? 1 : 0;
  gui_canvas_invalidate(gw);
}
