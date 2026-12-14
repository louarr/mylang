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
  CANVAS_CMD_ROTATE = 15,
  CANVAS_CMD_ROUND_RECT = 16,
  CANVAS_CMD_ARC = 17,
  CANVAS_CMD_LINE_STYLE = 18,
  CANVAS_CMD_IMAGE = 19,
  CANVAS_CMD_CLIP_RECT = 20,
  CANVAS_CMD_RESET_CLIP = 21,
  CANVAS_CMD_ALPHA = 22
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
  char* font_family;
  uint32_t stroke_rgb;
  int32_t has_stroke;
  uint32_t fill_rgb;
  int32_t has_fill;
  uint8_t stroke_alpha;
  uint8_t fill_alpha;
  double size;
  int32_t bold;
  int32_t italic;
  int32_t align;
  int32_t valign;
  int32_t line_style;
  void* img_cache;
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
  int32_t mouse_down;
  int32_t mouse_button;
  int32_t mouse_mods;
  int32_t interactive;
  double pan_x;
  double pan_y;
  double zoom;
  double min_zoom;
  double max_zoom;
  int32_t panning;
  int32_t pan_moved;
  int32_t suppress_ctx;
  int32_t pan_start_x;
  int32_t pan_start_y;
  double pan_orig_x;
  double pan_orig_y;
  double grid_spacing;
  uint32_t grid_rgb;
  int32_t grid_axes;
#ifdef _WIN32
  HDC cache_dc;
  HBITMAP cache_bmp;
  HGDIOBJ cache_old;
  int cache_w;
  int cache_h;
#endif
} GuiCanvasState;

#ifdef _WIN32
typedef int32_t GpStatus;
typedef struct { float X, Y; } GpPointF;
typedef struct {
  uint32_t GdiplusVersion;
  void* DebugEventCallback;
  int32_t SuppressBackgroundThread;
  int32_t SuppressExternalCodecs;
} GdiplusStartupInput;

typedef GpStatus(WINAPI* PfnGdiplusStartup)(ULONG_PTR*,
                                            const GdiplusStartupInput*, void*);
typedef GpStatus(WINAPI* PfnGdipCreateFromHDC)(HDC, void**);
typedef GpStatus(WINAPI* PfnGdipDeleteGraphics)(void*);
typedef GpStatus(WINAPI* PfnGdipSetInterpolationMode)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipLoadImageFromFile)(const WCHAR*, void**);
typedef GpStatus(WINAPI* PfnGdipDisposeImage)(void*);
typedef GpStatus(WINAPI* PfnGdipGetImageWidth)(void*, UINT*);
typedef GpStatus(WINAPI* PfnGdipGetImageHeight)(void*, UINT*);
typedef GpStatus(WINAPI* PfnGdipDrawImagePoints)(void*, void*, const GpPointF*,
                                                 int32_t);
typedef GpStatus(WINAPI* PfnGdipCreateBitmapFromHBITMAP)(HBITMAP, HPALETTE,
                                                         void**);
typedef GpStatus(WINAPI* PfnGdipSaveImageToFile)(void*, const WCHAR*,
                                                 const CLSID*, const void*);
typedef GpStatus(WINAPI* PfnGdipSetSmoothingMode)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipCreateSolidFill)(uint32_t, void**);
typedef GpStatus(WINAPI* PfnGdipDeleteBrush)(void*);
typedef GpStatus(WINAPI* PfnGdipCreatePen1)(uint32_t, float, int32_t, void**);
typedef GpStatus(WINAPI* PfnGdipDeletePen)(void*);
typedef GpStatus(WINAPI* PfnGdipSetPenDashStyle)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipSetPenLineJoin)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipSetPenStartCap)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipSetPenEndCap)(void*, int32_t);
typedef GpStatus(WINAPI* PfnGdipDrawLine)(void*, void*, float, float, float,
                                          float);
typedef GpStatus(WINAPI* PfnGdipDrawLines)(void*, void*, const GpPointF*,
                                           int32_t);
typedef GpStatus(WINAPI* PfnGdipDrawPolygon)(void*, void*, const GpPointF*,
                                             int32_t);
typedef GpStatus(WINAPI* PfnGdipFillPolygon)(void*, void*, const GpPointF*,
                                             int32_t, int32_t);
typedef GpStatus(WINAPI* PfnGdipFillEllipse)(void*, void*, float, float, float,
                                             float);
typedef GpStatus(WINAPI* PfnGdipDrawEllipse)(void*, void*, float, float, float,
                                             float);
typedef GpStatus(WINAPI* PfnGdipDrawBezier)(void*, void*, float, float, float,
                                            float, float, float, float, float);

typedef struct {
  int attempted;
  int ready;
  int draw_ready;
  HMODULE mod;
  ULONG_PTR token;
  PfnGdiplusStartup startup;
  PfnGdipCreateFromHDC create_from_hdc;
  PfnGdipDeleteGraphics delete_graphics;
  PfnGdipSetInterpolationMode set_interp;
  PfnGdipLoadImageFromFile load_image;
  PfnGdipDisposeImage dispose_image;
  PfnGdipGetImageWidth get_width;
  PfnGdipGetImageHeight get_height;
  PfnGdipDrawImagePoints draw_points;
  PfnGdipCreateBitmapFromHBITMAP create_bmp_from_hbmp;
  PfnGdipSaveImageToFile save_image;
  PfnGdipSetSmoothingMode set_smoothing;
  PfnGdipCreateSolidFill create_solid_fill;
  PfnGdipDeleteBrush delete_brush;
  PfnGdipCreatePen1 create_pen;
  PfnGdipDeletePen delete_pen;
  PfnGdipSetPenDashStyle set_pen_dash;
  PfnGdipSetPenLineJoin set_pen_join;
  PfnGdipSetPenStartCap set_pen_start_cap;
  PfnGdipSetPenEndCap set_pen_end_cap;
  PfnGdipDrawLine draw_line;
  PfnGdipDrawLines draw_lines;
  PfnGdipDrawPolygon draw_polygon;
  PfnGdipFillPolygon fill_polygon;
  PfnGdipFillEllipse fill_ellipse;
  PfnGdipDrawEllipse draw_ellipse;
  PfnGdipDrawBezier draw_bezier;
} GuiGdipApi;

static GuiGdipApi g_gdip = {0};

static int gui_gdip_ensure(void) {
  if (g_gdip.attempted) return g_gdip.ready;
  g_gdip.attempted = 1;
  g_gdip.mod = LoadLibraryA("gdiplus.dll");
  if (!g_gdip.mod) return 0;
  g_gdip.startup = (PfnGdiplusStartup)(void*)GetProcAddress(g_gdip.mod, "GdiplusStartup");
  g_gdip.create_from_hdc =
      (PfnGdipCreateFromHDC)(void*)GetProcAddress(g_gdip.mod, "GdipCreateFromHDC");
  g_gdip.delete_graphics =
      (PfnGdipDeleteGraphics)(void*)GetProcAddress(g_gdip.mod, "GdipDeleteGraphics");
  g_gdip.set_interp = (PfnGdipSetInterpolationMode)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetInterpolationMode");
  g_gdip.load_image = (PfnGdipLoadImageFromFile)(void*)GetProcAddress(
      g_gdip.mod, "GdipLoadImageFromFile");
  g_gdip.dispose_image =
      (PfnGdipDisposeImage)(void*)GetProcAddress(g_gdip.mod, "GdipDisposeImage");
  g_gdip.get_width =
      (PfnGdipGetImageWidth)(void*)GetProcAddress(g_gdip.mod, "GdipGetImageWidth");
  g_gdip.get_height =
      (PfnGdipGetImageHeight)(void*)GetProcAddress(g_gdip.mod, "GdipGetImageHeight");
  g_gdip.draw_points =
      (PfnGdipDrawImagePoints)(void*)GetProcAddress(g_gdip.mod, "GdipDrawImagePoints");
  g_gdip.create_bmp_from_hbmp = (PfnGdipCreateBitmapFromHBITMAP)(void*)GetProcAddress(
      g_gdip.mod, "GdipCreateBitmapFromHBITMAP");
  g_gdip.save_image =
      (PfnGdipSaveImageToFile)(void*)GetProcAddress(g_gdip.mod, "GdipSaveImageToFile");
  g_gdip.set_smoothing = (PfnGdipSetSmoothingMode)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetSmoothingMode");
  g_gdip.create_solid_fill = (PfnGdipCreateSolidFill)(void*)GetProcAddress(
      g_gdip.mod, "GdipCreateSolidFill");
  g_gdip.delete_brush =
      (PfnGdipDeleteBrush)(void*)GetProcAddress(g_gdip.mod, "GdipDeleteBrush");
  g_gdip.create_pen =
      (PfnGdipCreatePen1)(void*)GetProcAddress(g_gdip.mod, "GdipCreatePen1");
  g_gdip.delete_pen =
      (PfnGdipDeletePen)(void*)GetProcAddress(g_gdip.mod, "GdipDeletePen");
  g_gdip.set_pen_dash = (PfnGdipSetPenDashStyle)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetPenDashStyle");
  g_gdip.set_pen_join = (PfnGdipSetPenLineJoin)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetPenLineJoin");
  g_gdip.set_pen_start_cap = (PfnGdipSetPenStartCap)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetPenStartCap");
  g_gdip.set_pen_end_cap = (PfnGdipSetPenEndCap)(void*)GetProcAddress(
      g_gdip.mod, "GdipSetPenEndCap");
  g_gdip.draw_line =
      (PfnGdipDrawLine)(void*)GetProcAddress(g_gdip.mod, "GdipDrawLine");
  g_gdip.draw_lines =
      (PfnGdipDrawLines)(void*)GetProcAddress(g_gdip.mod, "GdipDrawLines");
  g_gdip.draw_polygon =
      (PfnGdipDrawPolygon)(void*)GetProcAddress(g_gdip.mod, "GdipDrawPolygon");
  g_gdip.fill_polygon =
      (PfnGdipFillPolygon)(void*)GetProcAddress(g_gdip.mod, "GdipFillPolygon");
  g_gdip.fill_ellipse =
      (PfnGdipFillEllipse)(void*)GetProcAddress(g_gdip.mod, "GdipFillEllipse");
  g_gdip.draw_ellipse =
      (PfnGdipDrawEllipse)(void*)GetProcAddress(g_gdip.mod, "GdipDrawEllipse");
  g_gdip.draw_bezier =
      (PfnGdipDrawBezier)(void*)GetProcAddress(g_gdip.mod, "GdipDrawBezier");
  if (!g_gdip.startup || !g_gdip.create_from_hdc || !g_gdip.delete_graphics ||
      !g_gdip.load_image || !g_gdip.dispose_image || !g_gdip.get_width ||
      !g_gdip.get_height || !g_gdip.draw_points ||
      !g_gdip.create_bmp_from_hbmp || !g_gdip.save_image) {
    return 0;
  }
  GdiplusStartupInput in;
  memset(&in, 0, sizeof(in));
  in.GdiplusVersion = 1;
  if (g_gdip.startup(&g_gdip.token, &in, NULL) != 0) return 0;
  g_gdip.draw_ready = (g_gdip.create_solid_fill && g_gdip.delete_brush &&
                       g_gdip.create_pen && g_gdip.delete_pen &&
                       g_gdip.draw_line && g_gdip.draw_lines &&
                       g_gdip.draw_polygon && g_gdip.fill_polygon &&
                       g_gdip.fill_ellipse && g_gdip.draw_ellipse &&
                       g_gdip.draw_bezier)
                          ? 1
                          : 0;
  g_gdip.ready = 1;
  return 1;
}
#endif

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

static void gui_canvas_free_cmd(CanvasCmd* c) {
  if (!c) return;
#ifdef _WIN32
  if (c->img_cache && gui_gdip_ensure()) {
    g_gdip.dispose_image(c->img_cache);
    c->img_cache = NULL;
  }
#endif
  mylang_free(c->pts_x);
  mylang_free(c->pts_y);
  mylang_free(c->text);
  mylang_free(c->font_family);
  c->pts_x = NULL;
  c->pts_y = NULL;
  c->text = NULL;
  c->font_family = NULL;
}

static void gui_canvas_clear_cmds(GuiCanvasState* cs) {
  if (!cs) return;
  for (int32_t i = 0; i < cs->cmd_len; ++i) {
    gui_canvas_free_cmd(&cs->cmds[i]);
  }
  cs->cmd_len = 0;
}

void gui_canvas_free(void* ptr) {
  GuiCanvasState* cs = (GuiCanvasState*)ptr;
  if (!cs) return;
#ifdef _WIN32
  if (cs->cache_dc && cs->cache_old) {
    SelectObject(cs->cache_dc, cs->cache_old);
    cs->cache_old = NULL;
  }
  if (cs->cache_bmp) {
    DeleteObject(cs->cache_bmp);
    cs->cache_bmp = NULL;
  }
  if (cs->cache_dc) {
    DeleteDC(cs->cache_dc);
    cs->cache_dc = NULL;
  }
#endif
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

static int32_t gui_canvas_parse_color_rgba(const char* s, uint32_t* out_rgb,
                                           uint8_t* out_a) {
  if (out_a) *out_a = 255u;
  if (!s || !s[0]) return 0;
  const char* p = s[0] == '#' ? s + 1 : s;
  if (strlen(p) == 8) {
    uint32_t rgb = 0;
    uint32_t aa = 0;
    int ok = 1;
    for (int i = 0; i < 6; ++i) {
      int n = gui_parse_hex_nibble(p[i]);
      if (n < 0) { ok = 0; break; }
      rgb = (rgb << 4) | (uint32_t)n;
    }
    if (ok) {
      int a1 = gui_parse_hex_nibble(p[6]);
      int a2 = gui_parse_hex_nibble(p[7]);
      if (a1 >= 0 && a2 >= 0) {
        aa = ((uint32_t)a1 << 4) | (uint32_t)a2;
        if (out_rgb) *out_rgb = rgb;
        if (out_a) *out_a = (uint8_t)aa;
        return 1;
      }
    }
  }
  return gui_parse_color(s, out_rgb) ? 1 : 0;
}

static int32_t gui_canvas_parse_opt_color(const char* s, uint32_t* out_rgb) {
  return gui_canvas_parse_color_rgba(s, out_rgb, NULL);
}

static double gui_canvas_clamp_zoom(const GuiCanvasState* cs, double z) {
  double lo = (cs && cs->min_zoom > 0.0 && isfinite(cs->min_zoom)) ? cs->min_zoom : 0.1;
  double hi = (cs && cs->max_zoom >= lo && isfinite(cs->max_zoom)) ? cs->max_zoom : 20.0;
  if (!isfinite(z) || z < lo) return lo;
  if (z > hi) return hi;
  return z;
}

static void gui_canvas_logical_size(MylangGuiWindow* win, GuiWidget* gw,
                                    int32_t* out_w, int32_t* out_h) {
  int32_t w = (gw && gw->w > 0) ? gw->w : 360;
  int32_t h = (gw && gw->h > 0) ? gw->h : 240;
#ifdef _WIN32
  if (win && gw && gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) {
      int cw = rc.right - rc.left;
      int ch = rc.bottom - rc.top;
      if (cw > 0 && ch > 0) {
        w = gui_unscale(win, cw);
        h = gui_unscale(win, ch);
      }
    }
  }
#else
  (void)win;
#endif
  if (out_w) *out_w = w;
  if (out_h) *out_h = h;
}

static uint8_t gui_canvas_eff_alpha(double cur_alpha, uint8_t cmd_alpha) {
  double v = cur_alpha * (double)cmd_alpha;
  if (!isfinite(v) || v <= 0.0) return 0u;
  if (v >= 255.0) return 255u;
  return (uint8_t)llround(v);
}

#ifdef _WIN32
static COLORREF gui_rgb_to_colorref(uint32_t rgb) {
  return RGB((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu);
}

static uint32_t gui_rgb_to_argb(uint8_t a, uint32_t rgb) {
  return ((uint32_t)a << 24) | (rgb & 0xFFFFFFu);
}

static uint32_t gui_blend_rgb(uint32_t fg, uint32_t bg, uint8_t a) {
  uint32_t fr = (fg >> 16) & 0xFFu, fg_ = (fg >> 8) & 0xFFu, fb = fg & 0xFFu;
  uint32_t br = (bg >> 16) & 0xFFu, bg_ = (bg >> 8) & 0xFFu, bb = bg & 0xFFu;
  uint32_t inv = 255u - (uint32_t)a;
  uint32_t r = (fr * a + br * inv + 127u) / 255u;
  uint32_t g = (fg_ * a + bg_ * inv + 127u) / 255u;
  uint32_t b = (fb * a + bb * inv + 127u) / 255u;
  return (r << 16) | (g << 8) | b;
}

static void gui_canvas_set_lf_face(LOGFONTW* lf, const char* font_family) {
  const wchar_t* def_face = L"Segoe UI";
  wchar_t* wf = (font_family && font_family[0]) ? gui_utf8_to_wide(font_family) : NULL;
  const wchar_t* src = (wf && wf[0]) ? wf : def_face;
  size_t k = 0;
  while (k + 1 < LF_FACESIZE && src[k]) {
    lf->lfFaceName[k] = src[k];
    k++;
  }
  lf->lfFaceName[k] = L'\0';
  mylang_free(wf);
}

static void* gui_gdip_make_pen(uint8_t a, uint32_t rgb, float w, int32_t style) {
  void* pen = NULL;
  if (g_gdip.create_pen(gui_rgb_to_argb(a, rgb), w > 0.5f ? w : 1.0f, 2, &pen) != 0 ||
      !pen) {
    return NULL;
  }
  if (g_gdip.set_pen_dash && style >= 0 && style <= 3) {
    g_gdip.set_pen_dash(pen, style);
  }
  if (g_gdip.set_pen_join) g_gdip.set_pen_join(pen, 2);
  if (g_gdip.set_pen_start_cap) g_gdip.set_pen_start_cap(pen, 2);
  if (g_gdip.set_pen_end_cap) g_gdip.set_pen_end_cap(pen, 2);
  return pen;
}

static int gui_gdip_draw_poly(HDC hdc, const POINT* pts, int npts, int closed,
                              int has_fill, uint32_t fill_rgb, uint8_t fill_a,
                              int has_stroke, uint32_t stroke_rgb,
                              uint8_t stroke_a, float pen_w, int32_t style) {
  if (!gui_gdip_ensure() || !g_gdip.draw_ready || npts < 2) return 0;
  void* gfx = NULL;
  if (g_gdip.create_from_hdc(hdc, &gfx) != 0 || !gfx) return 0;
  if (g_gdip.set_smoothing) g_gdip.set_smoothing(gfx, 4);
  GpPointF stack_pts[140];
  GpPointF* gpts = (npts <= 140)
                       ? stack_pts
                       : (GpPointF*)mylang_alloc((size_t)npts * sizeof(GpPointF));
  if (!gpts) {
    g_gdip.delete_graphics(gfx);
    return 0;
  }
  for (int i = 0; i < npts; ++i) {
    gpts[i].X = (float)pts[i].x;
    gpts[i].Y = (float)pts[i].y;
  }
  if (closed && has_fill && fill_a > 0 && npts >= 3) {
    void* br = NULL;
    if (g_gdip.create_solid_fill(gui_rgb_to_argb(fill_a, fill_rgb), &br) == 0 && br) {
      g_gdip.fill_polygon(gfx, br, gpts, npts, 0);
      g_gdip.delete_brush(br);
    }
  }
  if (has_stroke && stroke_a > 0) {
    void* pen = gui_gdip_make_pen(stroke_a, stroke_rgb, pen_w, style);
    if (pen) {
      if (closed && npts >= 3) {
        g_gdip.draw_polygon(gfx, pen, gpts, npts);
      } else if (npts == 2) {
        g_gdip.draw_line(gfx, pen, gpts[0].X, gpts[0].Y, gpts[1].X, gpts[1].Y);
      } else {
        g_gdip.draw_lines(gfx, pen, gpts, npts);
      }
      g_gdip.delete_pen(pen);
    }
  }
  if (gpts != stack_pts) mylang_free(gpts);
  g_gdip.delete_graphics(gfx);
  return 1;
}

static int gui_gdip_draw_ellipse(HDC hdc, float l, float t, float w, float h,
                                 int has_fill, uint32_t fill_rgb, uint8_t fill_a,
                                 int has_stroke, uint32_t stroke_rgb,
                                 uint8_t stroke_a, float pen_w, int32_t style) {
  if (!gui_gdip_ensure() || !g_gdip.draw_ready) return 0;
  void* gfx = NULL;
  if (g_gdip.create_from_hdc(hdc, &gfx) != 0 || !gfx) return 0;
  if (g_gdip.set_smoothing) g_gdip.set_smoothing(gfx, 4);
  if (has_fill && fill_a > 0) {
    void* br = NULL;
    if (g_gdip.create_solid_fill(gui_rgb_to_argb(fill_a, fill_rgb), &br) == 0 && br) {
      g_gdip.fill_ellipse(gfx, br, l, t, w, h);
      g_gdip.delete_brush(br);
    }
  }
  if (has_stroke && stroke_a > 0) {
    void* pen = gui_gdip_make_pen(stroke_a, stroke_rgb, pen_w, style);
    if (pen) {
      g_gdip.draw_ellipse(gfx, pen, l, t, w, h);
      g_gdip.delete_pen(pen);
    }
  }
  g_gdip.delete_graphics(gfx);
  return 1;
}

static int gui_gdip_draw_bezier(HDC hdc, const POINT bpts[4], uint32_t stroke_rgb,
                                uint8_t stroke_a, float pen_w, int32_t style) {
  if (!gui_gdip_ensure() || !g_gdip.draw_ready) return 0;
  void* gfx = NULL;
  if (g_gdip.create_from_hdc(hdc, &gfx) != 0 || !gfx) return 0;
  if (g_gdip.set_smoothing) g_gdip.set_smoothing(gfx, 4);
  if (stroke_a > 0) {
    void* pen = gui_gdip_make_pen(stroke_a, stroke_rgb, pen_w, style);
    if (pen) {
      g_gdip.draw_bezier(gfx, pen, (float)bpts[0].x, (float)bpts[0].y,
                         (float)bpts[1].x, (float)bpts[1].y, (float)bpts[2].x,
                         (float)bpts[2].y, (float)bpts[3].x, (float)bpts[3].y);
      g_gdip.delete_pen(pen);
    }
  }
  g_gdip.delete_graphics(gfx);
  return 1;
}

static HPEN gui_canvas_create_pen(int32_t style, int pen_w, uint32_t rgb) {
  DWORD ps = PS_SOLID;
  if (style == 1) ps = PS_DASH;
  else if (style == 2) ps = PS_DOT;
  else if (style == 3) ps = PS_DASHDOT;
  LOGBRUSH lb;
  lb.lbStyle = BS_SOLID;
  lb.lbColor = gui_rgb_to_colorref(rgb);
  lb.lbHatch = 0;
  return ExtCreatePen(PS_GEOMETRIC | ps | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                      (DWORD)(pen_w > 0 ? pen_w : 1), &lb, 0, NULL);
}

static POINT gui_canvas_xform_pt(CanvasMat m, double dpi_s, double x,
                                 double y) {
  POINT pt;
  double nx = (m.a * x + m.c * y + m.tx) * dpi_s;
  double ny = (m.b * x + m.d * y + m.ty) * dpi_s;
  if (!isfinite(nx)) nx = 0.0;
  if (!isfinite(ny)) ny = 0.0;
  if (nx < -1000000.0) nx = -1000000.0;
  if (nx > 1000000.0) nx = 1000000.0;
  if (ny < -1000000.0) ny = -1000000.0;
  if (ny > 1000000.0) ny = 1000000.0;
  pt.x = (LONG)llround(nx);
  pt.y = (LONG)llround(ny);
  return pt;
}

static void gui_canvas_render(MylangGuiWindow* win, GuiWidget* gw,
                              GuiCanvasState* cs, HDC hdc, int w_px, int h_px,
                              double ss) {
  RECT rc = {0, 0, w_px, h_px};
  HBRUSH bg_br = CreateSolidBrush(gui_rgb_to_colorref(cs->bg_rgb));
  FillRect(hdc, &rc, bg_br);
  DeleteObject(bg_br);
  SetBkMode(hdc, TRANSPARENT);

  double dpi_s = ((win && win->dpi >= 48) ? ((double)win->dpi / 96.0) : 1.0) *
                 (ss > 0.0 ? ss : 1.0);
  double vz = (cs->zoom > 0.0 && isfinite(cs->zoom)) ? cs->zoom : 1.0;
  double vpx = isfinite(cs->pan_x) ? cs->pan_x : 0.0;
  double vpy = isfinite(cs->pan_y) ? cs->pan_y : 0.0;
  CanvasMat view_mat = {vz, 0.0, 0.0, vz, vpx, vpy};

  if (cs->grid_spacing > 0.0 && isfinite(cs->grid_spacing)) {
    double step = cs->grid_spacing;
    while (step * vz < 14.0 && step < 1e6) step *= 2.0;
    double inv_s = 1.0 / (vz * dpi_s);
    double min_wx = (-vpx * dpi_s) * inv_s;
    double max_wx = ((double)w_px - vpx * dpi_s) * inv_s;
    double min_wy = (-vpy * dpi_s) * inv_s;
    double max_wy = ((double)h_px - vpy * dpi_s) * inv_s;
    int gw_px = (int)llround(ss > 0.0 ? ss : 1.0);
    if (gw_px < 1) gw_px = 1;
    HPEN gpen = CreatePen(PS_SOLID, gw_px, gui_rgb_to_colorref(cs->grid_rgb));
    HGDIOBJ ogp = SelectObject(hdc, gpen);
    int lines = 0;
    for (double gx = floor(min_wx / step) * step; gx <= max_wx + step * 0.5 && lines < 512;
         gx += step, ++lines) {
      int px = (int)llround((gx * vz + vpx) * dpi_s);
      MoveToEx(hdc, px, 0, NULL);
      LineTo(hdc, px, h_px);
    }
    lines = 0;
    for (double gy = floor(min_wy / step) * step; gy <= max_wy + step * 0.5 && lines < 512;
         gy += step, ++lines) {
      int py = (int)llround((gy * vz + vpy) * dpi_s);
      MoveToEx(hdc, 0, py, NULL);
      LineTo(hdc, w_px, py);
    }
    SelectObject(hdc, ogp);
    DeleteObject(gpen);
    if (cs->grid_axes) {
      HPEN apen = CreatePen(PS_SOLID, gw_px, gui_rgb_to_colorref(0xCBD5E1u));
      HGDIOBJ oap = SelectObject(hdc, apen);
      int ox = (int)llround(vpx * dpi_s);
      int oy = (int)llround(vpy * dpi_s);
      if (ox >= 0 && ox <= w_px) {
        MoveToEx(hdc, ox, 0, NULL);
        LineTo(hdc, ox, h_px);
      }
      if (oy >= 0 && oy <= h_px) {
        MoveToEx(hdc, 0, oy, NULL);
        LineTo(hdc, w_px, oy);
      }
      SelectObject(hdc, oap);
      DeleteObject(apen);
    }
  }
  CanvasMat stack[GUI_CANVAS_XFORM_STACK_MAX];
  int32_t style_stack[GUI_CANVAS_XFORM_STACK_MAX];
  double alpha_stack[GUI_CANVAS_XFORM_STACK_MAX];
  HRGN clip_stack[GUI_CANVAS_XFORM_STACK_MAX];
  int32_t clip_has_stack[GUI_CANVAS_XFORM_STACK_MAX];
  int32_t sp = 0;
  CanvasMat cur = view_mat;
  int32_t cur_style = 0;
  double cur_alpha = 1.0;

  for (int32_t i = 0; i < cs->cmd_len; ++i) {
    CanvasCmd* c = &cs->cmds[i];
    if (c->kind == CANVAS_CMD_SAVE) {
      if (sp < GUI_CANVAS_XFORM_STACK_MAX) {
        stack[sp] = cur;
        style_stack[sp] = cur_style;
        alpha_stack[sp] = cur_alpha;
        HRGN hr = CreateRectRgn(0, 0, 0, 0);
        int hc = (hr && GetClipRgn(hdc, hr) == 1) ? 1 : 0;
        if (!hc && hr) {
          DeleteObject(hr);
          hr = NULL;
        }
        clip_stack[sp] = hr;
        clip_has_stack[sp] = hc;
        sp++;
      }
      continue;
    }
    if (c->kind == CANVAS_CMD_RESTORE) {
      if (sp > 0) {
        --sp;
        cur = stack[sp];
        cur_style = style_stack[sp];
        cur_alpha = alpha_stack[sp];
        SelectClipRgn(hdc, clip_has_stack[sp] ? clip_stack[sp] : NULL);
        if (clip_stack[sp]) {
          DeleteObject(clip_stack[sp]);
          clip_stack[sp] = NULL;
        }
      }
      continue;
    }
    if (c->kind == CANVAS_CMD_LINE_STYLE) {
      cur_style = c->line_style;
      continue;
    }
    if (c->kind == CANVAS_CMD_ALPHA) {
      double a = c->p[0];
      if (!isfinite(a) || a < 0.0) a = 0.0;
      if (a > 1.0) a = 1.0;
      cur_alpha = a;
      continue;
    }
    if (c->kind == CANVAS_CMD_CLIP_RECT) {
      double x = c->p[0], y = c->p[1], w = c->p[2], h = c->p[3];
      POINT cpts[4];
      cpts[0] = gui_canvas_xform_pt(cur, dpi_s, x, y);
      cpts[1] = gui_canvas_xform_pt(cur, dpi_s, x + w, y);
      cpts[2] = gui_canvas_xform_pt(cur, dpi_s, x + w, y + h);
      cpts[3] = gui_canvas_xform_pt(cur, dpi_s, x, y + h);
      HRGN crgn = CreatePolygonRgn(cpts, 4, WINDING);
      if (crgn) {
        ExtSelectClipRgn(hdc, crgn, RGN_AND);
        DeleteObject(crgn);
      }
      continue;
    }
    if (c->kind == CANVAS_CMD_RESET_CLIP) {
      SelectClipRgn(hdc, NULL);
      continue;
    }
    if (c->kind == CANVAS_CMD_RESET_XFORM) {
      cur = view_mat;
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
    if (!isfinite(scale_est) || scale_est < 0.05) scale_est = 0.05;
    if (scale_est > 1000.0) scale_est = 1000.0;
    double raw_pw = c->size * scale_est * dpi_s;
    if (!isfinite(raw_pw) || raw_pw < 1.0) raw_pw = 1.0;
    if (raw_pw > 2000.0) raw_pw = 2000.0;
    int pen_w = (int)llround(raw_pw);
    if (pen_w < 1) pen_w = 1;
    uint8_t sa = gui_canvas_eff_alpha(cur_alpha, c->stroke_alpha ? c->stroke_alpha : 255u);
    uint8_t fa = gui_canvas_eff_alpha(cur_alpha, c->fill_alpha ? c->fill_alpha : 255u);
    int use_alpha = (c->has_stroke && sa < 255u) || (c->has_fill && fa < 255u);

    if (c->kind == CANVAS_CMD_POINT) {
      POINT pt = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      double raw_rad = 0.5 * raw_pw;
      if (raw_rad > 2000.0) raw_rad = 2000.0;
      int rad = (int)llround(raw_rad);
      if (sa < 255u &&
          gui_gdip_draw_ellipse(hdc, (float)(pt.x - (rad > 0 ? rad : 1)),
                                (float)(pt.y - (rad > 0 ? rad : 1)),
                                (float)(rad > 0 ? rad * 2 : 2),
                                (float)(rad > 0 ? rad * 2 : 2), 1,
                                c->stroke_rgb, sa, 0, 0, 0, 1.0f, 0)) {
        /* drawn via GDI+ */
      } else {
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
      }
    } else if (c->kind == CANVAS_CMD_LINE) {
      POINT pts[2];
      pts[0] = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      pts[1] = gui_canvas_xform_pt(cur, dpi_s, c->p[2], c->p[3]);
      if (sa < 255u &&
          gui_gdip_draw_poly(hdc, pts, 2, 0, 0, 0, 0, 1, c->stroke_rgb, sa,
                             (float)raw_pw, cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb);
        HGDIOBJ op = SelectObject(hdc, pn);
        MoveToEx(hdc, pts[0].x, pts[0].y, NULL);
        LineTo(hdc, pts[1].x, pts[1].y);
        SelectObject(hdc, op);
        DeleteObject(pn);
      }
    } else if (c->kind == CANVAS_CMD_POLYLINE && c->pts_len >= 2) {
      POINT* pts = (POINT*)mylang_alloc((size_t)c->pts_len * sizeof(POINT));
      if (!pts) exit(1);
      for (int32_t k = 0; k < c->pts_len; ++k) {
        pts[k] = gui_canvas_xform_pt(cur, dpi_s, c->pts_x[k], c->pts_y[k]);
      }
      if (sa < 255u &&
          gui_gdip_draw_poly(hdc, pts, c->pts_len, 0, 0, 0, 0, 1, c->stroke_rgb,
                             sa, (float)raw_pw, cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb);
        HGDIOBJ op = SelectObject(hdc, pn);
        Polyline(hdc, pts, c->pts_len);
        SelectObject(hdc, op);
        DeleteObject(pn);
      }
      mylang_free(pts);
    } else if (c->kind == CANVAS_CMD_RECT) {
      double x = c->p[0], y = c->p[1], w = c->p[2], h = c->p[3];
      POINT pts[4];
      pts[0] = gui_canvas_xform_pt(cur, dpi_s, x, y);
      pts[1] = gui_canvas_xform_pt(cur, dpi_s, x + w, y);
      pts[2] = gui_canvas_xform_pt(cur, dpi_s, x + w, y + h);
      pts[3] = gui_canvas_xform_pt(cur, dpi_s, x, y + h);
      if (use_alpha &&
          gui_gdip_draw_poly(hdc, pts, 4, 1, c->has_fill, c->fill_rgb, fa,
                             c->has_stroke, c->stroke_rgb, sa, (float)raw_pw,
                             cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = c->has_stroke
                      ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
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
      }
    } else if (c->kind == CANVAS_CMD_ROUND_RECT) {
      double x = c->p[0], y = c->p[1], w = c->p[2], h = c->p[3], rad = c->p[4];
      if (w < 0.0) { x += w; w = -w; }
      if (h < 0.0) { y += h; h = -h; }
      double max_r = (w < h ? w : h) * 0.5;
      if (rad < 0.0) rad = 0.0;
      if (rad > max_r) rad = max_r;
      int cseg = (int)llround(rad * scale_est * dpi_s * 0.35);
      if (cseg < 6) cseg = 6;
      if (cseg > 32) cseg = 32;
      POINT pts[4 * 33];
      int npts = 0;
      if (rad <= 0.0) {
        pts[0] = gui_canvas_xform_pt(cur, dpi_s, x, y);
        pts[1] = gui_canvas_xform_pt(cur, dpi_s, x + w, y);
        pts[2] = gui_canvas_xform_pt(cur, dpi_s, x + w, y + h);
        pts[3] = gui_canvas_xform_pt(cur, dpi_s, x, y + h);
        npts = 4;
      } else {
        double cx_arr[4] = {x + w - rad, x + w - rad, x + rad, x + rad};
        double cy_arr[4] = {y + rad, y + h - rad, y + h - rad, y + rad};
        double a0_arr[4] = {-0.5 * GUI_CANVAS_PI, 0.0, 0.5 * GUI_CANVAS_PI, GUI_CANVAS_PI};
        for (int corner = 0; corner < 4; ++corner) {
          for (int s = 0; s <= cseg; ++s) {
            double ang = a0_arr[corner] + (0.5 * GUI_CANVAS_PI * (double)s) / (double)cseg;
            pts[npts++] = gui_canvas_xform_pt(cur, dpi_s,
                                              cx_arr[corner] + rad * cos(ang),
                                              cy_arr[corner] + rad * sin(ang));
          }
        }
      }
      if (use_alpha &&
          gui_gdip_draw_poly(hdc, pts, npts, 1, c->has_fill, c->fill_rgb, fa,
                             c->has_stroke, c->stroke_rgb, sa, (float)raw_pw,
                             cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = c->has_stroke
                      ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
                      : NULL;
        HBRUSH br = c->has_fill
                        ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                        : NULL;
        HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
        HGDIOBJ ob =
            SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
        Polygon(hdc, pts, npts);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        if (pn) DeleteObject(pn);
        if (br) DeleteObject(br);
      }
    } else if (c->kind == CANVAS_CMD_ELLIPSE) {
      double cx = c->p[0], cy = c->p[1], rx = c->p[2], ry = c->p[3];
      if (fabs(cur.b) < 1e-9 && fabs(cur.c) < 1e-9) {
        POINT p1 = gui_canvas_xform_pt(cur, dpi_s, cx - rx, cy - ry);
        POINT p2 = gui_canvas_xform_pt(cur, dpi_s, cx + rx, cy + ry);
        int l = p1.x < p2.x ? p1.x : p2.x;
        int r = p1.x > p2.x ? p1.x : p2.x;
        int t = p1.y < p2.y ? p1.y : p2.y;
        int b = p1.y > p2.y ? p1.y : p2.y;
        if (use_alpha &&
            gui_gdip_draw_ellipse(hdc, (float)l, (float)t, (float)(r - l),
                                  (float)(b - t), c->has_fill, c->fill_rgb, fa,
                                  c->has_stroke, c->stroke_rgb, sa,
                                  (float)raw_pw, cur_style)) {
          /* drawn via GDI+ */
        } else {
          HPEN pn = c->has_stroke
                        ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
                        : NULL;
          HBRUSH br = c->has_fill
                          ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                          : NULL;
          HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
          HGDIOBJ ob =
              SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
          if (!c->has_stroke && c->has_fill) {
            r += 1;
            b += 1;
          }
          Ellipse(hdc, l, t, r, b);
          SelectObject(hdc, ob);
          SelectObject(hdc, op);
          if (pn) DeleteObject(pn);
          if (br) DeleteObject(br);
        }
      } else {
        double r1 = hypot(cur.a * rx, cur.b * rx) * dpi_s;
        double r2 = hypot(cur.c * ry, cur.d * ry) * dpi_s;
        double rmax = r1 > r2 ? r1 : r2;
        int nseg = isfinite(rmax) ? (int)llround(rmax * 0.5) : 64;
        if (nseg < 32) nseg = 32;
        if (nseg > 256) nseg = 256;
        POINT pts[256];
        for (int k = 0; k < nseg; ++k) {
          double ang = (2.0 * GUI_CANVAS_PI * (double)k) / (double)nseg;
          pts[k] = gui_canvas_xform_pt(cur, dpi_s, cx + rx * cos(ang),
                                       cy + ry * sin(ang));
        }
        if (use_alpha &&
            gui_gdip_draw_poly(hdc, pts, nseg, 1, c->has_fill, c->fill_rgb, fa,
                               c->has_stroke, c->stroke_rgb, sa, (float)raw_pw,
                               cur_style)) {
          /* drawn via GDI+ */
        } else {
          HPEN pn = c->has_stroke
                        ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
                        : NULL;
          HBRUSH br = c->has_fill
                          ? CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb))
                          : NULL;
          HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
          HGDIOBJ ob =
              SelectObject(hdc, br ? (HGDIOBJ)br : GetStockObject(NULL_BRUSH));
          Polygon(hdc, pts, nseg);
          SelectObject(hdc, ob);
          SelectObject(hdc, op);
          if (pn) DeleteObject(pn);
          if (br) DeleteObject(br);
        }
      }
    } else if (c->kind == CANVAS_CMD_ARC) {
      double cx = c->p[0], cy = c->p[1], rx = c->p[2], ry = c->p[3];
      if (!isfinite(c->p[5]) || fabs(c->p[5]) < 1e-6 || rx <= 0.0 || ry <= 0.0) {
        continue;
      }
      double a0 = c->p[4] * GUI_CANVAS_PI / 180.0;
      double sw = c->p[5] * GUI_CANVAS_PI / 180.0;
      double r1 = hypot(cur.a * rx, cur.b * rx) * dpi_s;
      double r2 = hypot(cur.c * ry, cur.d * ry) * dpi_s;
      double rmax = r1 > r2 ? r1 : r2;
      double frac = fabs(c->p[5]) / 360.0;
      if (frac > 1.0) frac = 1.0;
      int nseg = isfinite(rmax) ? (int)llround(rmax * 0.5 * frac) : 32;
      if (nseg < 12) nseg = 12;
      if (nseg > 128) nseg = 128;
      if (c->has_fill) {
        POINT wpts[130];
        wpts[0] = gui_canvas_xform_pt(cur, dpi_s, cx, cy);
        for (int k = 0; k <= nseg; ++k) {
          double ang = a0 + (sw * (double)k) / (double)nseg;
          wpts[k + 1] = gui_canvas_xform_pt(cur, dpi_s, cx + rx * cos(ang),
                                            cy + ry * sin(ang));
        }
        int wn = nseg + 2;
        if (use_alpha &&
            gui_gdip_draw_poly(hdc, wpts, wn, 1, 1, c->fill_rgb, fa,
                               c->has_stroke, c->stroke_rgb, sa, (float)raw_pw,
                               cur_style)) {
          /* drawn via GDI+ */
        } else {
          HPEN pn = c->has_stroke
                        ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
                        : NULL;
          HBRUSH br = CreateSolidBrush(gui_rgb_to_colorref(c->fill_rgb));
          HGDIOBJ op = SelectObject(hdc, pn ? (HGDIOBJ)pn : GetStockObject(NULL_PEN));
          HGDIOBJ ob = SelectObject(hdc, br);
          Polygon(hdc, wpts, wn);
          SelectObject(hdc, ob);
          SelectObject(hdc, op);
          if (pn) DeleteObject(pn);
          DeleteObject(br);
        }
      } else if (c->has_stroke) {
        POINT pts[129];
        for (int k = 0; k <= nseg; ++k) {
          double ang = a0 + (sw * (double)k) / (double)nseg;
          pts[k] = gui_canvas_xform_pt(cur, dpi_s, cx + rx * cos(ang),
                                       cy + ry * sin(ang));
        }
        if (sa < 255u &&
            gui_gdip_draw_poly(hdc, pts, nseg + 1, 0, 0, 0, 0, 1, c->stroke_rgb,
                               sa, (float)raw_pw, cur_style)) {
          /* drawn via GDI+ */
        } else {
          HPEN pn = gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb);
          HGDIOBJ op = SelectObject(hdc, pn);
          Polyline(hdc, pts, nseg + 1);
          SelectObject(hdc, op);
          DeleteObject(pn);
        }
      }
    } else if (c->kind == CANVAS_CMD_POLYGON && c->pts_len >= 3) {
      POINT* pts = (POINT*)mylang_alloc((size_t)c->pts_len * sizeof(POINT));
      if (!pts) exit(1);
      for (int32_t k = 0; k < c->pts_len; ++k) {
        pts[k] = gui_canvas_xform_pt(cur, dpi_s, c->pts_x[k], c->pts_y[k]);
      }
      if (use_alpha &&
          gui_gdip_draw_poly(hdc, pts, c->pts_len, 1, c->has_fill, c->fill_rgb,
                             fa, c->has_stroke, c->stroke_rgb, sa,
                             (float)raw_pw, cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = c->has_stroke
                      ? gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb)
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
      }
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
      if (sa < 255u &&
          gui_gdip_draw_bezier(hdc, bpts, c->stroke_rgb, sa, (float)raw_pw,
                               cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb);
        HGDIOBJ op = SelectObject(hdc, pn);
        PolyBezier(hdc, bpts, 4);
        SelectObject(hdc, op);
        DeleteObject(pn);
      }
    } else if (c->kind == CANVAS_CMD_BEZIER) {
      POINT bpts[4];
      bpts[0] = gui_canvas_xform_pt(cur, dpi_s, c->p[0], c->p[1]);
      bpts[1] = gui_canvas_xform_pt(cur, dpi_s, c->p[2], c->p[3]);
      bpts[2] = gui_canvas_xform_pt(cur, dpi_s, c->p[4], c->p[5]);
      bpts[3] = gui_canvas_xform_pt(cur, dpi_s, c->p[6], c->p[7]);
      if (sa < 255u &&
          gui_gdip_draw_bezier(hdc, bpts, c->stroke_rgb, sa, (float)raw_pw,
                               cur_style)) {
        /* drawn via GDI+ */
      } else {
        HPEN pn = gui_canvas_create_pen(cur_style, pen_w, c->stroke_rgb);
        HGDIOBJ op = SelectObject(hdc, pn);
        PolyBezier(hdc, bpts, 4);
        SelectObject(hdc, op);
        DeleteObject(pn);
      }
    } else if (c->kind == CANVAS_CMD_TEXT && c->text && c->text[0]) {
      double pt_sz = c->size > 0.0 ? c->size : 12.0;
      double tx = (cur.a * c->p[0] + cur.c * c->p[1] + cur.tx) * dpi_s;
      double ty = (cur.b * c->p[0] + cur.d * c->p[1] + cur.ty) * dpi_s;
      if (!isfinite(tx)) tx = 0.0;
      if (!isfinite(ty)) ty = 0.0;
      if (tx < -1000000.0) tx = -1000000.0;
      if (tx > 1000000.0) tx = 1000000.0;
      if (ty < -1000000.0) ty = -1000000.0;
      if (ty > 1000000.0) ty = 1000000.0;
      XFORM xf;
      xf.eM11 = (FLOAT)(isfinite(cur.a) ? cur.a * dpi_s : dpi_s);
      xf.eM12 = (FLOAT)(isfinite(cur.b) ? cur.b * dpi_s : 0.0);
      xf.eM21 = (FLOAT)(isfinite(cur.c) ? cur.c * dpi_s : 0.0);
      xf.eM22 = (FLOAT)(isfinite(cur.d) ? cur.d * dpi_s : dpi_s);
      xf.eDx = (FLOAT)tx;
      xf.eDy = (FLOAT)ty;
      LOGFONTW lf;
      memset(&lf, 0, sizeof(lf));
      lf.lfHeight = -(LONG)llround((pt_sz * 96.0) / 72.0);
      if (lf.lfHeight == 0) lf.lfHeight = -1;
      lf.lfWeight = c->bold ? FW_BOLD : FW_NORMAL;
      lf.lfItalic = c->italic ? TRUE : FALSE;
      lf.lfQuality = ANTIALIASED_QUALITY;
      gui_canvas_set_lf_face(&lf, c->font_family);
      HFONT hf = CreateFontIndirectW(&lf);
      HGDIOBJ of = hf ? SelectObject(hdc, hf) : NULL;
      SetBkMode(hdc, TRANSPARENT);
      uint32_t trgb = sa < 255u ? gui_blend_rgb(c->stroke_rgb, cs->bg_rgb, sa)
                                : c->stroke_rgb;
      SetTextColor(hdc, gui_rgb_to_colorref(trgb));
      int prev_gm = SetGraphicsMode(hdc, GM_ADVANCED);
      if (SetWorldTransform(hdc, &xf)) {
        wchar_t* wt = gui_utf8_to_wide(c->text);
        int line_h = (int)llround((pt_sz * 96.0 / 72.0) * 1.25);
        if (line_h < 1) line_h = 1;
        int nlines = 1;
        for (const wchar_t* p = wt; p && *p; ++p) {
          if (*p == L'\n') nlines++;
        }
        int total_h = nlines * line_h;
        int ly = 0;
        if (c->valign == 1) ly = -(total_h / 2);
        else if (c->valign == 2) ly = -total_h;
        const wchar_t* seg = wt;
        while (seg && *seg) {
          const wchar_t* nl = wcschr(seg, L'\n');
          size_t slen = nl ? (size_t)(nl - seg) : wcslen(seg);
          if (slen > 0 && seg[slen - 1] == L'\r') slen--;
          if (slen > 0) {
            int lx = 0;
            if (c->align != 0) {
              SIZE sz = {0, 0};
              GetTextExtentPoint32W(hdc, seg, (int)slen, &sz);
              if (c->align == 1) lx = -(int)(sz.cx / 2);
              else if (c->align == 2) lx = -(int)sz.cx;
            }
            TextOutW(hdc, lx, ly, seg, (int)slen);
          }
          if (!nl) break;
          seg = nl + 1;
          ly += line_h;
        }
        mylang_free(wt);
        ModifyWorldTransform(hdc, NULL, MWT_IDENTITY);
      }
      if (prev_gm != 0) SetGraphicsMode(hdc, prev_gm);
      if (of) SelectObject(hdc, of);
      if (hf) DeleteObject(hf);
    } else if (c->kind == CANVAS_CMD_IMAGE && c->text && c->text[0]) {
      if (gui_gdip_ensure()) {
        if (!c->img_cache) {
          wchar_t* wp_img = gui_utf8_to_wide(c->text);
          if (wp_img) {
            void* gp_img = NULL;
            if (g_gdip.load_image(wp_img, &gp_img) == 0) {
              c->img_cache = gp_img;
            }
            mylang_free(wp_img);
          }
        }
        if (c->img_cache) {
          UINT iw = 0, ih = 0;
          g_gdip.get_width(c->img_cache, &iw);
          g_gdip.get_height(c->img_cache, &ih);
          double dw = c->p[2];
          double dh = c->p[3];
          if (dw <= 0.0 && dh <= 0.0) {
            dw = (double)iw;
            dh = (double)ih;
          } else if (dw <= 0.0 && ih > 0) {
            dw = dh * ((double)iw / (double)ih);
          } else if (dh <= 0.0 && iw > 0) {
            dh = dw * ((double)ih / (double)iw);
          }
          if (dw > 0.0 && dh > 0.0) {
            double x0 = c->p[0], y0 = c->p[1];
            double x1 = x0 + dw, y1 = y0;
            double x2 = x0, y2 = y0 + dh;
            GpPointF pts[3];
            pts[0].X = (float)((cur.a * x0 + cur.c * y0 + cur.tx) * dpi_s);
            pts[0].Y = (float)((cur.b * x0 + cur.d * y0 + cur.ty) * dpi_s);
            pts[1].X = (float)((cur.a * x1 + cur.c * y1 + cur.tx) * dpi_s);
            pts[1].Y = (float)((cur.b * x1 + cur.d * y1 + cur.ty) * dpi_s);
            pts[2].X = (float)((cur.a * x2 + cur.c * y2 + cur.tx) * dpi_s);
            pts[2].Y = (float)((cur.b * x2 + cur.d * y2 + cur.ty) * dpi_s);
            void* gp_gfx = NULL;
            if (g_gdip.create_from_hdc(hdc, &gp_gfx) == 0 && gp_gfx) {
              if (g_gdip.set_interp) g_gdip.set_interp(gp_gfx, 7);
              g_gdip.draw_points(gp_gfx, c->img_cache, pts, 3);
              g_gdip.delete_graphics(gp_gfx);
            }
          }
        }
      }
    }
  }
  SelectClipRgn(hdc, NULL);
  while (sp > 0) {
    --sp;
    if (clip_stack[sp]) DeleteObject(clip_stack[sp]);
  }
  (void)gw;
}

static int32_t gui_canvas_win32_mods(WPARAM wp) {
  int32_t m = 0;
  if (wp & MK_SHIFT) m |= 1;
  if (wp & MK_CONTROL) m |= 2;
  if (GetKeyState(VK_MENU) & 0x8000) m |= 4;
  return m;
}

static LRESULT CALLBACK mylang_gui_canvas_wndproc(HWND hwnd, UINT msg,
                                                  WPARAM wp, LPARAM lp) {
  MylangGuiWindow* win = NULL;
  for (HWND p = GetParent(hwnd); p && !win; p = GetParent(p)) {
    win = (MylangGuiWindow*)GetWindowLongPtrW(p, GWLP_USERDATA);
  }
  GuiWidget* gw = win ? gui_find_by_hwnd(win, hwnd) : NULL;
  GuiCanvasState* cs =
      (gw && gw->kind == GUI_W_CANVAS) ? (GuiCanvasState*)gw->canvas_state : NULL;

  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_GETDLGCODE && cs && cs->interactive) {
    return DLGC_WANTARROWS;
  }
  if (msg == WM_PAINT && cs) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w > 0 && h > 0) {
      int ss = (w <= 2048 && h <= 2048) ? 2 : 1;
      int bw = w * ss;
      int bh = h * ss;
      if (!cs->cache_dc || !cs->cache_bmp || cs->cache_w != bw ||
          cs->cache_h != bh) {
        if (cs->cache_dc && cs->cache_old) {
          SelectObject(cs->cache_dc, cs->cache_old);
          cs->cache_old = NULL;
        }
        if (cs->cache_bmp) {
          DeleteObject(cs->cache_bmp);
          cs->cache_bmp = NULL;
        }
        if (!cs->cache_dc) cs->cache_dc = CreateCompatibleDC(hdc);
        if (cs->cache_dc) {
          cs->cache_bmp = CreateCompatibleBitmap(hdc, bw, bh);
          if (cs->cache_bmp) {
            cs->cache_old = SelectObject(cs->cache_dc, cs->cache_bmp);
            cs->cache_w = bw;
            cs->cache_h = bh;
          }
        }
      }
      if (cs->cache_dc && cs->cache_bmp) {
        gui_canvas_render(win, gw, cs, cs->cache_dc, bw, bh, (double)ss);
        if (ss == 1) {
          BitBlt(hdc, 0, 0, w, h, cs->cache_dc, 0, 0, SRCCOPY);
        } else {
          int prev_mode = SetStretchBltMode(hdc, HALFTONE);
          SetBrushOrgEx(hdc, 0, 0, NULL);
          StretchBlt(hdc, 0, 0, w, h, cs->cache_dc, 0, 0, bw, bh, SRCCOPY);
          SetStretchBltMode(hdc, prev_mode);
        }
      }
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (msg == WM_LBUTTONDOWN && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    int lx = gui_unscale(win, mx);
    int ly = gui_unscale(win, my);
    cs->mouse_x = lx;
    cs->mouse_y = ly;
    cs->mouse_button = 1;
    cs->mouse_mods = gui_canvas_win32_mods(wp);
    SetFocus(hwnd);
    if (cs->interactive && (wp & MK_SHIFT)) {
      cs->panning = 1;
      cs->pan_moved = 0;
      cs->pan_start_x = lx;
      cs->pan_start_y = ly;
      cs->pan_orig_x = cs->pan_x;
      cs->pan_orig_y = cs->pan_y;
      SetCapture(hwnd);
      return 0;
    }
    cs->mouse_down = 1;
    if (gw->has_mouse_move_handler || gw->has_mouse_up_handler) {
      SetCapture(hwnd);
    }
    gui_ev_push(win, gw->id);
    return 0;
  }
  if (msg == WM_LBUTTONUP && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    cs->mouse_x = gui_unscale(win, mx);
    cs->mouse_y = gui_unscale(win, my);
    cs->mouse_button = 1;
    cs->mouse_mods = gui_canvas_win32_mods(wp);
    if (cs->panning) {
      cs->panning = 0;
      if (GetCapture() == hwnd) ReleaseCapture();
      return 0;
    }
    cs->mouse_down = 0;
    if (GetCapture() == hwnd) ReleaseCapture();
    if (gw->has_mouse_up_handler) {
      gui_ev_push_ex(win, gw->id, GUI_EVK_MOUSE_UP);
    }
    return 0;
  }
  if ((msg == WM_MBUTTONDOWN || msg == WM_RBUTTONDOWN) && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    int lx = gui_unscale(win, mx);
    int ly = gui_unscale(win, my);
    cs->mouse_x = lx;
    cs->mouse_y = ly;
    cs->mouse_button = (msg == WM_RBUTTONDOWN) ? 2 : 3;
    cs->mouse_mods = gui_canvas_win32_mods(wp);
    SetFocus(hwnd);
    if (cs->interactive) {
      cs->panning = 1;
      cs->pan_moved = 0;
      cs->pan_start_x = lx;
      cs->pan_start_y = ly;
      cs->pan_orig_x = cs->pan_x;
      cs->pan_orig_y = cs->pan_y;
      SetCapture(hwnd);
      return 0;
    }
    cs->mouse_down = 1;
    if (gw->has_mouse_move_handler || gw->has_mouse_up_handler) {
      SetCapture(hwnd);
    }
    gui_ev_push(win, gw->id);
    return 0;
  }
  if ((msg == WM_MBUTTONUP || msg == WM_RBUTTONUP) && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    cs->mouse_x = gui_unscale(win, mx);
    cs->mouse_y = gui_unscale(win, my);
    cs->mouse_button = (msg == WM_RBUTTONUP) ? 2 : 3;
    cs->mouse_mods = gui_canvas_win32_mods(wp);
    if (cs->panning) {
      cs->panning = 0;
      if (GetCapture() == hwnd) ReleaseCapture();
      if (msg == WM_RBUTTONUP && cs->pan_moved) {
        cs->suppress_ctx = 1;
      }
      return 0;
    }
    if (!cs->interactive && cs->mouse_down) {
      cs->mouse_down = 0;
      if (GetCapture() == hwnd) ReleaseCapture();
      if (gw->has_mouse_up_handler) {
        gui_ev_push_ex(win, gw->id, GUI_EVK_MOUSE_UP);
      }
      return 0;
    }
  }
  if (msg == WM_MBUTTONDBLCLK && win && gw && cs && cs->interactive) {
    cs->pan_x = 0.0;
    cs->pan_y = 0.0;
    cs->zoom = 1.0;
    gui_canvas_invalidate(gw);
    if (gw->has_view_change_handler) {
      gui_ev_push_coalesced_ex(win, gw->id, GUI_EVK_VIEW_CHANGE);
    }
    return 0;
  }
  if (msg == WM_MOUSEWHEEL && win && gw && cs && cs->interactive) {
    int delta = (int)(short)HIWORD(wp);
    if (delta != 0) {
      POINT pt = {(int)(short)LOWORD(lp), (int)(short)HIWORD(lp)};
      ScreenToClient(hwnd, &pt);
      double sx = (double)gui_unscale(win, pt.x);
      double sy = (double)gui_unscale(win, pt.y);
      double old_z = cs->zoom > 0.0 ? cs->zoom : 1.0;
      double steps = (double)delta / 120.0;
      double new_z = gui_canvas_clamp_zoom(cs, old_z * pow(1.15, steps));
      double wx = (sx - cs->pan_x) / old_z;
      double wy = (sy - cs->pan_y) / old_z;
      cs->zoom = new_z;
      cs->pan_x = sx - wx * new_z;
      cs->pan_y = sy - wy * new_z;
      gui_canvas_invalidate(gw);
      if (gw->has_view_change_handler) {
        gui_ev_push_coalesced_ex(win, gw->id, GUI_EVK_VIEW_CHANGE);
      }
    }
    return 0;
  }
  if (msg == WM_KEYDOWN && win && gw && cs && cs->interactive) {
    int handled = 0;
    if (wp == '0' || wp == VK_HOME) {
      cs->pan_x = 0.0;
      cs->pan_y = 0.0;
      cs->zoom = 1.0;
      handled = 1;
    } else if (wp == VK_OEM_PLUS || wp == VK_ADD || wp == VK_OEM_MINUS ||
               wp == VK_SUBTRACT) {
      RECT crc;
      GetClientRect(hwnd, &crc);
      double cx = 0.5 * (double)gui_unscale(win, crc.right - crc.left);
      double cy = 0.5 * (double)gui_unscale(win, crc.bottom - crc.top);
      double old_z = cs->zoom > 0.0 ? cs->zoom : 1.0;
      double factor = (wp == VK_OEM_PLUS || wp == VK_ADD) ? 1.15 : (1.0 / 1.15);
      double new_z = gui_canvas_clamp_zoom(cs, old_z * factor);
      double wx = (cx - cs->pan_x) / old_z;
      double wy = (cy - cs->pan_y) / old_z;
      cs->zoom = new_z;
      cs->pan_x = cx - wx * new_z;
      cs->pan_y = cy - wy * new_z;
      handled = 1;
    } else if (wp == VK_LEFT) {
      cs->pan_x += 40.0;
      handled = 1;
    } else if (wp == VK_RIGHT) {
      cs->pan_x -= 40.0;
      handled = 1;
    } else if (wp == VK_UP) {
      cs->pan_y += 40.0;
      handled = 1;
    } else if (wp == VK_DOWN) {
      cs->pan_y -= 40.0;
      handled = 1;
    }
    if (handled) {
      gui_canvas_invalidate(gw);
      if (gw->has_view_change_handler) {
        gui_ev_push_coalesced_ex(win, gw->id, GUI_EVK_VIEW_CHANGE);
      }
      return 0;
    }
  }
  if (msg == WM_CAPTURECHANGED && cs) {
    cs->mouse_down = 0;
    cs->panning = 0;
    return 0;
  }
  if (msg == WM_LBUTTONDBLCLK && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    cs->mouse_x = gui_unscale(win, mx);
    cs->mouse_y = gui_unscale(win, my);
    gui_ev_push_ex(win, gw->id, GUI_EVK_DBLCLICK);
    return 0;
  }
  if (msg == WM_MOUSEMOVE && win && gw && cs) {
    int mx = (int)(short)LOWORD(lp);
    int my = (int)(short)HIWORD(lp);
    int lx = gui_unscale(win, mx);
    int ly = gui_unscale(win, my);
    cs->mouse_x = lx;
    cs->mouse_y = ly;
    cs->mouse_mods = gui_canvas_win32_mods(wp);
    if (cs->panning) {
      int dx = lx - cs->pan_start_x;
      int dy = ly - cs->pan_start_y;
      if (dx * dx + dy * dy > 9) cs->pan_moved = 1;
      cs->pan_x = cs->pan_orig_x + (double)dx;
      cs->pan_y = cs->pan_orig_y + (double)dy;
      gui_canvas_invalidate(gw);
      if (gw->has_view_change_handler) {
        gui_ev_push_coalesced_ex(win, gw->id, GUI_EVK_VIEW_CHANGE);
      }
      return 0;
    }
    if (gw->has_mouse_move_handler) {
      gui_ev_push_coalesced_ex(win, gw->id, GUI_EVK_MOUSE_MOVE);
    }
    return 0;
  }
  if (msg == WM_SETCURSOR && cs && cs->panning) {
    SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(32646)));
    return TRUE;
  }
  if (msg == WM_CONTEXTMENU && win && win->hwnd) {
    if (cs && cs->suppress_ctx) {
      cs->suppress_ctx = 0;
      return 0;
    }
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
  cs->zoom = 1.0;
  cs->min_zoom = 0.1;
  cs->max_zoom = 20.0;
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
  cs->staged_len = 0;
  if (bg && bg[0]) gui_parse_color(bg, &cs->bg_rgb);
  gui_canvas_invalidate(gw);
}

int32_t mylang_gui_canvas_count(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->cmd_len : 0;
}

int32_t mylang_gui_canvas_width(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  if (!gui_canvas_state(win, id, &gw)) return 0;
  int32_t w = 0, h = 0;
  gui_canvas_logical_size(win, gw, &w, &h);
  return w;
}

int32_t mylang_gui_canvas_height(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  if (!gui_canvas_state(win, id, &gw)) return 0;
  int32_t w = 0, h = 0;
  gui_canvas_logical_size(win, gw, &w, &h);
  return h;
}

void mylang_gui_canvas_set_bg(void* wp, int32_t id, const char* bg) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  if (bg && bg[0]) gui_parse_color(bg, &cs->bg_rgb);
  gui_canvas_invalidate(gw);
}

int32_t mylang_gui_canvas_pop(void* wp, int32_t id) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs || cs->cmd_len <= 0) return 0;
  cs->cmd_len--;
  gui_canvas_free_cmd(&cs->cmds[cs->cmd_len]);
  gui_canvas_invalidate(gw);
  return 1;
}

void mylang_gui_canvas_truncate(void* wp, int32_t id, int32_t count) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  if (count < 0) count = 0;
  if (count >= cs->cmd_len) return;
  for (int32_t i = count; i < cs->cmd_len; ++i) {
    gui_canvas_free_cmd(&cs->cmds[i]);
  }
  cs->cmd_len = count;
  gui_canvas_invalidate(gw);
}

int32_t mylang_gui_canvas_mouse_x(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_x : 0;
}

int32_t mylang_gui_canvas_mouse_y(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_y : 0;
}

int32_t mylang_gui_canvas_mouse_down(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_down : 0;
}

int32_t mylang_gui_canvas_mouse_button(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_button : 0;
}

int32_t mylang_gui_canvas_mouse_modifiers(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->mouse_mods : 0;
}

void mylang_gui_canvas_set_interactive(void* wp, int32_t id, int32_t enabled) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) cs->interactive = enabled ? 1 : 0;
}

void mylang_gui_canvas_set_zoom_limits(void* wp, int32_t id, double min_z,
                                       double max_z) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  if (!isfinite(min_z) || min_z < 0.001) min_z = 0.001;
  if (!isfinite(max_z) || max_z < min_z) max_z = min_z;
  if (max_z > 1000.0) max_z = 1000.0;
  cs->min_zoom = min_z;
  cs->max_zoom = max_z;
  double cz = gui_canvas_clamp_zoom(cs, cs->zoom);
  if (cz != cs->zoom) {
    cs->zoom = cz;
    gui_canvas_invalidate(gw);
  }
}

void mylang_gui_canvas_set_view_ex(void* wp, int32_t id, double pan_x,
                                   double pan_y, double zoom, int32_t fire) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state(win, id, &gw);
  if (!cs) return;
  if (!isfinite(pan_x)) pan_x = 0.0;
  if (!isfinite(pan_y)) pan_y = 0.0;
  zoom = gui_canvas_clamp_zoom(cs, zoom);
  cs->pan_x = pan_x;
  cs->pan_y = pan_y;
  cs->zoom = zoom;
  gui_canvas_invalidate(gw);
  if (fire && gw && gw->has_view_change_handler) {
    gui_ev_push_ex(win, gw->id, GUI_EVK_VIEW_CHANGE);
  }
}

void mylang_gui_canvas_set_view(void* wp, int32_t id, double pan_x,
                                double pan_y, double zoom) {
  mylang_gui_canvas_set_view_ex(wp, id, pan_x, pan_y, zoom, 0);
}

void mylang_gui_canvas_reset_view_ex(void* wp, int32_t id, int32_t fire) {
  mylang_gui_canvas_set_view_ex(wp, id, 0.0, 0.0, 1.0, fire);
}

void mylang_gui_canvas_reset_view(void* wp, int32_t id) {
  mylang_gui_canvas_set_view_ex(wp, id, 0.0, 0.0, 1.0, 0);
}

double mylang_gui_canvas_pan_x(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->pan_x : 0.0;
}

double mylang_gui_canvas_pan_y(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return cs ? cs->pan_y : 0.0;
}

double mylang_gui_canvas_zoom(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  return (cs && cs->zoom > 0.0) ? cs->zoom : 1.0;
}

double mylang_gui_canvas_world_x(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return 0.0;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return ((double)cs->mouse_x - cs->pan_x) / z;
}

double mylang_gui_canvas_world_y(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return 0.0;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return ((double)cs->mouse_y - cs->pan_y) / z;
}

double mylang_gui_canvas_screen_to_world_x(void* wp, int32_t id, double sx) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return sx;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return (sx - cs->pan_x) / z;
}

double mylang_gui_canvas_screen_to_world_y(void* wp, int32_t id, double sy) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return sy;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return (sy - cs->pan_y) / z;
}

double mylang_gui_canvas_world_to_screen_x(void* wp, int32_t id, double wx) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return wx;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return wx * z + cs->pan_x;
}

double mylang_gui_canvas_world_to_screen_y(void* wp, int32_t id, double wy) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return wy;
  double z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  return wy * z + cs->pan_y;
}

static void gui_bbox_add(int* has_any, double* min_x, double* min_y,
                         double* max_x, double* max_y, CanvasMat m, double x,
                         double y) {
  double wx = m.a * x + m.c * y + m.tx;
  double wy = m.b * x + m.d * y + m.ty;
  if (!isfinite(wx) || !isfinite(wy)) return;
  if (!*has_any) {
    *min_x = *max_x = wx;
    *min_y = *max_y = wy;
    *has_any = 1;
  } else {
    if (wx < *min_x) *min_x = wx;
    if (wx > *max_x) *max_x = wx;
    if (wy < *min_y) *min_y = wy;
    if (wy > *max_y) *max_y = wy;
  }
}

int32_t mylang_gui_canvas_fit_to_content(void* wp, int32_t id, double padding,
                                         int32_t fire) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state(win, id, &gw);
  if (!cs || cs->cmd_len <= 0) return 0;
  CanvasMat stack[GUI_CANVAS_XFORM_STACK_MAX];
  int32_t sp = 0;
  CanvasMat cur = {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
  int has_any = 0;
  double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
  for (int32_t i = 0; i < cs->cmd_len; ++i) {
    CanvasCmd* c = &cs->cmds[i];
    if (c->kind == CANVAS_CMD_SAVE) {
      if (sp < GUI_CANVAS_XFORM_STACK_MAX) stack[sp++] = cur;
    } else if (c->kind == CANVAS_CMD_RESTORE) {
      if (sp > 0) cur = stack[--sp];
    } else if (c->kind == CANVAS_CMD_RESET_XFORM) {
      cur = (CanvasMat){1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
    } else if (c->kind == CANVAS_CMD_TRANSLATE) {
      CanvasMat t = {1.0, 0.0, 0.0, 1.0, c->p[0], c->p[1]};
      cur = gui_mat_mul(cur, t);
    } else if (c->kind == CANVAS_CMD_SCALE) {
      CanvasMat s = {c->p[0], 0.0, 0.0, c->p[1], 0.0, 0.0};
      cur = gui_mat_mul(cur, s);
    } else if (c->kind == CANVAS_CMD_ROTATE) {
      double rad = c->p[0] * GUI_CANVAS_PI / 180.0;
      CanvasMat r = {cos(rad), sin(rad), -sin(rad), cos(rad), 0.0, 0.0};
      cur = gui_mat_mul(cur, r);
    } else if (c->kind == CANVAS_CMD_POINT) {
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
    } else if (c->kind == CANVAS_CMD_LINE) {
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[2], c->p[3]);
    } else if (c->kind == CANVAS_CMD_RECT || c->kind == CANVAS_CMD_ROUND_RECT ||
               c->kind == CANVAS_CMD_IMAGE) {
      double w = c->p[2] > 0.0 ? c->p[2] : (c->kind == CANVAS_CMD_IMAGE ? 32.0 : c->p[2]);
      double h = c->p[3] > 0.0 ? c->p[3] : (c->kind == CANVAS_CMD_IMAGE ? 32.0 : c->p[3]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0] + w, c->p[1]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0] + w, c->p[1] + h);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1] + h);
    } else if (c->kind == CANVAS_CMD_ELLIPSE || c->kind == CANVAS_CMD_ARC) {
      double cx = c->p[0], cy = c->p[1], rx = fabs(c->p[2]), ry = fabs(c->p[3]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, cx - rx, cy - ry);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, cx + rx, cy + ry);
    } else if ((c->kind == CANVAS_CMD_POLYLINE || c->kind == CANVAS_CMD_POLYGON) &&
               c->pts_len > 0) {
      for (int32_t k = 0; k < c->pts_len; ++k) {
        gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->pts_x[k], c->pts_y[k]);
      }
    } else if (c->kind == CANVAS_CMD_QUAD) {
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[2], c->p[3]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[4], c->p[5]);
    } else if (c->kind == CANVAS_CMD_BEZIER) {
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[2], c->p[3]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[4], c->p[5]);
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[6], c->p[7]);
    } else if (c->kind == CANVAS_CMD_TEXT) {
      gui_bbox_add(&has_any, &min_x, &min_y, &max_x, &max_y, cur, c->p[0], c->p[1]);
    }
  }
  if (!has_any) return 0;
  int32_t cw = 0, ch = 0;
  gui_canvas_logical_size(win, gw, &cw, &ch);
  if (!isfinite(padding) || padding < 0.0) padding = 0.0;
  double avail_w = (double)cw - 2.0 * padding;
  double avail_h = (double)ch - 2.0 * padding;
  if (avail_w < 10.0) avail_w = (double)cw;
  if (avail_h < 10.0) avail_h = (double)ch;
  double bw = max_x - min_x;
  double bh = max_y - min_y;
  double z = 1.0;
  if (bw > 1e-6 && bh > 1e-6) {
    double zx = avail_w / bw;
    double zy = avail_h / bh;
    z = zx < zy ? zx : zy;
  } else if (bw > 1e-6) {
    z = avail_w / bw;
  } else if (bh > 1e-6) {
    z = avail_h / bh;
  }
  z = gui_canvas_clamp_zoom(cs, z);
  double cx = 0.5 * (min_x + max_x);
  double cy = 0.5 * (min_y + max_y);
  double px = 0.5 * (double)cw - cx * z;
  double py = 0.5 * (double)ch - cy * z;
  mylang_gui_canvas_set_view_ex(wp, id, px, py, z, fire);
  return 1;
}

void mylang_gui_canvas_sim_wheel(void* wp, int32_t id, int32_t x, int32_t y,
                                 int32_t delta) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs || !cs->interactive || delta == 0) return;
  double sx = (double)x;
  double sy = (double)y;
  double old_z = cs->zoom > 0.0 ? cs->zoom : 1.0;
  double new_z = gui_canvas_clamp_zoom(cs, old_z * pow(1.15, (double)delta / 120.0));
  double wx = (sx - cs->pan_x) / old_z;
  double wy = (sy - cs->pan_y) / old_z;
  cs->zoom = new_z;
  cs->pan_x = sx - wx * new_z;
  cs->pan_y = sy - wy * new_z;
  gui_canvas_invalidate(gw);
  if (gw && gw->has_view_change_handler) {
    gui_ev_push_ex((MylangGuiWindow*)wp, gw->id, GUI_EVK_VIEW_CHANGE);
  }
}

void mylang_gui_canvas_set_mouse_handlers(void* wp, int32_t id,
                                          int32_t has_move, int32_t has_up) {
  GuiWidget* gw = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!gw) return;
  if (has_move >= 0) gw->has_mouse_move_handler = has_move ? 1 : 0;
  if (has_up >= 0) gw->has_mouse_up_handler = has_up ? 1 : 0;
}

void mylang_gui_canvas_set_view_handler(void* wp, int32_t id, int32_t has_vc) {
  GuiWidget* gw = gui_find_widget((MylangGuiWindow*)wp, id);
  if (!gw) return;
  gw->has_view_change_handler = has_vc ? 1 : 0;
}

void mylang_gui_canvas_set_grid(void* wp, int32_t id, double spacing,
                                const char* color, int32_t axes) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  cs->grid_spacing = (isfinite(spacing) && spacing > 0.0) ? spacing : 0.0;
  cs->grid_rgb = 0xE5E7EBu;
  if (color && color[0]) gui_parse_color(color, &cs->grid_rgb);
  cs->grid_axes = axes ? 1 : 0;
  gui_canvas_invalidate(gw);
}

#ifdef _WIN32
static HBITMAP gui_canvas_render_export_bmp(MylangGuiWindow* win, GuiWidget* gw,
                                            GuiCanvasState* cs, double scale,
                                            HDC scr, int* out_w, int* out_h) {
  int base_w = gw->w > 0 ? gw->w : 360;
  int base_h = gw->h > 0 ? gw->h : 240;
  if (gw->hwnd) {
    RECT rc;
    if (GetClientRect(gw->hwnd, &rc)) {
      int cw = rc.right - rc.left;
      int ch = rc.bottom - rc.top;
      if (cw > 0 && ch > 0) {
        base_w = cw;
        base_h = ch;
      }
    }
  }
  if (!isfinite(scale) || scale < 0.25) scale = 1.0;
  if (scale > 4.0) scale = 4.0;
  int w = (int)llround((double)base_w * scale);
  int h = (int)llround((double)base_h * scale);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (w > 8192) w = 8192;
  if (h > 8192) h = 8192;
  if (out_w) *out_w = w;
  if (out_h) *out_h = h;
  int ss = (w <= 2048 && h <= 2048) ? 2 : 1;
  int rw = w * ss;
  int rh = h * ss;
  HDC mdc = CreateCompatibleDC(scr);
  HBITMAP bmp = CreateCompatibleBitmap(scr, w, h);
  if (!mdc || !bmp) {
    if (bmp) DeleteObject(bmp);
    if (mdc) DeleteDC(mdc);
    return NULL;
  }
  HGDIOBJ old = SelectObject(mdc, bmp);
  if (ss == 1) {
    gui_canvas_render(win, gw, cs, mdc, w, h, scale);
  } else {
    HDC sdc = CreateCompatibleDC(scr);
    HBITMAP sbmp = CreateCompatibleBitmap(scr, rw, rh);
    if (sdc && sbmp) {
      HGDIOBJ sold = SelectObject(sdc, sbmp);
      gui_canvas_render(win, gw, cs, sdc, rw, rh, scale * (double)ss);
      int prev_mode = SetStretchBltMode(mdc, HALFTONE);
      SetBrushOrgEx(mdc, 0, 0, NULL);
      StretchBlt(mdc, 0, 0, w, h, sdc, 0, 0, rw, rh, SRCCOPY);
      SetStretchBltMode(mdc, prev_mode);
      SelectObject(sdc, sold);
    } else {
      gui_canvas_render(win, gw, cs, mdc, w, h, scale);
    }
    if (sbmp) DeleteObject(sbmp);
    if (sdc) DeleteDC(sdc);
  }
  SelectObject(mdc, old);
  DeleteDC(mdc);
  return bmp;
}
#endif

int32_t mylang_gui_canvas_save_bmp_ex(void* wp, int32_t id, const char* path,
                                      double scale) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state(win, id, &gw);
  if (!win || !gw || !cs || !path || !path[0]) return 0;
#ifdef _WIN32
  HDC scr = GetDC(NULL);
  int w = 0, h = 0;
  HBITMAP bmp = gui_canvas_render_export_bmp(win, gw, cs, scale, scr, &w, &h);
  HDC mdc = CreateCompatibleDC(scr);
  int32_t ok = 0;
  if (mdc && bmp && w > 0 && h > 0) {
    int stride = (w * 3 + 3) & ~3;
    uint32_t img_sz = (uint32_t)stride * (uint32_t)h;
    unsigned char* bits = (unsigned char*)mylang_calloc(1, img_sz);
    if (bits) {
      BITMAPINFO bi;
      memset(&bi, 0, sizeof(bi));
      bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bi.bmiHeader.biWidth = w;
      bi.bmiHeader.biHeight = h;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 24;
      bi.bmiHeader.biCompression = BI_RGB;
      if (GetDIBits(mdc, bmp, 0, (UINT)h, bits, &bi, DIB_RGB_COLORS)) {
        wchar_t* wp_path = gui_utf8_to_wide(path);
        FILE* f = wp_path ? _wfopen(wp_path, L"wb") : NULL;
        mylang_free(wp_path);
        if (f) {
          BITMAPFILEHEADER bfh;
          memset(&bfh, 0, sizeof(bfh));
          bfh.bfType = 0x4D42u;
          bfh.bfOffBits =
              (DWORD)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER));
          bfh.bfSize = bfh.bfOffBits + img_sz;
          if (fwrite(&bfh, sizeof(bfh), 1, f) == 1 &&
              fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, f) == 1 &&
              fwrite(bits, 1, img_sz, f) == img_sz) {
            ok = 1;
          }
          fclose(f);
        }
      }
      mylang_free(bits);
    }
  }
  if (bmp) DeleteObject(bmp);
  if (mdc) DeleteDC(mdc);
  if (scr) ReleaseDC(NULL, scr);
  return ok;
#else
  (void)scale;
  return 0;
#endif
}

int32_t mylang_gui_canvas_save_bmp(void* wp, int32_t id, const char* path) {
  return mylang_gui_canvas_save_bmp_ex(wp, id, path, 1.0);
}

int32_t mylang_gui_canvas_save_png_ex(void* wp, int32_t id, const char* path,
                                      double scale) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state(win, id, &gw);
  if (!win || !gw || !cs || !path || !path[0]) return 0;
#ifdef _WIN32
  if (!gui_gdip_ensure()) return 0;
  HDC scr = GetDC(NULL);
  int w = 0, h = 0;
  HBITMAP bmp = gui_canvas_render_export_bmp(win, gw, cs, scale, scr, &w, &h);
  int32_t ok = 0;
  if (bmp) {
    void* gp_bmp = NULL;
    if (g_gdip.create_bmp_from_hbmp(bmp, NULL, &gp_bmp) == 0 && gp_bmp) {
      static const CLSID kPngClsid = {
          0x557cf406u,
          0x1a04u,
          0x11d3u,
          {0x9au, 0x73u, 0x00u, 0x00u, 0xf8u, 0x1eu, 0xf3u, 0x2eu}};
      wchar_t* wp_path = gui_utf8_to_wide(path);
      if (wp_path) {
        if (g_gdip.save_image(gp_bmp, wp_path, &kPngClsid, NULL) == 0) {
          ok = 1;
        }
        mylang_free(wp_path);
      }
      g_gdip.dispose_image(gp_bmp);
    }
    DeleteObject(bmp);
  }
  if (scr) ReleaseDC(NULL, scr);
  return ok;
#else
  (void)scale;
  return 0;
#endif
}

int32_t mylang_gui_canvas_save_png(void* wp, int32_t id, const char* path) {
  return mylang_gui_canvas_save_png_ex(wp, id, path, 1.0);
}

void mylang_gui_canvas_sim_mouse_ex(void* wp, int32_t id, int32_t x, int32_t y,
                                    int32_t kind, int32_t button,
                                    int32_t mods) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state(win, id, &gw);
  if (!win || !gw || !cs) return;
  cs->mouse_x = x;
  cs->mouse_y = y;
  cs->mouse_mods = mods;
  if (button > 0) cs->mouse_button = button;
  if (kind == 0) {
    if (cs->mouse_button == 0) cs->mouse_button = 1;
    cs->mouse_down = 1;
    gui_ev_push(win, gw->id);
  } else if (kind == 1) {
    if (gw->has_mouse_move_handler) {
      gui_ev_push_ex(win, gw->id, GUI_EVK_MOUSE_MOVE);
    }
  } else if (kind == 2) {
    cs->mouse_down = 0;
    if (gw->has_mouse_up_handler) {
      gui_ev_push_ex(win, gw->id, GUI_EVK_MOUSE_UP);
    }
  }
}

void mylang_gui_canvas_sim_mouse(void* wp, int32_t id, int32_t x, int32_t y,
                                 int32_t kind) {
  mylang_gui_canvas_sim_mouse_ex(wp, id, x, y, kind, 1, 0);
}

void mylang_gui_canvas_set_line_dash(void* wp, int32_t id, const char* style) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  int32_t s = 0;
  if (style) {
    if (strcmp(style, "dash") == 0) s = 1;
    else if (strcmp(style, "dot") == 0) s = 2;
    else if (strcmp(style, "dashdot") == 0) s = 3;
  }
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_LINE_STYLE);
  c->line_style = s;
}

void mylang_gui_canvas_set_alpha(void* wp, int32_t id, double alpha) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  if (!isfinite(alpha) || alpha < 0.0) alpha = 0.0;
  if (alpha > 1.0) alpha = 1.0;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_ALPHA);
  c->p[0] = alpha;
}

void mylang_gui_canvas_clip_rect(void* wp, int32_t id, double x, double y,
                                 double w, double h) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_CLIP_RECT);
  c->p[0] = x;
  c->p[1] = y;
  c->p[2] = w;
  c->p[3] = h;
}

void mylang_gui_canvas_reset_clip(void* wp, int32_t id) {
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, NULL);
  if (cs) gui_canvas_push(cs, CANVAS_CMD_RESET_CLIP);
}

void mylang_gui_canvas_round_rect(void* wp, int32_t id, double x, double y,
                                  double w, double h, double radius,
                                  const char* color, const char* fill,
                                  double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_ROUND_RECT);
  c->p[0] = x;
  c->p[1] = y;
  c->p[2] = w;
  c->p[3] = h;
  c->p[4] = radius;
  c->has_stroke = gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->has_fill = gui_canvas_parse_color_rgba(fill, &c->fill_rgb, &c->fill_alpha);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_arc_ex(void* wp, int32_t id, double cx, double cy,
                              double rx, double ry, double start_deg,
                              double sweep_deg, const char* color,
                              const char* fill, double width) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_ARC);
  c->p[0] = cx;
  c->p[1] = cy;
  c->p[2] = rx;
  c->p[3] = ry;
  c->p[4] = start_deg;
  c->p[5] = sweep_deg;
  c->has_stroke = gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->has_fill = gui_canvas_parse_color_rgba(fill, &c->fill_rgb, &c->fill_alpha);
  if (!c->has_stroke && !c->has_fill) {
    c->stroke_rgb = 0x000000u;
    c->stroke_alpha = 255u;
    c->has_stroke = 1;
  }
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_arc(void* wp, int32_t id, double cx, double cy,
                           double rx, double ry, double start_deg,
                           double sweep_deg, const char* color, double width) {
  mylang_gui_canvas_arc_ex(wp, id, cx, cy, rx, ry, start_deg, sweep_deg, color,
                           "", width);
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
  c->stroke_alpha = 255u;
  c->has_stroke = 1;
  gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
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
  c->stroke_alpha = 255u;
  c->has_stroke = 1;
  gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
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
  c->has_stroke = gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->has_fill = gui_canvas_parse_color_rgba(fill, &c->fill_rgb, &c->fill_alpha);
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
  c->has_stroke = gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->has_fill = gui_canvas_parse_color_rgba(fill, &c->fill_rgb, &c->fill_alpha);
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
  c->has_stroke = gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->has_fill = gui_canvas_parse_color_rgba(fill, &c->fill_rgb, &c->fill_alpha);
  if (kind == CANVAS_CMD_POLYLINE && !c->has_stroke) {
    c->stroke_rgb = 0x000000u;
    c->stroke_alpha = 255u;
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
  c->stroke_alpha = 255u;
  c->has_stroke = 1;
  gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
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
  c->stroke_alpha = 255u;
  c->has_stroke = 1;
  gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->size = width > 0.0 ? width : 1.0;
  gui_canvas_invalidate(gw);
}

static int32_t gui_canvas_parse_align(const char* s) {
  if (!s) return 0;
  if (strcmp(s, "center") == 0) return 1;
  if (strcmp(s, "right") == 0) return 2;
  return 0;
}

static int32_t gui_canvas_parse_valign(const char* s) {
  if (!s) return 0;
  if (strcmp(s, "middle") == 0 || strcmp(s, "center") == 0) return 1;
  if (strcmp(s, "bottom") == 0) return 2;
  return 0;
}

void mylang_gui_canvas_text_ex(void* wp, int32_t id, double x, double y,
                               const char* text, const char* color,
                               int32_t size, int32_t bold, int32_t italic,
                               const char* align, const char* valign,
                               const char* font_family) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_TEXT);
  c->p[0] = x;
  c->p[1] = y;
  c->text = gui_strdup(text ? text : "");
  c->font_family = (font_family && font_family[0]) ? gui_strdup(font_family) : NULL;
  c->stroke_rgb = 0x000000u;
  c->stroke_alpha = 255u;
  c->has_stroke = 1;
  gui_canvas_parse_color_rgba(color, &c->stroke_rgb, &c->stroke_alpha);
  c->size = size > 0 ? (double)size : 12.0;
  c->bold = bold ? 1 : 0;
  c->italic = italic ? 1 : 0;
  c->align = gui_canvas_parse_align(align);
  c->valign = gui_canvas_parse_valign(valign);
  gui_canvas_invalidate(gw);
}

void mylang_gui_canvas_text(void* wp, int32_t id, double x, double y,
                            const char* text, const char* color, int32_t size,
                            int32_t bold, int32_t italic) {
  mylang_gui_canvas_text_ex(wp, id, x, y, text, color, size, bold, italic,
                            "left", "top", "Segoe UI");
}

static void gui_canvas_measure_text_impl(const char* text, int32_t size,
                                         int32_t bold, int32_t italic,
                                         const char* font_family, double* out_w,
                                         double* out_h) {
  double pt_sz = size > 0 ? (double)size : 12.0;
  double line_h = (pt_sz * 96.0 / 72.0) * 1.25;
  if (!text || !text[0]) {
    if (out_w) *out_w = 0.0;
    if (out_h) *out_h = 0.0;
    return;
  }
#ifdef _WIN32
  HDC hdc = CreateCompatibleDC(NULL);
  if (hdc) {
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -(LONG)llround((pt_sz * 96.0) / 72.0);
    if (lf.lfHeight == 0) lf.lfHeight = -1;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = italic ? TRUE : FALSE;
    lf.lfQuality = ANTIALIASED_QUALITY;
    gui_canvas_set_lf_face(&lf, font_family);
    HFONT hf = CreateFontIndirectW(&lf);
    HGDIOBJ of = hf ? SelectObject(hdc, hf) : NULL;
    wchar_t* wt = gui_utf8_to_wide(text);
    double max_w = 0.0;
    int nlines = 0;
    const wchar_t* seg = wt;
    while (seg) {
      const wchar_t* nl = wcschr(seg, L'\n');
      size_t slen = nl ? (size_t)(nl - seg) : wcslen(seg);
      if (slen > 0 && seg[slen - 1] == L'\r') slen--;
      nlines++;
      if (slen > 0) {
        SIZE sz = {0, 0};
        if (GetTextExtentPoint32W(hdc, seg, (int)slen, &sz)) {
          if ((double)sz.cx > max_w) max_w = (double)sz.cx;
        }
      }
      if (!nl) break;
      seg = nl + 1;
    }
    mylang_free(wt);
    if (of) SelectObject(hdc, of);
    if (hf) DeleteObject(hf);
    DeleteDC(hdc);
    if (out_w) *out_w = max_w;
    if (out_h) *out_h = (double)nlines * line_h;
    return;
  }
#else
  (void)bold;
  (void)italic;
  (void)font_family;
#endif
  size_t max_chars = 0, cur_chars = 0;
  int nlines = 1;
  for (const char* p = text; *p; ++p) {
    if (*p == '\n') {
      if (cur_chars > max_chars) max_chars = cur_chars;
      cur_chars = 0;
      nlines++;
    } else if (*p != '\r') {
      cur_chars++;
    }
  }
  if (cur_chars > max_chars) max_chars = cur_chars;
  if (out_w) *out_w = (double)max_chars * (pt_sz * 96.0 / 72.0) * 0.55;
  if (out_h) *out_h = (double)nlines * line_h;
}

double mylang_gui_canvas_measure_text_w(void* wp, int32_t id, const char* text,
                                        int32_t size, int32_t bold,
                                        int32_t italic,
                                        const char* font_family) {
  (void)wp;
  (void)id;
  double w = 0.0;
  gui_canvas_measure_text_impl(text, size, bold, italic, font_family, &w, NULL);
  return w;
}

double mylang_gui_canvas_measure_text_h(void* wp, int32_t id, const char* text,
                                        int32_t size, int32_t bold,
                                        int32_t italic,
                                        const char* font_family) {
  (void)wp;
  (void)id;
  double h = 0.0;
  gui_canvas_measure_text_impl(text, size, bold, italic, font_family, NULL, &h);
  return h;
}

void mylang_gui_canvas_image(void* wp, int32_t id, const char* path, double x,
                             double y, double w, double h) {
  GuiWidget* gw = NULL;
  GuiCanvasState* cs = gui_canvas_state((MylangGuiWindow*)wp, id, &gw);
  if (!cs || !path || !path[0]) return;
  CanvasCmd* c = gui_canvas_push(cs, CANVAS_CMD_IMAGE);
  c->p[0] = x;
  c->p[1] = y;
  c->p[2] = w;
  c->p[3] = h;
  c->text = gui_strdup(path);
  gui_canvas_invalidate(gw);
}

/* ---- Lightweight Chart series store for lib.plot ---- */
typedef struct {
  char* label;
  char* color;
  char* kind;
  double width;
  double* xs;
  double* ys;
  int32_t len;
  int32_t cap;
} MylangPlotSeries;

typedef struct {
  int32_t is_vertical;
  double value;
  char* label;
  char* color;
} MylangPlotRefLine;

typedef struct {
  MylangPlotSeries* items;
  int32_t len;
  int32_t cap;
  int32_t has_xlim;
  double xlim_min;
  double xlim_max;
  int32_t has_ylim;
  double ylim_min;
  double ylim_max;
  int32_t dark;
  int32_t show_values;
  char* subtitle;
  char** x_labels;
  int32_t x_labels_len;
  int32_t x_labels_cap;
  MylangPlotRefLine* refs;
  int32_t refs_len;
  int32_t refs_cap;
} MylangPlotState;

void* mylang_plot_new(void) {
  MylangPlotState* st = (MylangPlotState*)mylang_alloc(sizeof(MylangPlotState));
  if (st) memset(st, 0, sizeof(*st));
  return st;
}

void mylang_plot_clear_x_labels(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  for (int32_t i = 0; i < st->x_labels_len; i++) {
    mylang_free(st->x_labels[i]);
  }
  st->x_labels_len = 0;
}

void mylang_plot_clear(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  for (int32_t i = 0; i < st->len; i++) {
    mylang_free(st->items[i].label);
    mylang_free(st->items[i].color);
    mylang_free(st->items[i].kind);
    mylang_free(st->items[i].xs);
    mylang_free(st->items[i].ys);
  }
  st->len = 0;
  for (int32_t i = 0; i < st->refs_len; i++) {
    mylang_free(st->refs[i].label);
    mylang_free(st->refs[i].color);
  }
  st->refs_len = 0;
  mylang_plot_clear_x_labels(st);
}

void mylang_plot_free(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  mylang_plot_clear(st);
  mylang_free(st->subtitle);
  mylang_free(st->x_labels);
  mylang_free(st->refs);
  mylang_free(st->items);
  mylang_free(st);
}

int32_t mylang_plot_add(void* p, const char* label, const char* color,
                        const char* kind, double width) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return -1;
  if (st->len >= st->cap) {
    int32_t ncap = st->cap ? (st->cap + (st->cap >> 1) + 4) : 8;
    MylangPlotSeries* ni = (MylangPlotSeries*)mylang_realloc(
        st->items, (size_t)ncap * sizeof(MylangPlotSeries));
    if (!ni) return -1;
    st->items = ni;
    st->cap = ncap;
  }
  int32_t idx = st->len++;
  MylangPlotSeries* s = &st->items[idx];
  memset(s, 0, sizeof(*s));
  s->label = gui_strdup(label ? label : "");
  s->color = gui_strdup(color ? color : "#0067C0");
  s->kind = gui_strdup(kind ? kind : "line");
  s->width = width;
  return idx;
}

void mylang_plot_push_pt(void* p, int32_t idx, double x, double y) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return;
  MylangPlotSeries* s = &st->items[idx];
  if (s->len >= s->cap) {
    int32_t ncap = s->cap ? (s->cap + (s->cap >> 1) + 8) : 16;
    double* nx = (double*)mylang_realloc(s->xs, (size_t)ncap * sizeof(double));
    if (!nx) return;
    s->xs = nx;
    double* ny = (double*)mylang_realloc(s->ys, (size_t)ncap * sizeof(double));
    if (!ny) return;
    s->ys = ny;
    s->cap = ncap;
  }
  s->xs[s->len] = x;
  s->ys[s->len] = y;
  s->len++;
}

int32_t mylang_plot_count(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->len : 0;
}

int32_t mylang_plot_series_len(void* p, int32_t idx) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return 0;
  return st->items[idx].len;
}

double mylang_plot_series_x(void* p, int32_t idx, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return 0.0;
  MylangPlotSeries* s = &st->items[idx];
  if (i < 0 || i >= s->len) return 0.0;
  return s->xs[i];
}

double mylang_plot_series_y(void* p, int32_t idx, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return 0.0;
  MylangPlotSeries* s = &st->items[idx];
  if (i < 0 || i >= s->len) return 0.0;
  return s->ys[i];
}

const char* mylang_plot_series_label(void* p, int32_t idx) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return gui_strdup("");
  return gui_strdup(st->items[idx].label ? st->items[idx].label : "");
}

const char* mylang_plot_series_color(void* p, int32_t idx) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return gui_strdup("#0067C0");
  return gui_strdup(st->items[idx].color ? st->items[idx].color : "#0067C0");
}

const char* mylang_plot_series_kind(void* p, int32_t idx) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return gui_strdup("line");
  return gui_strdup(st->items[idx].kind ? st->items[idx].kind : "line");
}

double mylang_plot_series_width(void* p, int32_t idx) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || idx < 0 || idx >= st->len) return 2.0;
  return st->items[idx].width;
}

void mylang_plot_set_xlim(void* p, double lo, double hi) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  st->has_xlim = 1;
  st->xlim_min = lo;
  st->xlim_max = hi;
}

int32_t mylang_plot_has_xlim(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->has_xlim : 0;
}

double mylang_plot_xlim_min(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->xlim_min : 0.0;
}

double mylang_plot_xlim_max(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->xlim_max : 1.0;
}

void mylang_plot_set_ylim(void* p, double lo, double hi) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  st->has_ylim = 1;
  st->ylim_min = lo;
  st->ylim_max = hi;
}

int32_t mylang_plot_has_ylim(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->has_ylim : 0;
}

double mylang_plot_ylim_min(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->ylim_min : 0.0;
}

double mylang_plot_ylim_max(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->ylim_max : 1.0;
}

void mylang_plot_set_dark(void* p, int32_t dark) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (st) st->dark = dark ? 1 : 0;
}

int32_t mylang_plot_is_dark(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->dark : 0;
}

void mylang_plot_set_show_values(void* p, int32_t show) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (st) st->show_values = show ? 1 : 0;
}

int32_t mylang_plot_show_values(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->show_values : 0;
}

void mylang_plot_set_subtitle(void* p, const char* s) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  mylang_free(st->subtitle);
  st->subtitle = gui_strdup(s ? s : "");
}

const char* mylang_plot_subtitle(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return gui_strdup((st && st->subtitle) ? st->subtitle : "");
}

void mylang_plot_push_x_label(void* p, const char* s) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  if (st->x_labels_len >= st->x_labels_cap) {
    int32_t ncap = st->x_labels_cap ? (st->x_labels_cap + (st->x_labels_cap >> 1) + 4) : 8;
    char** nl = (char**)mylang_realloc(st->x_labels, (size_t)ncap * sizeof(char*));
    if (!nl) return;
    st->x_labels = nl;
    st->x_labels_cap = ncap;
  }
  st->x_labels[st->x_labels_len++] = gui_strdup(s ? s : "");
}

int32_t mylang_plot_x_label_count(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->x_labels_len : 0;
}

const char* mylang_plot_x_label_get(void* p, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || i < 0 || i >= st->x_labels_len) return gui_strdup("");
  return gui_strdup(st->x_labels[i] ? st->x_labels[i] : "");
}

void mylang_plot_add_ref(void* p, int32_t is_vert, double val,
                         const char* label, const char* color) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st) return;
  if (st->refs_len >= st->refs_cap) {
    int32_t ncap = st->refs_cap ? (st->refs_cap + (st->refs_cap >> 1) + 4) : 8;
    MylangPlotRefLine* nr = (MylangPlotRefLine*)mylang_realloc(
        st->refs, (size_t)ncap * sizeof(MylangPlotRefLine));
    if (!nr) return;
    st->refs = nr;
    st->refs_cap = ncap;
  }
  MylangPlotRefLine* r = &st->refs[st->refs_len++];
  r->is_vertical = is_vert ? 1 : 0;
  r->value = val;
  r->label = gui_strdup(label ? label : "");
  r->color = gui_strdup((color && color[0]) ? color : "#EF4444");
}

int32_t mylang_plot_ref_count(void* p) {
  MylangPlotState* st = (MylangPlotState*)p;
  return st ? st->refs_len : 0;
}

int32_t mylang_plot_ref_is_vert(void* p, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || i < 0 || i >= st->refs_len) return 0;
  return st->refs[i].is_vertical;
}

double mylang_plot_ref_val(void* p, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || i < 0 || i >= st->refs_len) return 0.0;
  return st->refs[i].value;
}

const char* mylang_plot_ref_label(void* p, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || i < 0 || i >= st->refs_len) return gui_strdup("");
  return gui_strdup(st->refs[i].label ? st->refs[i].label : "");
}

const char* mylang_plot_ref_color(void* p, int32_t i) {
  MylangPlotState* st = (MylangPlotState*)p;
  if (!st || i < 0 || i >= st->refs_len) return gui_strdup("#EF4444");
  return gui_strdup(st->refs[i].color ? st->refs[i].color : "#EF4444");
}
