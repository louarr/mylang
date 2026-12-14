/* HTML Lite rich text & table viewer control (included by mylang_gui.c). */

#define HTML_MAX_DEPTH 64
#define HTML_ALIGN_LEFT 0
#define HTML_ALIGN_CENTER 1
#define HTML_ALIGN_RIGHT 2
#define HTML_VALIGN_TOP 0
#define HTML_VALIGN_MIDDLE 1
#define HTML_VALIGN_BOTTOM 2

typedef struct {
  uint32_t fg_rgb;
  uint32_t bg_rgb;
  int32_t has_bg;
  int32_t font_size;
  int32_t bold;
  int32_t italic;
  int32_t underline;
  int32_t strike;
  int32_t mono;
  int32_t align;
  int32_t valign;
  int32_t line_height_pct;
  int32_t pad_t, pad_r, pad_b, pad_l;
  int32_t mar_t, mar_r, mar_b, mar_l;
  uint32_t border_rgb;
  int32_t border_w;
  int32_t border_t_w;
  int32_t border_r_w;
  int32_t border_l_w;
  int32_t border_b_w;
  int32_t border_radius;
  int32_t width_px;
  int32_t width_pct;
  int32_t height_px;
  int32_t display_none;
  char* href;
} HtmlStyle;

typedef struct {
  char* text;
  HtmlStyle style;
  int32_t is_br;
} HtmlSpan;

typedef struct {
  int32_t is_header;
  int32_t colspan;
  int32_t rowspan;
  HtmlStyle style;
  HtmlSpan* spans;
  int32_t span_len;
  int32_t span_cap;
} HtmlTableCell;

typedef struct {
  HtmlStyle style;
  HtmlTableCell* cells;
  int32_t cell_len;
  int32_t cell_cap;
} HtmlTableRow;

typedef enum {
  HTML_BLK_TEXT = 1,
  HTML_BLK_HR = 2,
  HTML_BLK_TABLE = 3,
  HTML_BLK_BOX_BEGIN = 4,
  HTML_BLK_BOX_END = 5,
  HTML_BLK_IMG = 6
} HtmlBlockKind;

typedef struct {
  HtmlBlockKind kind;
  HtmlStyle style;
  char* elem_id;
  char* list_marker;
  char* img_src;
  char* img_alt;
  int32_t img_w;
  int32_t img_h;
  int32_t is_pre;
  int32_t indent_px;
  HtmlSpan* spans;
  int32_t span_len;
  int32_t span_cap;
  HtmlTableRow* rows;
  int32_t row_len;
  int32_t row_cap;
  int32_t cellpadding;
} HtmlBlock;

typedef struct {
  int32_t x, y, w, h;
  uint32_t bg_rgb;
  int32_t has_bg;
  uint32_t border_rgb;
  int32_t border_w;
  int32_t border_t_w;
  int32_t border_r_w;
  int32_t border_l_w;
  int32_t border_b_w;
  int32_t border_radius;
} HtmlDrawBox;

typedef struct {
  int32_t x, y, w, h;
  char* text;
  char* href;
  uint32_t fg_rgb;
  uint32_t bg_rgb;
  int32_t has_bg;
  int32_t font_size;
  int32_t bold;
  int32_t italic;
  int32_t underline;
  int32_t strike;
  int32_t mono;
} HtmlDrawText;

typedef struct {
  int32_t x, y, w, h;
  char* href;
} HtmlLinkHit;

typedef struct {
  char* id;
  int32_t y;
} HtmlAnchor;

typedef struct {
  int32_t x, y, w, h;
  char* src;
  char* alt;
  uint32_t border_rgb;
  int32_t border_w;
  void* gp_img;
} HtmlDrawImg;

typedef struct {
  char* raw_html;
  char* last_link;
  char* doc_title;
  char* base_dir;
  char* user_css;
  int32_t zoom_pct;
  uint32_t default_bg_rgb;
  uint32_t bg_rgb;
  HtmlBlock* blocks;
  int32_t block_len;
  int32_t block_cap;
  HtmlDrawBox* boxes;
  int32_t box_len;
  int32_t box_cap;
  HtmlDrawText* texts;
  int32_t text_len;
  int32_t text_cap;
  HtmlDrawImg* imgs;
  int32_t img_len;
  int32_t img_cap;
  HtmlLinkHit* links;
  int32_t link_len;
  int32_t link_cap;
  HtmlAnchor* anchors;
  int32_t anchor_len;
  int32_t anchor_cap;
  char* hovered_href;
  int32_t hover_tracking;
  char* find_query;
  int32_t find_match_count;
  int32_t find_active_idx;
  int32_t table_count;
  int32_t doc_link_count;
  int32_t css_rule_count;
  int32_t content_h;
  int32_t content_w;
  int32_t scroll_y;
  int32_t scroll_x;
  int32_t layout_w;
  int32_t layout_dpi;
  int32_t dirty_layout;
  int32_t sel_active;
  int32_t is_selecting;
  int32_t drag_moved;
  int32_t sel_x1, sel_y1, sel_x2, sel_y2;
#ifdef _WIN32
  HDC cache_dc;
  HBITMAP cache_bmp;
  HGDIOBJ cache_old;
  int32_t cache_w;
  int32_t cache_h;
#endif
} GuiHtmlState;

static int html_tolower(int c) {
  return (c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c;
}

static int html_stricmp_n(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    int ca = html_tolower((unsigned char)a[i]);
    int cb = html_tolower((unsigned char)b[i]);
    if (ca != cb) return ca - cb;
    if (ca == 0) return 0;
  }
  return 0;
}

static int html_streq_ci(const char* a, const char* b) {
  if (!a || !b) return 0;
  while (*a && *b) {
    if (html_tolower((unsigned char)*a) != html_tolower((unsigned char)*b))
      return 0;
    a++;
    b++;
  }
  return *a == 0 && *b == 0;
}

static const char* html_skip_ws(const char* p) {
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  return p;
}

static int html_parse_px(const char* s);

static int html_parse_color(const char* s, uint32_t* out) {
  if (!s || !s[0]) return 0;
  while (*s == ' ' || *s == '\t') s++;
  size_t len = strlen(s);
  while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
  if (len == 0) return 0;
  char buf[64];
  if (len >= sizeof(buf)) len = sizeof(buf) - 1;
  memcpy(buf, s, len);
  buf[len] = 0;
  if (html_streq_ci(buf, "transparent")) return 0;
  if (html_stricmp_n(buf, "rgb(", 4) == 0 ||
      html_stricmp_n(buf, "rgba(", 5) == 0) {
    const char* rp = strchr(buf, '(');
    if (rp) {
      int rv = 0, gv = 0, bv = 0;
      rp++;
      rv = html_parse_px(rp);
      const char* c1 = strchr(rp, ',');
      if (c1) {
        gv = html_parse_px(c1 + 1);
        const char* c2 = strchr(c1 + 1, ',');
        if (c2) {
          bv = html_parse_px(c2 + 1);
          if (rv < 0) rv = 0;
          if (rv > 255) rv = 255;
          if (gv < 0) gv = 0;
          if (gv > 255) gv = 255;
          if (bv < 0) bv = 0;
          if (bv > 255) bv = 255;
          *out = ((uint32_t)rv << 16) | ((uint32_t)gv << 8) | (uint32_t)bv;
          return 1;
        }
      }
    }
  }
  if (gui_parse_color(buf, out)) return 1;
  struct {
    const char* name;
    uint32_t rgb;
  } extra[] = {
      {"navy", 0x000080u},      {"teal", 0x008080u},
      {"maroon", 0x800000u},    {"olive", 0x808000u},
      {"silver", 0xC0C0C0u},    {"gray", 0x808080u},
      {"grey", 0x808080u},      {"slate", 0x475569u},
      {"crimson", 0xDC143Cu},   {"orange", 0xEA580Cu},
      {"gold", 0xD97706u},      {"purple", 0x7C3AEDu},
      {"indigo", 0x4F46E5u},    {"cyan", 0x0891B2u},
      {"magenta", 0xC026D3u},   {"coral", 0xFF7F50u},
      {"tomato", 0xFF6347u},    {"steelblue", 0x4682B4u},
      {"whitesmoke", 0xF5F5F5u},{"lightgray", 0xD3D3D3u},
      {"lightgrey", 0xD3D3D3u}, {"lightblue", 0xDBEAFEu},
      {"lightgreen", 0xDCFCE7u},{"lightyellow", 0xFEF9C3u},
  };
  for (size_t i = 0; i < sizeof(extra) / sizeof(extra[0]); i++) {
    if (html_streq_ci(buf, extra[i].name)) {
      *out = extra[i].rgb;
      return 1;
    }
  }
  return 0;
}

static void html_style_init(HtmlStyle* st) {
  memset(st, 0, sizeof(*st));
  st->fg_rgb = 0x1E293Bu;
  st->bg_rgb = 0xFFFFFFu;
  st->font_size = 14;
  st->border_rgb = 0xCBD5E1u;
}

static HtmlStyle html_style_clone(const HtmlStyle* src) {
  HtmlStyle out = *src;
  out.href = src->href ? gui_strdup(src->href) : NULL;
  return out;
}

static HtmlStyle html_style_inherit(const HtmlStyle* src) {
  HtmlStyle out;
  html_style_init(&out);
  out.fg_rgb = src->fg_rgb;
  out.font_size = src->font_size;
  out.bold = src->bold;
  out.italic = src->italic;
  out.underline = src->underline;
  out.strike = src->strike;
  out.mono = src->mono;
  out.align = src->align;
  out.line_height_pct = src->line_height_pct;
  out.display_none = src->display_none;
  out.href = src->href ? gui_strdup(src->href) : NULL;
  return out;
}

static void html_style_free(HtmlStyle* st) {
  if (st && st->href) {
    mylang_free(st->href);
    st->href = NULL;
  }
}

static int html_parse_px(const char* s) {
  if (!s) return 0;
  s = html_skip_ws(s);
  int neg = 0;
  if (*s == '-') {
    neg = 1;
    s++;
  }
  int v = 0;
  while (*s >= '0' && *s <= '9') {
    v = v * 10 + (*s - '0');
    s++;
  }
  if (s[0] == 'p' && s[1] == 't') v = (v * 4 + 1) / 3;
  return neg ? -v : v;
}

static void html_parse_4px(const char* val, int32_t* t, int32_t* r, int32_t* b,
                           int32_t* l) {
  int32_t nums[4] = {0, 0, 0, 0};
  int count = 0;
  const char* p = val;
  while (*p && count < 4) {
    p = html_skip_ws(p);
    if (!*p) break;
    nums[count++] = html_parse_px(p);
    while (*p && *p != ' ' && *p != '\t') p++;
  }
  if (count == 1) {
    *t = *r = *b = *l = nums[0];
  } else if (count == 2) {
    *t = *b = nums[0];
    *r = *l = nums[1];
  } else if (count == 3) {
    *t = nums[0];
    *r = *l = nums[1];
    *b = nums[2];
  } else if (count >= 4) {
    *t = nums[0];
    *r = nums[1];
    *b = nums[2];
    *l = nums[3];
  }
}

static void html_parse_border(const char* val, int32_t* out_w,
                              uint32_t* out_rgb) {
  int32_t w = 1;
  const char* p = val;
  while (*p) {
    p = html_skip_ws(p);
    if (!*p) break;
    const char* tok = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    size_t tlen = (size_t)(p - tok);
    if (tlen == 0) continue;
    char buf[64];
    if (tlen >= sizeof(buf)) tlen = sizeof(buf) - 1;
    memcpy(buf, tok, tlen);
    buf[tlen] = 0;
    if (buf[0] >= '0' && buf[0] <= '9') {
      w = html_parse_px(buf);
      if (w < 0) w = 0;
    } else if (!html_streq_ci(buf, "solid") && !html_streq_ci(buf, "none")) {
      html_parse_color(buf, out_rgb);
    } else if (html_streq_ci(buf, "none")) {
      w = 0;
    }
  }
  *out_w = w;
}

static void html_apply_style_str(HtmlStyle* st, const char* css) {
  if (!st || !css || !css[0]) return;
  const char* p = css;
  while (*p) {
    const char* semi = strchr(p, ';');
    size_t seg_len = semi ? (size_t)(semi - p) : strlen(p);
    const char* colon = (const char*)memchr(p, ':', seg_len);
    if (colon) {
      size_t klen = (size_t)(colon - p);
      const char* vstart = colon + 1;
      size_t vlen = seg_len - klen - 1;
      char key[64], val[256];
      const char* ks = p;
      while (klen > 0 && (*ks == ' ' || *ks == '\t' || *ks == '\n' || *ks == '\r')) {
        ks++;
        klen--;
      }
      while (klen > 0 && (ks[klen - 1] == ' ' || ks[klen - 1] == '\t' ||
                          ks[klen - 1] == '\n' || ks[klen - 1] == '\r'))
        klen--;
      while (vlen > 0 && (*vstart == ' ' || *vstart == '\t' || *vstart == '\n' || *vstart == '\r')) {
        vstart++;
        vlen--;
      }
      while (vlen > 0 && (vstart[vlen - 1] == ' ' || vstart[vlen - 1] == '\t' ||
                          vstart[vlen - 1] == '\n' || vstart[vlen - 1] == '\r'))
        vlen--;
      if (vlen >= 10 && html_stricmp_n(vstart + vlen - 10, "!important", 10) == 0) {
        vlen -= 10;
        while (vlen > 0 && (vstart[vlen - 1] == ' ' || vstart[vlen - 1] == '\t' ||
                            vstart[vlen - 1] == '\n' || vstart[vlen - 1] == '\r'))
          vlen--;
      }
      if (klen > 0 && klen < sizeof(key) && vlen < sizeof(val)) {
        memcpy(key, ks, klen);
        key[klen] = 0;
        memcpy(val, vstart, vlen);
        val[vlen] = 0;
        if (html_streq_ci(key, "color")) {
          html_parse_color(val, &st->fg_rgb);
        } else if (html_streq_ci(key, "background-color") ||
                   html_streq_ci(key, "background")) {
          uint32_t bg = 0;
          if (html_parse_color(val, &bg)) {
            st->bg_rgb = bg;
            st->has_bg = 1;
          } else if (html_streq_ci(val, "transparent") ||
                     html_streq_ci(val, "none")) {
            st->has_bg = 0;
          }
        } else if (html_streq_ci(key, "font-size")) {
          if (html_streq_ci(val, "small")) st->font_size = 12;
          else if (html_streq_ci(val, "medium")) st->font_size = 14;
          else if (html_streq_ci(val, "large")) st->font_size = 18;
          else if (html_streq_ci(val, "x-large")) st->font_size = 22;
          else if (html_streq_ci(val, "xx-large")) st->font_size = 26;
          else {
            int fs = html_parse_px(val);
            if (fs >= 8 && fs <= 72) st->font_size = fs;
          }
        } else if (html_streq_ci(key, "font-weight")) {
          if (html_streq_ci(val, "bold") || html_streq_ci(val, "600") ||
              html_streq_ci(val, "700") || html_streq_ci(val, "800") ||
              html_streq_ci(val, "900")) {
            st->bold = 1;
          } else if (html_streq_ci(val, "normal") || html_streq_ci(val, "400")) {
            st->bold = 0;
          }
        } else if (html_streq_ci(key, "font-style")) {
          if (html_streq_ci(val, "italic") || html_streq_ci(val, "oblique"))
            st->italic = 1;
          else if (html_streq_ci(val, "normal"))
            st->italic = 0;
        } else if (html_streq_ci(key, "text-decoration")) {
          if (strstr(val, "underline")) st->underline = 1;
          if (strstr(val, "line-through")) st->strike = 1;
          if (html_streq_ci(val, "none")) {
            st->underline = 0;
            st->strike = 0;
          }
        } else if (html_streq_ci(key, "font-family")) {
          if (strstr(val, "mono") || strstr(val, "Mono") ||
              strstr(val, "Consolas") || strstr(val, "Courier")) {
            st->mono = 1;
          } else {
            st->mono = 0;
          }
        } else if (html_streq_ci(key, "text-align")) {
          if (html_streq_ci(val, "center")) st->align = HTML_ALIGN_CENTER;
          else if (html_streq_ci(val, "right")) st->align = HTML_ALIGN_RIGHT;
          else st->align = HTML_ALIGN_LEFT;
        } else if (html_streq_ci(key, "vertical-align")) {
          if (html_streq_ci(val, "middle")) st->valign = HTML_VALIGN_MIDDLE;
          else if (html_streq_ci(val, "bottom")) st->valign = HTML_VALIGN_BOTTOM;
          else st->valign = HTML_VALIGN_TOP;
        } else if (html_streq_ci(key, "line-height")) {
          if (strchr(val, '%')) {
            int pct = html_parse_px(val);
            if (pct >= 80 && pct <= 400) st->line_height_pct = pct;
          } else if (strstr(val, "px") || strstr(val, "pt")) {
            int px = html_parse_px(val);
            if (px >= 10 && px <= 96) st->line_height_pct = -px;
          } else {
            double mul = atof(val);
            if (mul >= 0.8 && mul <= 4.0)
              st->line_height_pct = (int32_t)(mul * 100.0 + 0.5);
          }
        } else if (html_streq_ci(key, "padding")) {
          html_parse_4px(val, &st->pad_t, &st->pad_r, &st->pad_b, &st->pad_l);
        } else if (html_streq_ci(key, "padding-top")) {
          st->pad_t = html_parse_px(val);
        } else if (html_streq_ci(key, "padding-right")) {
          st->pad_r = html_parse_px(val);
        } else if (html_streq_ci(key, "padding-bottom")) {
          st->pad_b = html_parse_px(val);
        } else if (html_streq_ci(key, "padding-left")) {
          st->pad_l = html_parse_px(val);
        } else if (html_streq_ci(key, "margin")) {
          html_parse_4px(val, &st->mar_t, &st->mar_r, &st->mar_b, &st->mar_l);
        } else if (html_streq_ci(key, "margin-top")) {
          st->mar_t = html_parse_px(val);
        } else if (html_streq_ci(key, "margin-right")) {
          st->mar_r = html_parse_px(val);
        } else if (html_streq_ci(key, "margin-bottom")) {
          st->mar_b = html_parse_px(val);
        } else if (html_streq_ci(key, "margin-left")) {
          st->mar_l = html_parse_px(val);
        } else if (html_streq_ci(key, "border")) {
          html_parse_border(val, &st->border_w, &st->border_rgb);
        } else if (html_streq_ci(key, "border-top")) {
          html_parse_border(val, &st->border_t_w, &st->border_rgb);
        } else if (html_streq_ci(key, "border-right")) {
          html_parse_border(val, &st->border_r_w, &st->border_rgb);
        } else if (html_streq_ci(key, "border-left")) {
          html_parse_border(val, &st->border_l_w, &st->border_rgb);
        } else if (html_streq_ci(key, "border-bottom")) {
          html_parse_border(val, &st->border_b_w, &st->border_rgb);
        } else if (html_streq_ci(key, "border-radius")) {
          int rad = html_parse_px(val);
          if (rad >= 0 && rad <= 48) st->border_radius = rad;
        } else if (html_streq_ci(key, "width")) {
          if (strchr(val, '%')) {
            st->width_pct = html_parse_px(val);
            st->width_px = 0;
          } else {
            st->width_px = html_parse_px(val);
            st->width_pct = 0;
          }
        } else if (html_streq_ci(key, "height")) {
          st->height_px = html_parse_px(val);
        } else if (html_streq_ci(key, "display")) {
          if (html_streq_ci(val, "none")) st->display_none = 1;
          else st->display_none = 0;
        }
      }
    }
    if (!semi) break;
    p = semi + 1;
  }
}

static size_t html_encode_utf8(uint32_t cp, char* out) {
  if (cp < 0x80) {
    out[0] = (char)cp;
    return 1;
  } else if (cp < 0x800) {
    out[0] = (char)(0xC0 | (cp >> 6));
    out[1] = (char)(0x80 | (cp & 0x3F));
    return 2;
  } else if (cp < 0x10000) {
    out[0] = (char)(0xE0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[2] = (char)(0x80 | (cp & 0x3F));
    return 3;
  } else if (cp <= 0x10FFFF) {
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
  }
  out[0] = '?';
  return 1;
}

static char* html_decode_text(const char* src, size_t len, int32_t preserve_ws) {
  char* out = (char*)mylang_alloc(len + 16);
  if (!out) exit(1);
  size_t oi = 0;
  int prev_ws = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char ch = (unsigned char)src[i];
    if (!preserve_ws && (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')) {
      if (!prev_ws) {
        out[oi++] = ' ';
        prev_ws = 1;
      }
      continue;
    }
    prev_ws = 0;
    if (ch == '&') {
      size_t j = i + 1;
      while (j < len && j - i <= 12 && src[j] != ';' && src[j] != '&' &&
             src[j] != '<') {
        j++;
      }
      if (j < len && src[j] == ';') {
        size_t elen = j - (i + 1);
        const char* ent = src + i + 1;
        uint32_t cp = 0;
        int matched = 1;
        if (elen == 3 && strncmp(ent, "amp", 3) == 0) cp = '&';
        else if (elen == 2 && strncmp(ent, "lt", 2) == 0) cp = '<';
        else if (elen == 2 && strncmp(ent, "gt", 2) == 0) cp = '>';
        else if (elen == 4 && strncmp(ent, "quot", 4) == 0) cp = '"';
        else if (elen == 4 && strncmp(ent, "apos", 4) == 0) cp = '\'';
        else if (elen == 4 && strncmp(ent, "nbsp", 4) == 0) cp = 0xA0;
        else if (elen == 5 && strncmp(ent, "mdash", 5) == 0) cp = 0x2014;
        else if (elen == 5 && strncmp(ent, "ndash", 5) == 0) cp = 0x2013;
        else if (elen == 4 && strncmp(ent, "bull", 4) == 0) cp = 0x2022;
        else if (elen == 4 && strncmp(ent, "copy", 4) == 0) cp = 0xA9;
        else if (elen == 5 && strncmp(ent, "trade", 5) == 0) cp = 0x2122;
        else if (elen == 6 && strncmp(ent, "hellip", 6) == 0) cp = 0x2026;
        else if (elen == 4 && strncmp(ent, "larr", 4) == 0) cp = 0x2190;
        else if (elen == 4 && strncmp(ent, "rarr", 4) == 0) cp = 0x2192;
        else if (elen >= 2 && ent[0] == '#') {
          if (ent[1] == 'x' || ent[1] == 'X') {
            for (size_t k = 2; k < elen; k++) {
              char c = ent[k];
              cp <<= 4;
              if (c >= '0' && c <= '9') cp |= (uint32_t)(c - '0');
              else if (c >= 'a' && c <= 'f') cp |= (uint32_t)(c - 'a' + 10);
              else if (c >= 'A' && c <= 'F') cp |= (uint32_t)(c - 'A' + 10);
              else { matched = 0; break; }
            }
          } else {
            for (size_t k = 1; k < elen; k++) {
              char c = ent[k];
              if (c >= '0' && c <= '9') cp = cp * 10 + (uint32_t)(c - '0');
              else { matched = 0; break; }
            }
          }
        } else {
          matched = 0;
        }
        if (matched && cp > 0) {
          oi += html_encode_utf8(cp, out + oi);
          i = j;
          continue;
        }
      }
    }
    if (ch == '\r') continue;
    out[oi++] = (char)ch;
  }
  out[oi] = 0;
  return out;
}

static void html_span_list_push(HtmlSpan** arr, int32_t* len, int32_t* cap,
                                const char* text, const HtmlStyle* st,
                                int32_t is_br) {
  if (!is_br && (!text || !text[0])) return;
  if (*len >= *cap) {
    int32_t ncap = *cap ? (*cap + (*cap >> 1) + 4) : 8;
    HtmlSpan* na =
        (HtmlSpan*)mylang_realloc(*arr, (size_t)ncap * sizeof(HtmlSpan));
    if (!na) exit(1);
    *arr = na;
    *cap = ncap;
  }
  HtmlSpan* sp = &(*arr)[(*len)++];
  sp->text = text ? gui_strdup(text) : gui_strdup("");
  sp->style = html_style_clone(st);
  sp->is_br = is_br;
}

static void html_free_spans(HtmlSpan* arr, int32_t len) {
  for (int32_t i = 0; i < len; i++) {
    mylang_free(arr[i].text);
    html_style_free(&arr[i].style);
  }
  mylang_free(arr);
}

static void html_free_layout(GuiHtmlState* hs) {
  for (int32_t i = 0; i < hs->box_len; i++) {
    (void)i;
  }
  hs->box_len = 0;
  for (int32_t i = 0; i < hs->text_len; i++) {
    mylang_free(hs->texts[i].text);
    mylang_free(hs->texts[i].href);
  }
  hs->text_len = 0;
  for (int32_t i = 0; i < hs->img_len; i++) {
#ifdef _WIN32
    if (hs->imgs[i].gp_img && g_gdip.dispose_image) {
      g_gdip.dispose_image(hs->imgs[i].gp_img);
    }
#endif
    mylang_free(hs->imgs[i].src);
    mylang_free(hs->imgs[i].alt);
  }
  hs->img_len = 0;
  for (int32_t i = 0; i < hs->link_len; i++) {
    mylang_free(hs->links[i].href);
  }
  hs->link_len = 0;
  for (int32_t i = 0; i < hs->anchor_len; i++) {
    mylang_free(hs->anchors[i].id);
  }
  hs->anchor_len = 0;
}

static void html_free_blocks(GuiHtmlState* hs) {
  for (int32_t i = 0; i < hs->block_len; i++) {
    HtmlBlock* b = &hs->blocks[i];
    html_style_free(&b->style);
    mylang_free(b->elem_id);
    mylang_free(b->list_marker);
    mylang_free(b->img_src);
    mylang_free(b->img_alt);
    html_free_spans(b->spans, b->span_len);
    for (int32_t r = 0; r < b->row_len; r++) {
      HtmlTableRow* row = &b->rows[r];
      html_style_free(&row->style);
      for (int32_t c = 0; c < row->cell_len; c++) {
        HtmlTableCell* cell = &row->cells[c];
        html_style_free(&cell->style);
        html_free_spans(cell->spans, cell->span_len);
      }
      mylang_free(row->cells);
    }
    mylang_free(b->rows);
  }
  hs->block_len = 0;
  hs->table_count = 0;
  hs->doc_link_count = 0;
  hs->css_rule_count = 0;
}

void gui_html_free(void* p) {
  GuiHtmlState* hs = (GuiHtmlState*)p;
  if (!hs) return;
#ifdef _WIN32
  if (hs->cache_dc && hs->cache_old) {
    SelectObject(hs->cache_dc, hs->cache_old);
    hs->cache_old = NULL;
  }
  if (hs->cache_bmp) {
    DeleteObject(hs->cache_bmp);
    hs->cache_bmp = NULL;
  }
  if (hs->cache_dc) {
    DeleteDC(hs->cache_dc);
    hs->cache_dc = NULL;
  }
#endif
  html_free_layout(hs);
  mylang_free(hs->boxes);
  mylang_free(hs->texts);
  mylang_free(hs->imgs);
  mylang_free(hs->links);
  mylang_free(hs->anchors);
  mylang_free(hs->hovered_href);
  mylang_free(hs->find_query);
  html_free_blocks(hs);
  mylang_free(hs->blocks);
  mylang_free(hs->raw_html);
  mylang_free(hs->last_link);
  mylang_free(hs->doc_title);
  mylang_free(hs->base_dir);
  mylang_free(hs->user_css);
  mylang_free(hs);
}

static HtmlBlock* html_push_block(GuiHtmlState* hs, HtmlBlockKind kind,
                                  const HtmlStyle* st) {
  if (hs->block_len >= hs->block_cap) {
    int32_t ncap = hs->block_cap ? (hs->block_cap + (hs->block_cap >> 1) + 4) : 16;
    HtmlBlock* nb = (HtmlBlock*)mylang_realloc(
        hs->blocks, (size_t)ncap * sizeof(HtmlBlock));
    if (!nb) exit(1);
    hs->blocks = nb;
    hs->block_cap = ncap;
  }
  HtmlBlock* b = &hs->blocks[hs->block_len++];
  memset(b, 0, sizeof(*b));
  b->kind = kind;
  b->style = html_style_clone(st);
  return b;
}

static int html_is_block_tag(const char* tag) {
  const char* bt[] = {"p", "div", "section", "article", "header", "footer",
                      "h1", "h2", "h3", "h4", "h5", "h6", "blockquote", "pre",
                      "ul", "ol", "li", "hr", "table", "tr", "td", "th",
                      "thead", "tbody", "tfoot", "body"};
  for (size_t i = 0; i < sizeof(bt) / sizeof(bt[0]); i++) {
    if (html_streq_ci(tag, bt[i])) return 1;
  }
  return 0;
}

static int html_extract_attr(const char* attrs, const char* attr_name,
                             char* out, size_t out_sz) {
  out[0] = 0;
  const char* p = attrs;
  size_t nlen = strlen(attr_name);
  while (*p) {
    p = html_skip_ws(p);
    if (!*p) break;
    const char* k = p;
    while (*p && *p != '=' && *p != ' ' && *p != '\t' && *p != '\n' &&
           *p != '\r' && *p != '>') {
      p++;
    }
    size_t klen = (size_t)(p - k);
    p = html_skip_ws(p);
    if (*p == '=') {
      p++;
      p = html_skip_ws(p);
      const char* v = p;
      size_t vlen = 0;
      if (*p == '"' || *p == '\'') {
        char q = *p++;
        v = p;
        while (*p && *p != q) p++;
        vlen = (size_t)(p - v);
        if (*p == q) p++;
      } else {
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' &&
               *p != '>') {
          p++;
        }
        vlen = (size_t)(p - v);
      }
      if (klen == nlen && html_stricmp_n(k, attr_name, nlen) == 0) {
        if (vlen >= out_sz) vlen = out_sz - 1;
        memcpy(out, v, vlen);
        out[vlen] = 0;
        return 1;
      }
    }
  }
  return 0;
}

typedef struct {
  char* tag;
  char* cls;
  char* id;
  char* anc_tag;
  char* anc_cls;
  char* anc_id;
  char* decls;
  int32_t direct_child;
  int32_t specificity;
  int32_t order;
} HtmlCssRule;

typedef struct {
  HtmlCssRule* rules;
  int32_t len;
  int32_t cap;
} HtmlStyleSheet;

static void html_css_free(HtmlStyleSheet* ss) {
  if (!ss) return;
  for (int32_t i = 0; i < ss->len; i++) {
    mylang_free(ss->rules[i].tag);
    mylang_free(ss->rules[i].cls);
    mylang_free(ss->rules[i].id);
    mylang_free(ss->rules[i].anc_tag);
    mylang_free(ss->rules[i].anc_cls);
    mylang_free(ss->rules[i].anc_id);
    mylang_free(ss->rules[i].decls);
  }
  mylang_free(ss->rules);
  ss->rules = NULL;
  ss->len = 0;
  ss->cap = 0;
}

static int html_css_parse_simple(const char* s, size_t len, char* tag,
                                 size_t tag_cap, char* cls, size_t cls_cap,
                                 char* id, size_t id_cap, int32_t* out_spec) {
  tag[0] = 0;
  cls[0] = 0;
  id[0] = 0;
  *out_spec = 0;
  while (len > 0 && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')) {
    s++;
    len--;
  }
  while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                     s[len - 1] == '\n' || s[len - 1] == '\r')) {
    len--;
  }
  if (len == 0) return 0;
  if (memchr(s, ':', len) != NULL || memchr(s, '[', len) != NULL) return 0;

  size_t i = 0;
  while (i < len) {
    if (s[i] == '.') {
      i++;
      size_t start = i;
      while (i < len && s[i] != '.' && s[i] != '#') i++;
      size_t n = i - start;
      if (n > 0) {
        size_t cur = strlen(cls);
        size_t need = cur + (cur > 0 ? 1 : 0) + n;
        if (need < cls_cap) {
          if (cur > 0) cls[cur++] = ' ';
          memcpy(cls + cur, s + start, n);
          cls[cur + n] = 0;
        }
        *out_spec += 10;
      }
    } else if (s[i] == '#') {
      i++;
      size_t start = i;
      while (i < len && s[i] != '.' && s[i] != '#') i++;
      size_t n = i - start;
      if (n > 0 && id[0] == 0) {
        if (n >= id_cap) n = id_cap - 1;
        memcpy(id, s + start, n);
        id[n] = 0;
        *out_spec += 100;
      }
    } else {
      size_t start = i;
      while (i < len && s[i] != '.' && s[i] != '#') i++;
      size_t n = i - start;
      if (n == 1 && s[start] == '*') {
        /* universal selector: tag stays empty, specificity +0 */
      } else if (n > 0 && tag[0] == 0) {
        if (n >= tag_cap) n = tag_cap - 1;
        for (size_t k = 0; k < n; k++) {
          tag[k] = (char)html_tolower((unsigned char)s[start + k]);
        }
        tag[n] = 0;
        *out_spec += 1;
      }
    }
  }
  return 1;
}

static void html_css_push_selector(HtmlStyleSheet* ss, const char* sel,
                                   size_t sel_len, const char* decls) {
  while (sel_len > 0 && (*sel == ' ' || *sel == '\t' || *sel == '\n' || *sel == '\r')) {
    sel++;
    sel_len--;
  }
  while (sel_len > 0 && (sel[sel_len - 1] == ' ' || sel[sel_len - 1] == '\t' ||
                         sel[sel_len - 1] == '\n' || sel[sel_len - 1] == '\r')) {
    sel_len--;
  }
  if (sel_len == 0 || !decls || !decls[0]) return;

  const char* parts[8];
  size_t plen[8];
  int pchild[8];
  int nparts = 0;
  int next_direct = 0;
  size_t i = 0;
  while (i < sel_len && nparts < 8) {
    while (i < sel_len && (sel[i] == ' ' || sel[i] == '\t' || sel[i] == '\n' || sel[i] == '\r')) {
      i++;
    }
    if (i >= sel_len) break;
    if (sel[i] == '>') {
      next_direct = 1;
      i++;
      continue;
    }
    if (sel[i] == '+' || sel[i] == '~') return;
    size_t start = i;
    while (i < sel_len && sel[i] != ' ' && sel[i] != '\t' && sel[i] != '\n' &&
           sel[i] != '\r' && sel[i] != '>' && sel[i] != '+' && sel[i] != '~') {
      i++;
    }
    if (i > start) {
      parts[nparts] = sel + start;
      plen[nparts] = i - start;
      pchild[nparts] = next_direct;
      nparts++;
      next_direct = 0;
    }
  }
  if (nparts == 0) return;

  char tag[32], cls[64], id[64];
  char atag[32], acls[64], aid[64];
  atag[0] = acls[0] = aid[0] = 0;
  int32_t spec = 0, aspec = 0;
  int32_t direct = 0;
  if (!html_css_parse_simple(parts[nparts - 1], plen[nparts - 1], tag,
                             sizeof(tag), cls, sizeof(cls), id, sizeof(id),
                             &spec)) {
    return;
  }
  if (nparts >= 2) {
    if (!html_css_parse_simple(parts[nparts - 2], plen[nparts - 2], atag,
                               sizeof(atag), acls, sizeof(acls), aid,
                               sizeof(aid), &aspec)) {
      return;
    }
    direct = pchild[nparts - 1];
    spec += aspec;
  }

  if (ss->len >= ss->cap) {
    int32_t ncap = ss->cap ? (ss->cap + (ss->cap >> 1) + 4) : 16;
    HtmlCssRule* nr = (HtmlCssRule*)mylang_realloc(
        ss->rules, (size_t)ncap * sizeof(HtmlCssRule));
    if (!nr) exit(1);
    ss->rules = nr;
    ss->cap = ncap;
  }
  HtmlCssRule* r = &ss->rules[ss->len];
  memset(r, 0, sizeof(*r));
  r->tag = gui_strdup(tag);
  r->cls = gui_strdup(cls);
  r->id = gui_strdup(id);
  r->anc_tag = gui_strdup(atag);
  r->anc_cls = gui_strdup(acls);
  r->anc_id = gui_strdup(aid);
  r->decls = gui_strdup(decls);
  r->direct_child = direct;
  r->specificity = spec;
  r->order = ss->len;
  ss->len++;
}

static void html_css_parse_sheet(HtmlStyleSheet* ss, const char* css,
                                 size_t css_len) {
  if (!ss || !css || css_len == 0) return;
  char* clean = (char*)mylang_alloc(css_len + 1);
  if (!clean) exit(1);
  size_t clen = 0;
  for (size_t i = 0; i < css_len;) {
    if (i + 1 < css_len && css[i] == '/' && css[i + 1] == '*') {
      i += 2;
      while (i + 1 < css_len && !(css[i] == '*' && css[i + 1] == '/')) i++;
      if (i + 1 < css_len) i += 2;
    } else {
      clean[clen++] = css[i++];
    }
  }
  clean[clen] = 0;

  const char* p = clean;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (!*p) break;
    if (*p == '@') {
      while (*p && *p != '{' && *p != ';') p++;
      if (*p == ';') {
        p++;
      } else if (*p == '{') {
        int brace = 1;
        p++;
        while (*p && brace > 0) {
          if (*p == '{') brace++;
          else if (*p == '}') brace--;
          p++;
        }
      }
      continue;
    }
    const char* lbrace = strchr(p, '{');
    if (!lbrace) break;
    const char* rbrace = strchr(lbrace + 1, '}');
    if (!rbrace) break;

    size_t dlen = (size_t)(rbrace - (lbrace + 1));
    char* decls = (char*)mylang_alloc(dlen + 1);
    if (!decls) exit(1);
    memcpy(decls, lbrace + 1, dlen);
    decls[dlen] = 0;

    const char* s = p;
    while (s < lbrace) {
      const char* comma = (const char*)memchr(s, ',', (size_t)(lbrace - s));
      const char* seg_end = comma ? comma : lbrace;
      html_css_push_selector(ss, s, (size_t)(seg_end - s), decls);
      s = comma ? (comma + 1) : lbrace;
    }
    mylang_free(decls);
    p = rbrace + 1;
  }
  mylang_free(clean);
}

static int html_class_contains(const char* cls_list, const char* target) {
  if (!target || !target[0]) return 1;
  if (!cls_list || !cls_list[0]) return 0;
  size_t tlen = strlen(target);
  const char* p = cls_list;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (!*p) break;
    const char* s = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
    if ((size_t)(p - s) == tlen && memcmp(s, target, tlen) == 0) return 1;
  }
  return 0;
}

static int html_css_match_simple(const char* r_tag, const char* r_cls,
                                 const char* r_id, const char* el_tag,
                                 const char* el_cls, const char* el_id) {
  if (r_tag && r_tag[0] && strcmp(r_tag, el_tag) != 0) return 0;
  if (r_cls && r_cls[0]) {
    const char* p = r_cls;
    while (*p) {
      while (*p == ' ' || *p == '\t') p++;
      if (!*p) break;
      const char* s = p;
      while (*p && *p != ' ' && *p != '\t') p++;
      size_t n = (size_t)(p - s);
      char tok[64];
      if (n >= sizeof(tok)) n = sizeof(tok) - 1;
      memcpy(tok, s, n);
      tok[n] = 0;
      if (!html_class_contains(el_cls, tok)) return 0;
    }
  }
  if (r_id && r_id[0] && (!el_id || strcmp(r_id, el_id) != 0)) return 0;
  return 1;
}

static void html_css_apply(const HtmlStyleSheet* ss, HtmlStyle* st,
                           const char* el_tag, const char* el_cls,
                           const char* el_id, char tags[][24],
                           char classes[][128], char ids[][64], int depth) {
  if (!ss || ss->len == 0 || !st) return;
  int32_t stack_idx[64];
  int32_t* matches = stack_idx;
  int32_t cap = 64;
  int32_t mlen = 0;

  for (int32_t i = 0; i < ss->len; i++) {
    const HtmlCssRule* r = &ss->rules[i];
    if (!html_css_match_simple(r->tag, r->cls, r->id, el_tag, el_cls, el_id))
      continue;
    int has_anc = (r->anc_tag[0] || r->anc_cls[0] || r->anc_id[0]);
    if (has_anc) {
      int matched_anc = 0;
      if (r->direct_child) {
        if (depth >= 1 &&
            html_css_match_simple(r->anc_tag, r->anc_cls, r->anc_id,
                                  tags[depth], classes[depth], ids[depth])) {
          matched_anc = 1;
        }
      } else {
        for (int d = depth; d >= 1; d--) {
          if (html_css_match_simple(r->anc_tag, r->anc_cls, r->anc_id, tags[d],
                                    classes[d], ids[d])) {
            matched_anc = 1;
            break;
          }
        }
      }
      if (!matched_anc) continue;
    }
    if (mlen >= cap) {
      int32_t ncap = cap + (cap >> 1) + 16;
      int32_t* nm = (int32_t*)mylang_alloc((size_t)ncap * sizeof(int32_t));
      if (!nm) exit(1);
      memcpy(nm, matches, (size_t)mlen * sizeof(int32_t));
      if (matches != stack_idx) mylang_free(matches);
      matches = nm;
      cap = ncap;
    }
    matches[mlen++] = i;
  }

  for (int32_t i = 1; i < mlen; i++) {
    int32_t key = matches[i];
    const HtmlCssRule* rk = &ss->rules[key];
    int32_t j = i - 1;
    while (j >= 0) {
      const HtmlCssRule* rj = &ss->rules[matches[j]];
      if (rj->specificity > rk->specificity ||
          (rj->specificity == rk->specificity && rj->order > rk->order)) {
        matches[j + 1] = matches[j];
        j--;
      } else {
        break;
      }
    }
    matches[j + 1] = key;
  }

  for (int32_t i = 0; i < mlen; i++) {
    html_apply_style_str(st, ss->rules[matches[i]].decls);
  }
  if (matches != stack_idx) mylang_free(matches);
}

static void html_parse_doc(GuiHtmlState* hs, const char* html) {
  html_free_blocks(hs);
  mylang_free(hs->doc_title);
  hs->doc_title = NULL;
  hs->bg_rgb = hs->default_bg_rgb;
  hs->dirty_layout = 1;
  if (!html || !html[0]) return;

  HtmlStyleSheet sheet;
  memset(&sheet, 0, sizeof(sheet));

  HtmlStyle stack[HTML_MAX_DEPTH];
  char tags[HTML_MAX_DEPTH][24];
  char classes[HTML_MAX_DEPTH][128];
  char ids[HTML_MAX_DEPTH][64];
  int list_ol[HTML_MAX_DEPTH];
  int list_idx[HTML_MAX_DEPTH];
  int box_open[HTML_MAX_DEPTH];
  int depth = 0;

  html_style_init(&stack[0]);
  strcpy(tags[0], "root");
  classes[0][0] = 0;
  ids[0][0] = 0;
  list_ol[0] = 0;
  list_idx[0] = 0;
  box_open[0] = 0;

  if (hs->user_css && hs->user_css[0]) {
    html_css_parse_sheet(&sheet, hs->user_css, strlen(hs->user_css));
    hs->css_rule_count = sheet.len;
    html_css_apply(&sheet, &stack[0], "body", classes[0], ids[0], tags, classes,
                   ids, 0);
    if (stack[0].has_bg) {
      hs->bg_rgb = stack[0].bg_rgb;
      stack[0].has_bg = 0;
    }
  }

  HtmlBlock* cur_blk = NULL;
  HtmlBlock* cur_tbl = NULL;
  HtmlTableRow* cur_row = NULL;
  HtmlTableCell* cur_cell = NULL;
  int32_t cur_indent = 0;
  int32_t in_pre = 0;

  const char* p = html;
  while (*p) {
    if (*p == '<') {
      if (strncmp(p, "<!--", 4) == 0) {
        const char* endc = strstr(p + 4, "-->");
        p = endc ? endc + 3 : p + strlen(p);
        continue;
      }
      if (p[1] == '!') {
        const char* endd = strchr(p, '>');
        p = endd ? endd + 1 : p + strlen(p);
        continue;
      }
      const char* gt = strchr(p, '>');
      if (!gt) break;

      const char* ts = p + 1;
      int is_close = 0;
      if (*ts == '/') {
        is_close = 1;
        ts++;
      }
      ts = html_skip_ws(ts);
      const char* tname_s = ts;
      while (ts < gt && *ts != ' ' && *ts != '\t' && *ts != '\n' &&
             *ts != '\r' && *ts != '/') {
        ts++;
      }
      size_t tlen = (size_t)(ts - tname_s);
      char tag[24];
      if (tlen >= sizeof(tag)) tlen = sizeof(tag) - 1;
      for (size_t i = 0; i < tlen; i++) {
        tag[i] = (char)html_tolower((unsigned char)tname_s[i]);
      }
      tag[tlen] = 0;

      if (!is_close && strcmp(tag, "style") == 0) {
        const char* css_start = gt + 1;
        const char* q = css_start;
        const char* css_end = NULL;
        while (*q) {
          if (*q == '<' && q[1] == '/' &&
              html_stricmp_n(q + 2, "style", 5) == 0) {
            css_end = q;
            const char* cgt = strchr(q, '>');
            p = cgt ? cgt + 1 : q + strlen(q);
            break;
          }
          q++;
        }
        if (!css_end) {
          css_end = q;
          p = q;
        }
        html_css_parse_sheet(&sheet, css_start, (size_t)(css_end - css_start));
        hs->css_rule_count = sheet.len;
        if (hs->block_len == 0) {
          HtmlStyle* bdst = &stack[depth];
          html_css_apply(&sheet, bdst, "body", classes[depth], ids[depth], tags,
                         classes, ids, depth);
          if (bdst->has_bg) {
            hs->bg_rgb = bdst->bg_rgb;
            bdst->has_bg = 0;
          }
        }
        continue;
      }

      if (!is_close && strcmp(tag, "title") == 0) {
        const char* t_start = gt + 1;
        const char* q = t_start;
        const char* t_end = NULL;
        while (*q) {
          if (*q == '<' && q[1] == '/' &&
              html_stricmp_n(q + 2, "title", 5) == 0) {
            t_end = q;
            const char* cgt = strchr(q, '>');
            p = cgt ? cgt + 1 : q + strlen(q);
            break;
          }
          q++;
        }
        if (!t_end) {
          t_end = q;
          p = q;
        }
        if (!hs->doc_title) {
          size_t tlen = (size_t)(t_end - t_start);
          hs->doc_title = html_decode_text(t_start, tlen, 0);
        }
        continue;
      }

      if (!is_close && strcmp(tag, "script") == 0) {
        const char* q = gt + 1;
        while (*q) {
          if (*q == '<' && q[1] == '/' &&
              html_stricmp_n(q + 2, tag, strlen(tag)) == 0) {
            const char* cgt = strchr(q, '>');
            p = cgt ? cgt + 1 : q + strlen(q);
            break;
          }
          q++;
        }
        if (!*q) p = q;
        continue;
      }

      if (strcmp(tag, "html") == 0 || strcmp(tag, "head") == 0 ||
          strcmp(tag, "meta") == 0 || strcmp(tag, "link") == 0) {
        p = gt + 1;
        continue;
      }

      int self_close = (gt > p + 1 && gt[-1] == '/') ||
                       strcmp(tag, "br") == 0 || strcmp(tag, "hr") == 0 ||
                       strcmp(tag, "img") == 0;

      if (is_close) {
        if (strcmp(tag, "pre") == 0 && in_pre > 0) in_pre--;
        if (strcmp(tag, "ul") == 0 || strcmp(tag, "ol") == 0) {
          if (cur_indent >= 20) cur_indent -= 20;
        }
        if (strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) {
          cur_cell = NULL;
        } else if (strcmp(tag, "tr") == 0) {
          cur_cell = NULL;
          cur_row = NULL;
        } else if (strcmp(tag, "table") == 0) {
          cur_cell = NULL;
          cur_row = NULL;
          cur_tbl = NULL;
        } else if (html_is_block_tag(tag)) {
          cur_blk = NULL;
        }
        for (int d = depth; d >= 1; d--) {
          if (strcmp(tags[d], tag) == 0) {
            for (int k = depth; k >= d; k--) {
              if (box_open[k]) {
                html_push_block(hs, HTML_BLK_BOX_END, &stack[k]);
                box_open[k] = 0;
                cur_blk = NULL;
              }
              html_style_free(&stack[k]);
            }
            depth = d - 1;
            break;
          }
        }
        p = gt + 1;
        continue;
      }

      if (strcmp(tag, "br") == 0) {
        if (cur_cell) {
          html_span_list_push(&cur_cell->spans, &cur_cell->span_len,
                              &cur_cell->span_cap, "", &stack[depth], 1);
        } else {
          if (!cur_blk) {
            cur_blk = html_push_block(hs, HTML_BLK_TEXT, &stack[depth]);
            cur_blk->indent_px = cur_indent;
          }
          html_span_list_push(&cur_blk->spans, &cur_blk->span_len,
                              &cur_blk->span_cap, "", &stack[depth], 1);
        }
        p = gt + 1;
        continue;
      }

      if (strcmp(tag, "img") == 0) {
        HtmlStyle ist = html_style_inherit(&stack[depth]);
        ist.mar_t = 6;
        ist.mar_b = 6;
        size_t alen = (size_t)(gt - ts);
        char* abuf = (char*)mylang_alloc(alen + 1);
        memcpy(abuf, ts, alen);
        abuf[alen] = 0;
        char src_val[512], alt_val[256], w_val[32], h_val[32], sval[256];
        char cls_val[128], id_val[64];
        html_extract_attr(abuf, "src", src_val, sizeof(src_val));
        html_extract_attr(abuf, "alt", alt_val, sizeof(alt_val));
        html_extract_attr(abuf, "class", cls_val, sizeof(cls_val));
        html_extract_attr(abuf, "id", id_val, sizeof(id_val));
        int32_t iw = 0, ih = 0;
        if (html_extract_attr(abuf, "width", w_val, sizeof(w_val)))
          iw = html_parse_px(w_val);
        if (html_extract_attr(abuf, "height", h_val, sizeof(h_val)))
          ih = html_parse_px(h_val);
        if (html_extract_attr(abuf, "align", w_val, sizeof(w_val))) {
          if (html_streq_ci(w_val, "center")) ist.align = HTML_ALIGN_CENTER;
          else if (html_streq_ci(w_val, "right")) ist.align = HTML_ALIGN_RIGHT;
        }
        html_css_apply(&sheet, &ist, "img", cls_val, id_val, tags, classes, ids,
                       depth);
        if (html_extract_attr(abuf, "style", sval, sizeof(sval))) {
          html_apply_style_str(&ist, sval);
        }
        mylang_free(abuf);
        if (!ist.display_none) {
          HtmlBlock* ib = html_push_block(hs, HTML_BLK_IMG, &ist);
          if (id_val[0]) ib->elem_id = gui_strdup(id_val);
          ib->indent_px = cur_indent;
          ib->img_src = gui_strdup(src_val);
          ib->img_alt = gui_strdup(alt_val);
          ib->img_w = iw > 0 ? iw : (ist.width_px > 0 ? ist.width_px : 0);
          ib->img_h = ih > 0 ? ih : (ist.height_px > 0 ? ist.height_px : 0);
        }
        html_style_free(&ist);
        cur_blk = NULL;
        p = gt + 1;
        continue;
      }

      if (strcmp(tag, "hr") == 0) {
        HtmlStyle hst = html_style_clone(&stack[depth]);
        hst.mar_t = 8;
        hst.mar_b = 8;
        hst.border_rgb = 0xCBD5E1u;
        size_t alen = (size_t)(gt - ts);
        char* abuf = (char*)mylang_alloc(alen + 1);
        memcpy(abuf, ts, alen);
        abuf[alen] = 0;
        char sval[256], cls_val[128], id_val[64];
        html_extract_attr(abuf, "class", cls_val, sizeof(cls_val));
        html_extract_attr(abuf, "id", id_val, sizeof(id_val));
        html_css_apply(&sheet, &hst, "hr", cls_val, id_val, tags, classes, ids,
                       depth);
        if (html_extract_attr(abuf, "style", sval, sizeof(sval))) {
          html_apply_style_str(&hst, sval);
        }
        mylang_free(abuf);
        if (!hst.display_none) {
          HtmlBlock* hb = html_push_block(hs, HTML_BLK_HR, &hst);
          if (id_val[0]) hb->elem_id = gui_strdup(id_val);
        }
        html_style_free(&hst);
        cur_blk = NULL;
        p = gt + 1;
        continue;
      }

      size_t alen = (size_t)(gt - ts);
      char* abuf = (char*)mylang_alloc(alen + 1);
      memcpy(abuf, ts, alen);
      abuf[alen] = 0;

      HtmlStyle next = html_style_inherit(&stack[depth]);
      char attr_val[512];
      char cls_val[128];
      char id_val[64];
      html_extract_attr(abuf, "class", cls_val, sizeof(cls_val));
      html_extract_attr(abuf, "id", id_val, sizeof(id_val));

      if (strcmp(tag, "body") == 0) {
        html_css_apply(&sheet, &next, "body", cls_val, id_val, tags, classes,
                       ids, depth);
        if (html_extract_attr(abuf, "style", attr_val, sizeof(attr_val))) {
          html_apply_style_str(&next, attr_val);
        }
        if (next.has_bg) hs->bg_rgb = next.bg_rgb;
        next.has_bg = 0;
      } else if (strcmp(tag, "h1") == 0) {
        next.font_size = 24;
        next.bold = 1;
        next.mar_t = 10;
        next.mar_b = 6;
      } else if (strcmp(tag, "h2") == 0) {
        next.font_size = 20;
        next.bold = 1;
        next.mar_t = 10;
        next.mar_b = 5;
      } else if (strcmp(tag, "h3") == 0) {
        next.font_size = 17;
        next.bold = 1;
        next.mar_t = 8;
        next.mar_b = 4;
      } else if (strcmp(tag, "h4") == 0) {
        next.font_size = 15;
        next.bold = 1;
        next.mar_t = 6;
        next.mar_b = 4;
      } else if (strcmp(tag, "h5") == 0) {
        next.font_size = 13;
        next.bold = 1;
        next.mar_t = 5;
        next.mar_b = 3;
      } else if (strcmp(tag, "h6") == 0) {
        next.font_size = 12;
        next.bold = 1;
        next.fg_rgb = 0x475569u;
        next.mar_t = 4;
        next.mar_b = 3;
      } else if (strcmp(tag, "p") == 0) {
        next.mar_t = 4;
        next.mar_b = 8;
      } else if (strcmp(tag, "blockquote") == 0) {
        next.mar_t = 6;
        next.mar_b = 8;
        next.mar_l = 8;
        next.pad_t = 6;
        next.pad_b = 6;
        next.pad_l = 12;
        next.pad_r = 8;
        next.border_l_w = 3;
        next.border_rgb = 0x3B82F6u;
        next.bg_rgb = 0xF1F5F9u;
        next.has_bg = 1;
        next.fg_rgb = 0x334155u;
      } else if (strcmp(tag, "pre") == 0) {
        next.mono = 1;
        next.font_size = 12;
        next.mar_t = 6;
        next.mar_b = 8;
        next.pad_t = 8;
        next.pad_b = 8;
        next.pad_l = 10;
        next.pad_r = 10;
        next.bg_rgb = 0xF1F5F9u;
        next.has_bg = 1;
        next.border_w = 1;
        next.border_rgb = 0xCBD5E1u;
        in_pre++;
      } else if (strcmp(tag, "b") == 0 || strcmp(tag, "strong") == 0) {
        next.bold = 1;
      } else if (strcmp(tag, "i") == 0 || strcmp(tag, "em") == 0) {
        next.italic = 1;
      } else if (strcmp(tag, "u") == 0) {
        next.underline = 1;
      } else if (strcmp(tag, "s") == 0 || strcmp(tag, "del") == 0) {
        next.strike = 1;
      } else if (strcmp(tag, "small") == 0) {
        if (next.font_size > 10) next.font_size -= 2;
      } else if (strcmp(tag, "code") == 0) {
        next.mono = 1;
        if (!in_pre) {
          next.bg_rgb = 0xE2E8F0u;
          next.has_bg = 1;
          next.fg_rgb = 0x0F172Au;
        }
      } else if (strcmp(tag, "mark") == 0) {
        next.bg_rgb = 0xFEF08Au;
        next.has_bg = 1;
        next.fg_rgb = 0x0F172Au;
      } else if (strcmp(tag, "a") == 0) {
        next.fg_rgb = 0x0067C0u;
        next.underline = 1;
        if (html_extract_attr(abuf, "href", attr_val, sizeof(attr_val))) {
          mylang_free(next.href);
          next.href = gui_strdup(attr_val);
          hs->doc_link_count++;
        }
      } else if (strcmp(tag, "font") == 0) {
        if (html_extract_attr(abuf, "color", attr_val, sizeof(attr_val))) {
          html_parse_color(attr_val, &next.fg_rgb);
        }
        if (html_extract_attr(abuf, "size", attr_val, sizeof(attr_val))) {
          int sz = html_parse_px(attr_val);
          if (sz >= 1 && sz <= 7) {
            static const int fsz[8] = {10, 11, 12, 14, 16, 20, 24, 28};
            next.font_size = fsz[sz];
          } else if (sz >= 8) {
            next.font_size = sz;
          }
        }
      } else if (strcmp(tag, "ul") == 0 || strcmp(tag, "ol") == 0) {
        cur_indent += 20;
        next.mar_t = 3;
        next.mar_b = 4;
      } else if (strcmp(tag, "li") == 0) {
        next.mar_t = 2;
        next.mar_b = 3;
      } else if (strcmp(tag, "table") == 0) {
        next.mar_t = 8;
        next.mar_b = 10;
        next.border_w = 1;
        next.border_rgb = 0xCBD5E1u;
        if (html_extract_attr(abuf, "border", attr_val, sizeof(attr_val))) {
          int bw = html_parse_px(attr_val);
          next.border_w = bw >= 0 ? bw : 1;
        }
        if (html_extract_attr(abuf, "width", attr_val, sizeof(attr_val))) {
          if (strchr(attr_val, '%')) {
            next.width_pct = html_parse_px(attr_val);
            next.width_px = 0;
          } else {
            next.width_px = html_parse_px(attr_val);
            next.width_pct = 0;
          }
        }
      } else if (strcmp(tag, "th") == 0) {
        next.bold = 1;
        next.bg_rgb = 0xF1F5F9u;
        next.has_bg = 1;
        next.pad_t = 6;
        next.pad_b = 6;
        next.pad_l = 8;
        next.pad_r = 8;
        next.align = HTML_ALIGN_LEFT;
      } else if (strcmp(tag, "td") == 0) {
        next.pad_t = 6;
        next.pad_b = 6;
        next.pad_l = 8;
        next.pad_r = 8;
        next.align = HTML_ALIGN_LEFT;
      }

      if (strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0 ||
          strcmp(tag, "p") == 0 || strcmp(tag, "div") == 0 ||
          tag[0] == 'h') {
        if (html_extract_attr(abuf, "align", attr_val, sizeof(attr_val))) {
          if (html_streq_ci(attr_val, "center")) next.align = HTML_ALIGN_CENTER;
          else if (html_streq_ci(attr_val, "right")) next.align = HTML_ALIGN_RIGHT;
          else if (html_streq_ci(attr_val, "left")) next.align = HTML_ALIGN_LEFT;
        }
      }

      if (strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) {
        if (html_extract_attr(abuf, "width", attr_val, sizeof(attr_val))) {
          if (strchr(attr_val, '%')) {
            next.width_pct = html_parse_px(attr_val);
            next.width_px = 0;
          } else {
            next.width_px = html_parse_px(attr_val);
            next.width_pct = 0;
          }
        }
      }

      if (strcmp(tag, "body") != 0) {
        html_css_apply(&sheet, &next, tag, cls_val, id_val, tags, classes, ids,
                       depth);
        if (html_extract_attr(abuf, "style", attr_val, sizeof(attr_val))) {
          html_apply_style_str(&next, attr_val);
        }
      }

      int32_t tbl_cp = -1;
      if (strcmp(tag, "table") == 0 &&
          html_extract_attr(abuf, "cellpadding", attr_val, sizeof(attr_val))) {
        tbl_cp = html_parse_px(attr_val);
        if (tbl_cp < 0) tbl_cp = 0;
      }
      int32_t cell_colspan = 1;
      int32_t cell_rowspan = 1;
      if ((strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0)) {
        if (html_extract_attr(abuf, "colspan", attr_val, sizeof(attr_val))) {
          cell_colspan = html_parse_px(attr_val);
          if (cell_colspan < 1) cell_colspan = 1;
        }
        if (html_extract_attr(abuf, "rowspan", attr_val, sizeof(attr_val))) {
          cell_rowspan = html_parse_px(attr_val);
          if (cell_rowspan < 1) cell_rowspan = 1;
        }
      }

      mylang_free(abuf);

      if (!self_close && depth + 1 < HTML_MAX_DEPTH) {
        depth++;
        stack[depth] = next;
        snprintf(tags[depth], sizeof(tags[depth]), "%s", tag);
        snprintf(classes[depth], sizeof(classes[depth]), "%s", cls_val);
        snprintf(ids[depth], sizeof(ids[depth]), "%s", id_val);
        list_ol[depth] = (strcmp(tag, "ol") == 0) ? 1 : 0;
        list_idx[depth] = 0;
        box_open[depth] = 0;
      } else {
        html_style_free(&next);
      }

      if (stack[depth].display_none) {
        p = gt + 1;
        continue;
      }

      if (strcmp(tag, "table") == 0) {
        cur_blk = NULL;
        cur_tbl = html_push_block(hs, HTML_BLK_TABLE, &stack[depth]);
        if (id_val[0]) cur_tbl->elem_id = gui_strdup(id_val);
        cur_tbl->cellpadding = tbl_cp;
        cur_row = NULL;
        cur_cell = NULL;
        hs->table_count++;
      } else if (strcmp(tag, "tr") == 0 && cur_tbl) {
        if (cur_tbl->row_len >= cur_tbl->row_cap) {
          int32_t ncap =
              cur_tbl->row_cap ? (cur_tbl->row_cap + (cur_tbl->row_cap >> 1) + 4) : 8;
          HtmlTableRow* nr = (HtmlTableRow*)mylang_realloc(
              cur_tbl->rows, (size_t)ncap * sizeof(HtmlTableRow));
          if (!nr) exit(1);
          cur_tbl->rows = nr;
          cur_tbl->row_cap = ncap;
        }
        cur_row = &cur_tbl->rows[cur_tbl->row_len++];
        memset(cur_row, 0, sizeof(*cur_row));
        cur_row->style = html_style_clone(&stack[depth]);
        cur_cell = NULL;
      } else if ((strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) && cur_tbl) {
        if (!cur_row) {
          if (cur_tbl->row_len >= cur_tbl->row_cap) {
            int32_t ncap =
                cur_tbl->row_cap ? (cur_tbl->row_cap + (cur_tbl->row_cap >> 1) + 4) : 8;
            HtmlTableRow* nr = (HtmlTableRow*)mylang_realloc(
                cur_tbl->rows, (size_t)ncap * sizeof(HtmlTableRow));
            if (!nr) exit(1);
            cur_tbl->rows = nr;
            cur_tbl->row_cap = ncap;
          }
          cur_row = &cur_tbl->rows[cur_tbl->row_len++];
          memset(cur_row, 0, sizeof(*cur_row));
          cur_row->style = html_style_clone(&cur_tbl->style);
        }
        if (cur_row->cell_len >= cur_row->cell_cap) {
          int32_t ncap = cur_row->cell_cap
                             ? (cur_row->cell_cap + (cur_row->cell_cap >> 1) + 4)
                             : 8;
          HtmlTableCell* nc = (HtmlTableCell*)mylang_realloc(
              cur_row->cells, (size_t)ncap * sizeof(HtmlTableCell));
          if (!nc) exit(1);
          cur_row->cells = nc;
          cur_row->cell_cap = ncap;
        }
        cur_cell = &cur_row->cells[cur_row->cell_len++];
        memset(cur_cell, 0, sizeof(*cur_cell));
        cur_cell->is_header = (strcmp(tag, "th") == 0) ? 1 : 0;
        cur_cell->colspan = cell_colspan;
        cur_cell->rowspan = cell_rowspan;
        cur_cell->style = html_style_clone(&stack[depth]);
        if (cur_tbl->cellpadding >= 0) {
          cur_cell->style.pad_t = cur_tbl->cellpadding;
          cur_cell->style.pad_b = cur_tbl->cellpadding;
          cur_cell->style.pad_l = cur_tbl->cellpadding + 2;
          cur_cell->style.pad_r = cur_tbl->cellpadding + 2;
        }
      } else if (strcmp(tag, "li") == 0) {
        cur_blk = html_push_block(hs, HTML_BLK_TEXT, &stack[depth]);
        if (id_val[0]) cur_blk->elem_id = gui_strdup(id_val);
        cur_blk->indent_px = cur_indent;
        int is_ol = 0;
        int num = 1;
        for (int d = depth; d >= 1; d--) {
          if (strcmp(tags[d], "ol") == 0) {
            is_ol = 1;
            list_idx[d]++;
            num = list_idx[d];
            break;
          } else if (strcmp(tags[d], "ul") == 0) {
            break;
          }
        }
        if (is_ol) {
          char mbuf[24];
          snprintf(mbuf, sizeof(mbuf), "%d.", num);
          cur_blk->list_marker = gui_strdup(mbuf);
        } else {
          cur_blk->list_marker = gui_strdup("\xE2\x80\xA2");
        }
      } else if (!self_close &&
                 (strcmp(tag, "div") == 0 || strcmp(tag, "section") == 0 ||
                  strcmp(tag, "article") == 0 ||
                  strcmp(tag, "blockquote") == 0)) {
        cur_blk = NULL;
        HtmlStyle* cst = &stack[depth];
        if (cst->has_bg || cst->border_w > 0 || cst->border_t_w > 0 ||
            cst->border_r_w > 0 || cst->border_l_w > 0 || cst->border_b_w > 0 ||
            cst->pad_t > 0 || cst->pad_b > 0 || cst->pad_l > 0 ||
            cst->pad_r > 0 || cst->mar_t > 0 || cst->mar_b > 0 || id_val[0]) {
          HtmlBlock* bbeg = html_push_block(hs, HTML_BLK_BOX_BEGIN, cst);
          if (id_val[0]) bbeg->elem_id = gui_strdup(id_val);
          box_open[depth] = 1;
        }
      } else if (html_is_block_tag(tag) && strcmp(tag, "body") != 0 &&
                 strcmp(tag, "ul") != 0 && strcmp(tag, "ol") != 0 &&
                 strcmp(tag, "thead") != 0 && strcmp(tag, "tbody") != 0 &&
                 strcmp(tag, "tfoot") != 0) {
        cur_blk = html_push_block(hs, HTML_BLK_TEXT, &stack[depth]);
        if (id_val[0]) cur_blk->elem_id = gui_strdup(id_val);
        cur_blk->indent_px = cur_indent;
        cur_blk->is_pre = (strcmp(tag, "pre") == 0) ? 1 : 0;
      }

      p = gt + 1;
      continue;
    }

    const char* next_lt = strchr(p, '<');
    size_t tlen = next_lt ? (size_t)(next_lt - p) : strlen(p);
    if (stack[depth].display_none) {
      p += tlen;
      continue;
    }
    char* decoded = html_decode_text(p, tlen, in_pre > 0);
    int only_ws = 1;
    for (size_t i = 0; decoded[i]; i++) {
      if (decoded[i] != ' ' && decoded[i] != '\t' && decoded[i] != '\n') {
        only_ws = 0;
        break;
      }
    }
    if (cur_cell) {
      if (!only_ws || cur_cell->span_len > 0) {
        html_span_list_push(&cur_cell->spans, &cur_cell->span_len,
                            &cur_cell->span_cap, decoded, &stack[depth], 0);
      }
    } else if (!only_ws || (cur_blk && cur_blk->span_len > 0) || in_pre > 0) {
      if (!cur_blk) {
        cur_blk = html_push_block(hs, HTML_BLK_TEXT, &stack[depth]);
        cur_blk->indent_px = cur_indent;
        cur_blk->is_pre = (in_pre > 0) ? 1 : 0;
      }
      html_span_list_push(&cur_blk->spans, &cur_blk->span_len,
                          &cur_blk->span_cap, decoded, &stack[depth], 0);
    }
    mylang_free(decoded);
    p += tlen;
  }

  for (int d = depth; d >= 0; d--) {
    html_style_free(&stack[d]);
  }
  html_css_free(&sheet);

  if (hs->zoom_pct > 0 && hs->zoom_pct != 100) {
    int32_t z = hs->zoom_pct;
    for (int32_t i = 0; i < hs->block_len; i++) {
      HtmlBlock* b = &hs->blocks[i];
      int32_t bfs = (b->style.font_size * z + 50) / 100;
      b->style.font_size = bfs < 8 ? 8 : bfs;
      for (int32_t j = 0; j < b->span_len; j++) {
        int32_t sfs = (b->spans[j].style.font_size * z + 50) / 100;
        b->spans[j].style.font_size = sfs < 8 ? 8 : sfs;
      }
      for (int32_t r = 0; r < b->row_len; r++) {
        HtmlTableRow* row = &b->rows[r];
        for (int32_t c = 0; c < row->cell_len; c++) {
          HtmlTableCell* cell = &row->cells[c];
          for (int32_t j = 0; j < cell->span_len; j++) {
            int32_t cfs = (cell->spans[j].style.font_size * z + 50) / 100;
            cell->spans[j].style.font_size = cfs < 8 ? 8 : cfs;
          }
        }
      }
    }
  }
}

typedef struct {
  int32_t font_size;
  int32_t bold;
  int32_t italic;
  int32_t underline;
  int32_t strike;
  int32_t mono;
#ifdef _WIN32
  HFONT hfont;
#endif
} HtmlFontEntry;

typedef struct {
  HtmlFontEntry entries[32];
  int32_t count;
  int32_t dpi;
} HtmlFontCache;

static void html_font_cache_clear(HtmlFontCache* fc) {
#ifdef _WIN32
  for (int32_t i = 0; i < fc->count; i++) {
    if (fc->entries[i].hfont) DeleteObject(fc->entries[i].hfont);
  }
#endif
  fc->count = 0;
}

#ifdef _WIN32
static HFONT html_get_font(HtmlFontCache* fc, MylangGuiWindow* win, int32_t fs,
                           int32_t bold, int32_t italic, int32_t underline,
                           int32_t strike, int32_t mono) {
  for (int32_t i = 0; i < fc->count; i++) {
    HtmlFontEntry* e = &fc->entries[i];
    if (e->font_size == fs && e->bold == bold && e->italic == italic &&
        e->underline == underline && e->strike == strike && e->mono == mono) {
      return e->hfont;
    }
  }
  int32_t px = win ? gui_scale(win, fs) : fs;
  if (px < 8) px = 8;
  HFONT hf = CreateFontW(
      -px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, italic ? TRUE : FALSE,
      underline ? TRUE : FALSE, strike ? TRUE : FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
      mono ? FIXED_PITCH | FF_MODERN : DEFAULT_PITCH | FF_DONTCARE,
      mono ? L"Consolas" : L"Segoe UI");
  if (fc->count < 32) {
    HtmlFontEntry* e = &fc->entries[fc->count++];
    e->font_size = fs;
    e->bold = bold;
    e->italic = italic;
    e->underline = underline;
    e->strike = strike;
    e->mono = mono;
    e->hfont = hf;
  }
  return hf;
}
#endif

static void html_measure_text(void* hdc_ptr, HtmlFontCache* fc,
                              MylangGuiWindow* win, const char* text,
                              int32_t len, int32_t fs, int32_t bold,
                              int32_t italic, int32_t underline, int32_t strike,
                              int32_t mono, int32_t* out_w, int32_t* out_h) {
  if (len <= 0 || !text) {
    *out_w = 0;
    *out_h = (fs * 14 + 9) / 10;
    return;
  }
#ifdef _WIN32
  HDC hdc = (HDC)hdc_ptr;
  if (hdc && win) {
    char* tmp = (char*)mylang_alloc((size_t)len + 1);
    memcpy(tmp, text, (size_t)len);
    tmp[len] = 0;
    wchar_t* wbuf = gui_utf8_to_wide(tmp);
    mylang_free(tmp);
    HFONT hf = html_get_font(fc, win, fs, bold, italic, underline, strike, mono);
    HGDIOBJ old = SelectObject(hdc, hf);
    SIZE sz = {0, 0};
    int wlen = (int)wcslen(wbuf);
    if (wlen > 0) GetTextExtentPoint32W(hdc, wbuf, wlen, &sz);
    SelectObject(hdc, old);
    mylang_free(wbuf);
    int32_t dpi = (win->dpi >= 48) ? win->dpi : 96;
    int32_t lw = ((int32_t)sz.cx * 96 + dpi - 1) / dpi;
    int32_t lh = ((int32_t)sz.cy * 96 + dpi - 1) / dpi;
    if (lh < fs) lh = (fs * 13 + 9) / 10;
    *out_w = lw;
    *out_h = lh;
    return;
  }
#else
  (void)hdc_ptr;
  (void)fc;
  (void)win;
  (void)italic;
  (void)underline;
  (void)strike;
#endif
  int32_t chars = 0;
  for (int32_t i = 0; i < len; i++) {
    if (((unsigned char)text[i] & 0xC0u) != 0x80u) chars++;
  }
  double factor = mono ? 0.60 : (bold ? 0.56 : 0.52);
  *out_w = (int32_t)(chars * fs * factor + 0.5);
  *out_h = (fs * 14 + 9) / 10;
}

static void html_push_box(GuiHtmlState* hs, const HtmlDrawBox* box) {
  if (hs->box_len >= hs->box_cap) {
    int32_t ncap = hs->box_cap ? (hs->box_cap + (hs->box_cap >> 1) + 8) : 32;
    HtmlDrawBox* nb = (HtmlDrawBox*)mylang_realloc(
        hs->boxes, (size_t)ncap * sizeof(HtmlDrawBox));
    if (!nb) exit(1);
    hs->boxes = nb;
    hs->box_cap = ncap;
  }
  hs->boxes[hs->box_len++] = *box;
}

static void html_push_draw_text(GuiHtmlState* hs, const HtmlDrawText* dt) {
  if (hs->text_len >= hs->text_cap) {
    int32_t ncap = hs->text_cap ? (hs->text_cap + (hs->text_cap >> 1) + 8) : 64;
    HtmlDrawText* nt = (HtmlDrawText*)mylang_realloc(
        hs->texts, (size_t)ncap * sizeof(HtmlDrawText));
    if (!nt) exit(1);
    hs->texts = nt;
    hs->text_cap = ncap;
  }
  hs->texts[hs->text_len++] = *dt;
}

static void html_push_draw_img(GuiHtmlState* hs, const HtmlDrawImg* im) {
  if (hs->img_len >= hs->img_cap) {
    int32_t ncap = hs->img_cap ? (hs->img_cap + (hs->img_cap >> 1) + 4) : 8;
    HtmlDrawImg* ni = (HtmlDrawImg*)mylang_realloc(
        hs->imgs, (size_t)ncap * sizeof(HtmlDrawImg));
    if (!ni) exit(1);
    hs->imgs = ni;
    hs->img_cap = ncap;
  }
  hs->imgs[hs->img_len++] = *im;
}

static void html_push_link_hit(GuiHtmlState* hs, int32_t x, int32_t y,
                               int32_t w, int32_t h, const char* href) {
  if (!href || !href[0]) return;
  if (hs->link_len >= hs->link_cap) {
    int32_t ncap = hs->link_cap ? (hs->link_cap + (hs->link_cap >> 1) + 4) : 16;
    HtmlLinkHit* nl = (HtmlLinkHit*)mylang_realloc(
        hs->links, (size_t)ncap * sizeof(HtmlLinkHit));
    if (!nl) exit(1);
    hs->links = nl;
    hs->link_cap = ncap;
  }
  HtmlLinkHit* lh = &hs->links[hs->link_len++];
  lh->x = x;
  lh->y = y;
  lh->w = w;
  lh->h = h;
  lh->href = gui_strdup(href);
}

static void html_push_anchor(GuiHtmlState* hs, const char* id, int32_t y) {
  if (!id || !id[0]) return;
  if (hs->anchor_len >= hs->anchor_cap) {
    int32_t ncap = hs->anchor_cap ? (hs->anchor_cap + (hs->anchor_cap >> 1) + 4) : 8;
    HtmlAnchor* na = (HtmlAnchor*)mylang_realloc(
        hs->anchors, (size_t)ncap * sizeof(HtmlAnchor));
    if (!na) exit(1);
    hs->anchors = na;
    hs->anchor_cap = ncap;
  }
  hs->anchors[hs->anchor_len].id = gui_strdup(id);
  hs->anchors[hs->anchor_len].y = y;
  hs->anchor_len++;
}

static int html_strcasestr(const char* hay, const char* needle) {
  if (!hay || !needle || !needle[0]) return 0;
  size_t nlen = strlen(needle);
  for (const char* p = hay; *p; p++) {
    if (html_stricmp_n(p, needle, nlen) == 0) return 1;
  }
  return 0;
}

typedef struct {
  int32_t x_off;
  int32_t y_off;
  int32_t w;
  int32_t h;
  char* text;
  HtmlStyle style;
} HtmlLineSeg;

static void html_flush_line(GuiHtmlState* hs, HtmlLineSeg* line,
                            int32_t* line_len, int32_t* cur_x, int32_t* cur_y,
                            int32_t* line_h, int32_t x0, int32_t max_w,
                            int32_t align, int32_t emit) {
  if (*line_len == 0) return;
  int32_t dx = 0;
  if (align == HTML_ALIGN_CENTER && *cur_x < max_w) dx = (max_w - *cur_x) / 2;
  else if (align == HTML_ALIGN_RIGHT && *cur_x < max_w) dx = max_w - *cur_x;
  int32_t base_lh = *line_h > 0 ? *line_h : 18;
  int32_t eff_lh = base_lh;
  for (int32_t i = 0; i < *line_len; i++) {
    int32_t lhp = line[i].style.line_height_pct;
    if (lhp > 0) {
      int32_t cand = (base_lh * lhp + 50) / 100;
      if (cand > eff_lh) eff_lh = cand;
    } else if (lhp < 0) {
      int32_t cand = -lhp;
      if (cand > eff_lh) eff_lh = cand;
    }
  }
  if (emit) {
    for (int32_t i = 0; i < *line_len; i++) {
      HtmlLineSeg* seg = &line[i];
      HtmlDrawText dt;
      memset(&dt, 0, sizeof(dt));
      dt.x = x0 + dx + seg->x_off;
      dt.y = *cur_y + (eff_lh - seg->h) / 2;
      dt.w = seg->w;
      dt.h = seg->h;
      dt.text = seg->text;
      dt.href = (seg->style.href && seg->style.href[0])
                    ? gui_strdup(seg->style.href)
                    : NULL;
      dt.fg_rgb = seg->style.fg_rgb;
      dt.bg_rgb = seg->style.bg_rgb;
      dt.has_bg = seg->style.has_bg;
      dt.font_size = seg->style.font_size;
      dt.bold = seg->style.bold;
      dt.italic = seg->style.italic;
      dt.underline = seg->style.underline;
      dt.strike = seg->style.strike;
      dt.mono = seg->style.mono;
      html_push_draw_text(hs, &dt);
      if (seg->style.href && seg->style.href[0]) {
        html_push_link_hit(hs, dt.x, dt.y, dt.w, dt.h, seg->style.href);
      }
      html_style_free(&seg->style);
    }
  } else {
    for (int32_t i = 0; i < *line_len; i++) {
      mylang_free(line[i].text);
      html_style_free(&line[i].style);
    }
  }
  *cur_y += eff_lh + (eff_lh > base_lh ? 0 : 3);
  *line_len = 0;
  *cur_x = 0;
  *line_h = 0;
}

static int32_t html_layout_spans(GuiHtmlState* hs, void* hdc, HtmlFontCache* fc,
                                 MylangGuiWindow* win, const HtmlSpan* spans,
                                 int32_t span_len, int32_t x0, int32_t y0,
                                 int32_t max_w, int32_t align, int32_t is_pre,
                                 int32_t emit) {
  if (max_w < 24) max_w = 24;
  HtmlLineSeg* line = NULL;
  int32_t line_len = 0, line_cap = 0;
  int32_t cur_x = 0;
  int32_t cur_y = y0;
  int32_t line_h = 0;

  for (int32_t si = 0; si < span_len; si++) {
    const HtmlSpan* sp = &spans[si];
    if (sp->is_br) {
      if (line_len == 0) {
        int32_t bw = 0, bh = 0;
        html_measure_text(hdc, fc, win, " ", 1, sp->style.font_size, 0, 0, 0, 0,
                          sp->style.mono, &bw, &bh);
        cur_y += bh + 3;
      } else {
        html_flush_line(hs, line, &line_len, &cur_x, &cur_y, &line_h, x0,
                        max_w, align, emit);
      }
      continue;
    }
    const char* txt = sp->text ? sp->text : "";
    if (is_pre) {
      const char* lp = txt;
      while (*lp) {
        const char* nl = strchr(lp, '\n');
        int32_t plen = nl ? (int32_t)(nl - lp) : (int32_t)strlen(lp);
        int32_t tw = 0, th = 0;
        html_measure_text(hdc, fc, win, lp, plen, sp->style.font_size,
                          sp->style.bold, sp->style.italic, sp->style.underline,
                          sp->style.strike, sp->style.mono, &tw, &th);
        if (emit && plen > 0) {
          HtmlDrawText dt;
          memset(&dt, 0, sizeof(dt));
          dt.x = x0 + cur_x;
          dt.y = cur_y;
          dt.w = tw;
          dt.h = th;
          dt.text = (char*)mylang_alloc((size_t)plen + 1);
          memcpy(dt.text, lp, (size_t)plen);
          dt.text[plen] = 0;
          dt.fg_rgb = sp->style.fg_rgb;
          dt.bg_rgb = 0;
          dt.has_bg = 0;
          dt.font_size = sp->style.font_size;
          dt.bold = sp->style.bold;
          dt.italic = sp->style.italic;
          dt.underline = sp->style.underline;
          dt.strike = sp->style.strike;
          dt.mono = sp->style.mono;
          html_push_draw_text(hs, &dt);
        }
        if (nl) {
          cur_y += th + 2;
          cur_x = 0;
          lp = nl + 1;
        } else {
          cur_x += tw;
          break;
        }
      }
      continue;
    }

    const char* tp = txt;
    while (*tp) {
      if (line_len == 0 && *tp == ' ') {
        tp++;
        continue;
      }
      const char* ws = tp;
      while (*tp && *tp != ' ') tp++;
      while (*tp == ' ') tp++;
      int32_t tok_len = (int32_t)(tp - ws);
      if (tok_len <= 0) continue;

      int32_t tw = 0, th = 0;
      html_measure_text(hdc, fc, win, ws, tok_len, sp->style.font_size,
                        sp->style.bold, sp->style.italic, sp->style.underline,
                        sp->style.strike, sp->style.mono, &tw, &th);
      if (line_len > 0 && cur_x + tw > max_w) {
        html_flush_line(hs, line, &line_len, &cur_x, &cur_y, &line_h, x0,
                        max_w, align, emit);
        while (tok_len > 0 && *ws == ' ') {
          ws++;
          tok_len--;
        }
        if (tok_len <= 0) continue;
        html_measure_text(hdc, fc, win, ws, tok_len, sp->style.font_size,
                          sp->style.bold, sp->style.italic, sp->style.underline,
                          sp->style.strike, sp->style.mono, &tw, &th);
      }
      if (line_len == 0 && tw > max_w && tok_len > 1) {
        int32_t lo = 1;
        int32_t hi = tok_len - 1;
        int32_t best = 1;
        int32_t best_w = tw;
        int32_t best_h = th;
        while (lo <= hi) {
          int32_t mid = lo + (hi - lo) / 2;
          while (mid > lo && (((unsigned char)ws[mid] & 0xC0u) == 0x80u)) mid--;
          if (mid == lo && (((unsigned char)ws[mid] & 0xC0u) == 0x80u)) {
            while (mid < hi && (((unsigned char)ws[mid] & 0xC0u) == 0x80u))
              mid++;
          }
          int32_t fw = 0, fh = 0;
          html_measure_text(hdc, fc, win, ws, mid, sp->style.font_size,
                            sp->style.bold, sp->style.italic,
                            sp->style.underline, sp->style.strike,
                            sp->style.mono, &fw, &fh);
          if (fw <= max_w) {
            best = mid;
            best_w = fw;
            best_h = fh;
            lo = mid + 1;
            while (lo <= hi && (((unsigned char)ws[lo] & 0xC0u) == 0x80u)) lo++;
          } else {
            hi = mid - 1;
            while (hi >= lo && (((unsigned char)ws[hi] & 0xC0u) == 0x80u)) hi--;
          }
        }
        if (best == 1) {
          while (best < tok_len && (((unsigned char)ws[best] & 0xC0u) == 0x80u))
            best++;
          html_measure_text(hdc, fc, win, ws, best, sp->style.font_size,
                            sp->style.bold, sp->style.italic,
                            sp->style.underline, sp->style.strike,
                            sp->style.mono, &best_w, &best_h);
        }
        if (best < tok_len) {
          tw = best_w;
          th = best_h;
          tp = ws + best;
          tok_len = best;
        }
      }
      if (line_len >= line_cap) {
        int32_t ncap = line_cap ? (line_cap + (line_cap >> 1) + 4) : 16;
        HtmlLineSeg* nl = (HtmlLineSeg*)mylang_realloc(
            line, (size_t)ncap * sizeof(HtmlLineSeg));
        if (!nl) exit(1);
        line = nl;
        line_cap = ncap;
      }
      HtmlLineSeg* seg = &line[line_len++];
      seg->x_off = cur_x;
      seg->y_off = 0;
      seg->w = tw;
      seg->h = th;
      seg->text = (char*)mylang_alloc((size_t)tok_len + 1);
      memcpy(seg->text, ws, (size_t)tok_len);
      seg->text[tok_len] = 0;
      seg->style = html_style_clone(&sp->style);
      cur_x += tw;
      if (th > line_h) line_h = th;
    }
  }
  if (line_len > 0) {
    html_flush_line(hs, line, &line_len, &cur_x, &cur_y, &line_h, x0, max_w,
                    align, emit);
  }
  if (is_pre && cur_x > 0) cur_y += 18;
  mylang_free(line);
  return cur_y - y0;
}

static void html_span_intrinsic_widths(void* hdc, HtmlFontCache* fc,
                                       MylangGuiWindow* win,
                                       const HtmlSpan* spans, int32_t span_len,
                                       int32_t* out_min, int32_t* out_pref) {
  int32_t min_w = 16;
  int32_t cur_line = 0;
  int32_t pref_w = 16;
  for (int32_t si = 0; si < span_len; si++) {
    const HtmlSpan* sp = &spans[si];
    if (sp->is_br) {
      if (cur_line > pref_w) pref_w = cur_line;
      cur_line = 0;
      continue;
    }
    const char* p = sp->text ? sp->text : "";
    while (*p) {
      while (*p == ' ') p++;
      if (!*p) break;
      const char* w = p;
      while (*p && *p != ' ' && *p != '\n') p++;
      int32_t ww = 0, wh = 0;
      html_measure_text(hdc, fc, win, w, (int32_t)(p - w), sp->style.font_size,
                        sp->style.bold, sp->style.italic, sp->style.underline,
                        sp->style.strike, sp->style.mono, &ww, &wh);
      if (ww > min_w) min_w = ww;
      cur_line += ww + 6;
      if (*p == '\n') {
        if (cur_line > pref_w) pref_w = cur_line;
        cur_line = 0;
        p++;
      }
    }
  }
  if (cur_line > pref_w) pref_w = cur_line;
  *out_min = min_w;
  *out_pref = pref_w;
}

static void gui_html_layout(GuiHtmlState* hs, void* hdc, MylangGuiWindow* win,
                            int32_t view_w) {
  html_free_layout(hs);
  if (view_w < 120) view_w = 120;
  hs->layout_w = view_w;
  hs->dirty_layout = 0;

  HtmlFontCache fc;
  memset(&fc, 0, sizeof(fc));

  int32_t pad_outer = 14;
  int32_t avail_w = view_w - pad_outer * 2;
  if (avail_w < 60) avail_w = 60;
  int32_t y = 12;

  struct {
    int32_t box_idx;
    int32_t prev_pad_outer;
    int32_t prev_avail_w;
    int32_t pad_b;
    int32_t mar_b;
  } box_stack[32];
  int32_t box_depth = 0;

  for (int32_t bi = 0; bi < hs->block_len; bi++) {
    HtmlBlock* b = &hs->blocks[bi];
    if (b->elem_id && b->elem_id[0]) {
      html_push_anchor(hs, b->elem_id, y + b->style.mar_t);
    }
    if (b->kind == HTML_BLK_BOX_BEGIN) {
      y += b->style.mar_t;
      int32_t bx = pad_outer + b->indent_px + b->style.mar_l;
      int32_t bw = avail_w - b->indent_px - b->style.mar_l - b->style.mar_r;
      if (bw < 40) bw = 40;
      HtmlDrawBox box;
      memset(&box, 0, sizeof(box));
      box.x = bx;
      box.y = y;
      box.w = bw;
      box.h = 0;
      box.bg_rgb = b->style.bg_rgb;
      box.has_bg = b->style.has_bg;
      box.border_rgb = b->style.border_rgb;
      box.border_w = b->style.border_w;
      box.border_t_w = b->style.border_t_w;
      box.border_r_w = b->style.border_r_w;
      box.border_l_w = b->style.border_l_w;
      box.border_b_w = b->style.border_b_w;
      box.border_radius = b->style.border_radius;
      int32_t bidx = hs->box_len;
      html_push_box(hs, &box);
      if (box_depth < 32) {
        box_stack[box_depth].box_idx = bidx;
        box_stack[box_depth].prev_pad_outer = pad_outer;
        box_stack[box_depth].prev_avail_w = avail_w;
        box_stack[box_depth].pad_b = b->style.pad_b;
        box_stack[box_depth].mar_b = b->style.mar_b;
        box_depth++;
      }
      pad_outer = bx + b->style.pad_l;
      avail_w = bw - b->style.pad_l - b->style.pad_r;
      if (avail_w < 40) avail_w = 40;
      y += b->style.pad_t;
      continue;
    }
    if (b->kind == HTML_BLK_BOX_END) {
      if (box_depth > 0) {
        box_depth--;
        y += box_stack[box_depth].pad_b;
        int32_t bidx = box_stack[box_depth].box_idx;
        if (bidx >= 0 && bidx < hs->box_len) {
          int32_t bh = y - hs->boxes[bidx].y;
          hs->boxes[bidx].h = bh > 0 ? bh : 1;
        }
        pad_outer = box_stack[box_depth].prev_pad_outer;
        avail_w = box_stack[box_depth].prev_avail_w;
        y += box_stack[box_depth].mar_b;
      }
      continue;
    }
    y += b->style.mar_t;

    if (b->kind == HTML_BLK_HR) {
      HtmlDrawBox box;
      memset(&box, 0, sizeof(box));
      box.x = pad_outer + b->indent_px;
      box.y = y;
      box.w = avail_w - b->indent_px;
      box.h = 1;
      box.bg_rgb = b->style.border_rgb;
      box.has_bg = 1;
      html_push_box(hs, &box);
      y += 1 + b->style.mar_b;
      continue;
    }

    if (b->kind == HTML_BLK_IMG) {
      int32_t iw = b->img_w;
      int32_t ih = b->img_h;
      void* gp_img = NULL;
      uint32_t nat_w = 0, nat_h = 0;
#ifdef _WIN32
      if (b->img_src && b->img_src[0] && gui_gdip_ensure() &&
          g_gdip.load_image && g_gdip.get_width && g_gdip.get_height) {
        const char* load_src = b->img_src;
        char* resolved_img = NULL;
        int is_abs = (load_src[0] == '/' || load_src[0] == '\\' ||
                      (load_src[0] && load_src[1] == ':'));
        if (!is_abs && hs->base_dir && hs->base_dir[0]) {
          size_t bl = strlen(hs->base_dir);
          size_t sl = strlen(load_src);
          resolved_img = (char*)mylang_alloc(bl + sl + 2);
          memcpy(resolved_img, hs->base_dir, bl);
          if (bl > 0 && resolved_img[bl - 1] != '/' &&
              resolved_img[bl - 1] != '\\') {
            resolved_img[bl++] = '/';
          }
          memcpy(resolved_img + bl, load_src, sl + 1);
          load_src = resolved_img;
        }
        wchar_t* wpath = gui_utf8_to_wide(load_src);
        if (wpath && g_gdip.load_image(wpath, &gp_img) == 0 && gp_img) {
          g_gdip.get_width(gp_img, &nat_w);
          g_gdip.get_height(gp_img, &nat_h);
        } else {
          gp_img = NULL;
        }
        mylang_free(wpath);
        mylang_free(resolved_img);
      }
#endif
      if (iw <= 0 && ih <= 0) {
        iw = (nat_w > 0) ? (int32_t)nat_w : 240;
        ih = (nat_h > 0) ? (int32_t)nat_h : 120;
      } else if (iw > 0 && ih <= 0) {
        ih = (nat_w > 0 && nat_h > 0) ? (int32_t)((int64_t)iw * nat_h / nat_w)
                                      : (iw * 2 / 3);
      } else if (ih > 0 && iw <= 0) {
        iw = (nat_w > 0 && nat_h > 0) ? (int32_t)((int64_t)ih * nat_w / nat_h)
                                      : (ih * 3 / 2);
      }
      int32_t max_iw = avail_w - b->indent_px - b->style.mar_l - b->style.mar_r;
      if (max_iw < 40) max_iw = 40;
      if (iw > max_iw && iw > 0) {
        ih = (int32_t)((int64_t)ih * max_iw / iw);
        iw = max_iw;
      }
      if (iw < 16) iw = 16;
      if (ih < 16) ih = 16;
      int32_t ix = pad_outer + b->indent_px + b->style.mar_l;
      if (b->style.align == HTML_ALIGN_CENTER && iw < max_iw)
        ix += (max_iw - iw) / 2;
      else if (b->style.align == HTML_ALIGN_RIGHT && iw < max_iw)
        ix += max_iw - iw;
      HtmlDrawImg im;
      memset(&im, 0, sizeof(im));
      im.x = ix;
      im.y = y;
      im.w = iw;
      im.h = ih;
      im.src = gui_strdup(b->img_src ? b->img_src : "");
      im.alt = gui_strdup(b->img_alt ? b->img_alt : "");
      im.border_rgb = b->style.border_rgb;
      im.border_w = b->style.border_w;
      im.gp_img = gp_img;
      html_push_draw_img(hs, &im);
      y += ih + b->style.mar_b;
      continue;
    }

    if (b->kind == HTML_BLK_TABLE) {
      int32_t ncols = 0;
      int32_t span_cap_est = 64;
      int32_t* span_est =
          (int32_t*)mylang_calloc((size_t)span_cap_est, sizeof(int32_t));
      for (int32_t r = 0; r < b->row_len; r++) {
        int32_t col_c = 0;
        for (int32_t ci = 0; ci < b->rows[r].cell_len; ci++) {
          while (col_c < span_cap_est && span_est[col_c] > 0) col_c++;
          HtmlTableCell* cell = &b->rows[r].cells[ci];
          int32_t cs = cell->colspan > 0 ? cell->colspan : 1;
          int32_t rs = cell->rowspan > 0 ? cell->rowspan : 1;
          if (col_c + cs > span_cap_est) {
            int32_t nsc = col_c + cs + 16;
            span_est = (int32_t*)mylang_realloc(span_est,
                                                (size_t)nsc * sizeof(int32_t));
            for (int32_t k = span_cap_est; k < nsc; k++) span_est[k] = 0;
            span_cap_est = nsc;
          }
          for (int32_t k = 0; k < cs; k++) span_est[col_c + k] = rs;
          col_c += cs;
        }
        for (int32_t k = 0; k < span_cap_est; k++) {
          if (span_est[k] == 0) continue;
          if (k + 1 > ncols) ncols = k + 1;
          span_est[k]--;
        }
        if (col_c > ncols) ncols = col_c;
      }
      mylang_free(span_est);

      if (ncols > 0) {
        int32_t tbl_x = pad_outer + b->indent_px + b->style.mar_l;
        int32_t tbl_max_w = avail_w - b->indent_px - b->style.mar_l - b->style.mar_r;
        if (b->style.width_px > 0 && b->style.width_px < tbl_max_w)
          tbl_max_w = b->style.width_px;
        else if (b->style.width_pct > 0 && b->style.width_pct <= 100)
          tbl_max_w = (tbl_max_w * b->style.width_pct) / 100;
        if (tbl_max_w < 60) tbl_max_w = 60;

        int32_t* col_min = (int32_t*)mylang_calloc((size_t)ncols, sizeof(int32_t));
        int32_t* col_pref = (int32_t*)mylang_calloc((size_t)ncols, sizeof(int32_t));
        int32_t* col_w = (int32_t*)mylang_calloc((size_t)ncols, sizeof(int32_t));
        int32_t* span_rem = (int32_t*)mylang_calloc((size_t)ncols, sizeof(int32_t));

        for (int32_t c = 0; c < ncols; c++) {
          col_min[c] = 28;
          col_pref[c] = 48;
        }
        for (int32_t r = 0; r < b->row_len; r++) {
          int32_t col_cursor = 0;
          for (int32_t ci = 0; ci < b->rows[r].cell_len; ci++) {
            while (col_cursor < ncols && span_rem[col_cursor] > 0) col_cursor++;
            HtmlTableCell* cell = &b->rows[r].cells[ci];
            int32_t cs = cell->colspan > 0 ? cell->colspan : 1;
            int32_t rs = cell->rowspan > 0 ? cell->rowspan : 1;
            int32_t mn = 0, pf = 0;
            html_span_intrinsic_widths(hdc, &fc, win, cell->spans,
                                       cell->span_len, &mn, &pf);
            int32_t pad_h = cell->style.pad_l + cell->style.pad_r;
            mn += pad_h;
            pf += pad_h;
            if (cell->style.width_px > 0) {
              mn = cell->style.width_px;
              pf = cell->style.width_px;
            } else if (cell->style.width_pct > 0) {
              int32_t pw = (tbl_max_w * cell->style.width_pct) / 100;
              mn = pw;
              pf = pw;
            }
            if (cs == 1 && col_cursor < ncols) {
              if (mn > col_min[col_cursor]) col_min[col_cursor] = mn;
              if (pf > col_pref[col_cursor]) col_pref[col_cursor] = pf;
            } else if (cs > 1 && col_cursor < ncols) {
              int32_t end_c = col_cursor + cs;
              if (end_c > ncols) end_c = ncols;
              int32_t sp_cnt = end_c - col_cursor;
              int32_t cur_sum = 0;
              for (int32_t k = col_cursor; k < end_c; k++) cur_sum += col_pref[k];
              if (pf > cur_sum && sp_cnt > 0) {
                int32_t add = (pf - cur_sum + sp_cnt - 1) / sp_cnt;
                for (int32_t k = col_cursor; k < end_c; k++) col_pref[k] += add;
              }
            }
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              span_rem[col_cursor + k] = rs;
            }
            col_cursor += cs;
          }
          for (int32_t k = 0; k < ncols; k++) {
            if (span_rem[k] > 0) span_rem[k]--;
          }
        }

        int32_t sum_pref = 0, sum_min = 0;
        for (int32_t c = 0; c < ncols; c++) {
          sum_pref += col_pref[c];
          sum_min += col_min[c];
        }
        if (sum_pref <= tbl_max_w && sum_pref > 0) {
          int32_t extra = tbl_max_w - sum_pref;
          for (int32_t c = 0; c < ncols; c++) {
            col_w[c] = col_pref[c] + (extra * col_pref[c]) / sum_pref;
          }
        } else if (sum_min <= tbl_max_w && sum_pref > sum_min) {
          int32_t avail_extra = tbl_max_w - sum_min;
          int32_t span_extra = sum_pref - sum_min;
          for (int32_t c = 0; c < ncols; c++) {
            col_w[c] =
                col_min[c] + (avail_extra * (col_pref[c] - col_min[c])) / span_extra;
          }
        } else {
          for (int32_t c = 0; c < ncols; c++) {
            col_w[c] = tbl_max_w / ncols;
          }
        }
        int32_t used_w = 0;
        for (int32_t c = 0; c < ncols - 1; c++) used_w += col_w[c];
        col_w[ncols - 1] = tbl_max_w - used_w;

        int32_t* col_x = (int32_t*)mylang_calloc((size_t)ncols, sizeof(int32_t));
        col_x[0] = tbl_x;
        for (int32_t c = 1; c < ncols; c++) col_x[c] = col_x[c - 1] + col_w[c - 1];

        int32_t* row_heights =
            (int32_t*)mylang_calloc((size_t)(b->row_len > 0 ? b->row_len : 1), sizeof(int32_t));
        for (int32_t r = 0; r < b->row_len; r++) row_heights[r] = 24;

        memset(span_rem, 0, (size_t)ncols * sizeof(int32_t));
        for (int32_t r = 0; r < b->row_len; r++) {
          HtmlTableRow* row = &b->rows[r];
          int32_t col_cursor = 0;
          for (int32_t ci = 0; ci < row->cell_len; ci++) {
            while (col_cursor < ncols && span_rem[col_cursor] > 0) col_cursor++;
            HtmlTableCell* cell = &row->cells[ci];
            int32_t cs = cell->colspan > 0 ? cell->colspan : 1;
            int32_t rs = cell->rowspan > 0 ? cell->rowspan : 1;
            int32_t cw = 0;
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              cw += col_w[col_cursor + k];
            }
            int32_t inner_w = cw - cell->style.pad_l - cell->style.pad_r;
            if (inner_w < 16) inner_w = 16;
            int32_t ch = html_layout_spans(hs, hdc, &fc, win, cell->spans,
                                           cell->span_len, 0, 0, inner_w,
                                           cell->style.align, 0, 0);
            int32_t tot_h = ch + cell->style.pad_t + cell->style.pad_b;
            if (rs == 1) {
              if (tot_h > row_heights[r]) row_heights[r] = tot_h;
            }
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              span_rem[col_cursor + k] = rs;
            }
            col_cursor += cs;
          }
          for (int32_t k = 0; k < ncols; k++) {
            if (span_rem[k] > 0) span_rem[k]--;
          }
        }

        /* Adjust last spanned row height for rowspan > 1 cells if needed */
        memset(span_rem, 0, (size_t)ncols * sizeof(int32_t));
        for (int32_t r = 0; r < b->row_len; r++) {
          HtmlTableRow* row = &b->rows[r];
          int32_t col_cursor = 0;
          for (int32_t ci = 0; ci < row->cell_len; ci++) {
            while (col_cursor < ncols && span_rem[col_cursor] > 0) col_cursor++;
            HtmlTableCell* cell = &row->cells[ci];
            int32_t cs = cell->colspan > 0 ? cell->colspan : 1;
            int32_t rs = cell->rowspan > 0 ? cell->rowspan : 1;
            if (rs > 1) {
              int32_t cw = 0;
              for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
                cw += col_w[col_cursor + k];
              }
              int32_t inner_w = cw - cell->style.pad_l - cell->style.pad_r;
              if (inner_w < 16) inner_w = 16;
              int32_t ch = html_layout_spans(hs, hdc, &fc, win, cell->spans,
                                             cell->span_len, 0, 0, inner_w,
                                             cell->style.align, 0, 0);
              int32_t tot_h = ch + cell->style.pad_t + cell->style.pad_b;
              int32_t end_r = r + rs;
              if (end_r > b->row_len) end_r = b->row_len;
              int32_t span_h = 0;
              for (int32_t rr = r; rr < end_r; rr++) span_h += row_heights[rr];
              if (tot_h > span_h && end_r > r) {
                row_heights[end_r - 1] += (tot_h - span_h);
              }
            }
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              span_rem[col_cursor + k] = rs;
            }
            col_cursor += cs;
          }
          for (int32_t k = 0; k < ncols; k++) {
            if (span_rem[k] > 0) span_rem[k]--;
          }
        }

        memset(span_rem, 0, (size_t)ncols * sizeof(int32_t));
        for (int32_t r = 0; r < b->row_len; r++) {
          HtmlTableRow* row = &b->rows[r];
          int32_t row_h = row_heights[r];
          int32_t col_cursor = 0;
          for (int32_t ci = 0; ci < row->cell_len; ci++) {
            while (col_cursor < ncols && span_rem[col_cursor] > 0) col_cursor++;
            HtmlTableCell* cell = &row->cells[ci];
            int32_t cs = cell->colspan > 0 ? cell->colspan : 1;
            int32_t rs = cell->rowspan > 0 ? cell->rowspan : 1;
            int32_t cw = 0;
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              cw += col_w[col_cursor + k];
            }
            int32_t cx = (col_cursor < ncols) ? col_x[col_cursor] : tbl_x;
            int32_t end_r = r + rs;
            if (end_r > b->row_len) end_r = b->row_len;
            int32_t cell_h = 0;
            for (int32_t rr = r; rr < end_r; rr++) cell_h += row_heights[rr];

            HtmlDrawBox cbox;
            memset(&cbox, 0, sizeof(cbox));
            cbox.x = cx;
            cbox.y = y;
            cbox.w = cw;
            cbox.h = cell_h;
            if (cell->style.has_bg) {
              cbox.bg_rgb = cell->style.bg_rgb;
              cbox.has_bg = 1;
            } else if (row->style.has_bg) {
              cbox.bg_rgb = row->style.bg_rgb;
              cbox.has_bg = 1;
            }
            cbox.border_w = cell->style.border_w > 0 ? cell->style.border_w
                                                   : b->style.border_w;
            cbox.border_rgb =
                (cell->style.border_w > 0 || cell->style.border_b_w > 0)
                    ? cell->style.border_rgb
                    : b->style.border_rgb;
            if (cell->style.border_b_w > 0) {
              cbox.border_b_w = cell->style.border_b_w;
            } else if (cbox.border_w == 0 && b->style.border_b_w > 0) {
              cbox.border_b_w = b->style.border_b_w;
            }
            html_push_box(hs, &cbox);

            int32_t inner_w = cw - cell->style.pad_l - cell->style.pad_r;
            if (inner_w < 16) inner_w = 16;
            int32_t cy = y + cell->style.pad_t;
            if (cell->style.valign == HTML_VALIGN_MIDDLE ||
                cell->style.valign == HTML_VALIGN_BOTTOM) {
              int32_t ch_m = html_layout_spans(hs, hdc, &fc, win, cell->spans,
                                               cell->span_len, 0, 0, inner_w,
                                               cell->style.align, 0, 0);
              int32_t avail_ch = cell_h - cell->style.pad_t - cell->style.pad_b;
              if (avail_ch > ch_m) {
                if (cell->style.valign == HTML_VALIGN_MIDDLE)
                  cy = y + cell->style.pad_t + (avail_ch - ch_m) / 2;
                else
                  cy = y + cell_h - cell->style.pad_b - ch_m;
              }
            }
            html_layout_spans(hs, hdc, &fc, win, cell->spans, cell->span_len,
                              cx + cell->style.pad_l, cy, inner_w,
                              cell->style.align, 0, 1);
            for (int32_t k = 0; k < cs && col_cursor + k < ncols; k++) {
              span_rem[col_cursor + k] = rs;
            }
            col_cursor += cs;
          }
          for (int32_t k = 0; k < ncols; k++) {
            if (span_rem[k] > 0) span_rem[k]--;
          }
          y += row_h;
        }
        mylang_free(col_min);
        mylang_free(col_pref);
        mylang_free(col_w);
        mylang_free(col_x);
        mylang_free(span_rem);
        mylang_free(row_heights);
      }
      y += b->style.mar_b;
      continue;
    }

    int32_t bx = pad_outer + b->indent_px + b->style.mar_l;
    int32_t bw = avail_w - b->indent_px - b->style.mar_l - b->style.mar_r;
    if (bw < 40) bw = 40;
    int32_t text_x = bx + b->style.pad_l;
    int32_t text_w = bw - b->style.pad_l - b->style.pad_r;
    if (b->list_marker) {
      int32_t mw = 0, mh = 0;
      html_measure_text(hdc, &fc, win, b->list_marker,
                        (int32_t)strlen(b->list_marker), b->style.font_size,
                        b->style.bold, 0, 0, 0, 0, &mw, &mh);
      HtmlDrawText mdt;
      memset(&mdt, 0, sizeof(mdt));
      mdt.x = bx - 16;
      mdt.y = y + b->style.pad_t;
      mdt.w = mw;
      mdt.h = mh;
      mdt.text = gui_strdup(b->list_marker);
      mdt.fg_rgb = b->style.fg_rgb;
      mdt.font_size = b->style.font_size;
      mdt.bold = 1;
      html_push_draw_text(hs, &mdt);
    }

    int32_t box_idx = -1;
    if (b->style.has_bg || b->style.border_w > 0 || b->style.border_t_w > 0 ||
        b->style.border_r_w > 0 || b->style.border_l_w > 0 ||
        b->style.border_b_w > 0) {
      HtmlDrawBox box;
      memset(&box, 0, sizeof(box));
      box.x = bx;
      box.y = y;
      box.w = bw;
      box.h = 0;
      box.bg_rgb = b->style.bg_rgb;
      box.has_bg = b->style.has_bg;
      box.border_rgb = b->style.border_rgb;
      box.border_w = b->style.border_w;
      box.border_t_w = b->style.border_t_w;
      box.border_r_w = b->style.border_r_w;
      box.border_l_w = b->style.border_l_w;
      box.border_b_w = b->style.border_b_w;
      box.border_radius = b->style.border_radius;
      box_idx = hs->box_len;
      html_push_box(hs, &box);
    }

    int32_t text_start = hs->text_len;
    int32_t content_h =
        html_layout_spans(hs, hdc, &fc, win, b->spans, b->span_len, text_x,
                          y + b->style.pad_t, text_w, b->style.align, b->is_pre, 1);
    int32_t total_h = content_h + b->style.pad_t + b->style.pad_b;
    if (box_idx >= 0) {
      hs->boxes[box_idx].h = total_h;
      if (b->is_pre) {
        int32_t pre_max_r = bx + bw;
        for (int32_t ti = text_start; ti < hs->text_len; ti++) {
          int32_t tr = hs->texts[ti].x + hs->texts[ti].w + b->style.pad_r;
          if (tr > pre_max_r) pre_max_r = tr;
        }
        hs->boxes[box_idx].w = pre_max_r - bx;
      }
    }
    y += total_h + b->style.mar_b;
  }

  while (box_depth > 0) {
    box_depth--;
    y += box_stack[box_depth].pad_b;
    int32_t bidx = box_stack[box_depth].box_idx;
    if (bidx >= 0 && bidx < hs->box_len) {
      int32_t bh = y - hs->boxes[bidx].y;
      hs->boxes[bidx].h = bh > 0 ? bh : 1;
    }
    y += box_stack[box_depth].mar_b;
  }

  int32_t max_r = view_w;
  for (int32_t i = 0; i < hs->box_len; i++) {
    int32_t r = hs->boxes[i].x + hs->boxes[i].w;
    if (r > max_r) max_r = r;
  }
  for (int32_t i = 0; i < hs->text_len; i++) {
    int32_t r = hs->texts[i].x + hs->texts[i].w + 14;
    if (r > max_r) max_r = r;
  }
  for (int32_t i = 0; i < hs->img_len; i++) {
    int32_t r = hs->imgs[i].x + hs->imgs[i].w + 14;
    if (r > max_r) max_r = r;
  }
  hs->content_w = max_r;
  hs->content_h = y + 12;
  html_font_cache_clear(&fc);
}

static int html_text_in_sel(const GuiHtmlState* hs, const HtmlDrawText* dt) {
  if (!hs || !hs->sel_active || !dt) return 0;
  int32_t ay = hs->sel_y1, ax = hs->sel_x1;
  int32_t by = hs->sel_y2, bx = hs->sel_x2;
  if (ay > by || (ay == by && ax > bx)) {
    int32_t ty = ay, tx = ax;
    ay = by;
    ax = bx;
    by = ty;
    bx = tx;
  }
  int32_t mid_y = dt->y + dt->h / 2;
  int32_t single_line = (by - ay) < (dt->h > 8 ? dt->h / 2 : 6);
  if (dt->y + dt->h < ay || dt->y > by) return 0;
  if (single_line || (ay >= dt->y && by <= dt->y + dt->h)) {
    int32_t x0 = ax < bx ? ax : bx;
    int32_t x1 = ax > bx ? ax : bx;
    return (dt->x + dt->w > x0) && (dt->x < x1);
  }
  if (ay >= dt->y && ay <= dt->y + dt->h) {
    return (dt->x + dt->w > ax);
  }
  if (by >= dt->y && by <= dt->y + dt->h) {
    return (dt->x < bx);
  }
  return (mid_y > ay && mid_y < by);
}

static char* html_collect_selected_text(const GuiHtmlState* hs) {
  if (!hs || !hs->sel_active) return gui_strdup("");
  size_t cap = 128, len = 0;
  char* out = (char*)mylang_alloc(cap);
  out[0] = 0;
  int32_t prev_y = -999999;
  int32_t prev_right = -999999;
  for (int32_t i = 0; i < hs->text_len; i++) {
    const HtmlDrawText* dt = &hs->texts[i];
    if (!html_text_in_sel(hs, dt) || !dt->text || !dt->text[0]) continue;
    int32_t need_nl = (len > 0 && prev_y != -999999 && (dt->y - prev_y) > 4);
    int32_t need_tab =
        (!need_nl && len > 0 && prev_right != -999999 && dt->x > prev_right + 6);
    size_t tlen = strlen(dt->text);
    size_t add = tlen + ((need_nl || need_tab) ? 1 : 0);
    if (len + add + 1 >= cap) {
      while (len + add + 1 >= cap) cap = cap + (cap >> 1) + 64;
      out = (char*)mylang_realloc(out, cap);
      if (!out) exit(1);
    }
    if (need_nl) out[len++] = '\n';
    else if (need_tab) out[len++] = '\t';
    memcpy(out + len, dt->text, tlen);
    len += tlen;
    out[len] = 0;
    prev_y = dt->y;
    prev_right = dt->x + dt->w;
  }
  return out;
}

#ifdef _WIN32
static COLORREF html_rgb(uint32_t rgb) {
  return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

static void gui_html_update_scrollbar(MylangGuiWindow* win, GuiWidget* gw,
                                      GuiHtmlState* hs) {
  if (!gw || !gw->hwnd || !hs || !win) return;
  RECT rc;
  GetClientRect(gw->hwnd, &rc);
  int32_t view_h = gui_unscale(win, rc.bottom - rc.top);
  if (view_h < 1) view_h = 1;
  int32_t max_scroll = hs->content_h - view_h;
  if (max_scroll < 0) max_scroll = 0;
  if (hs->scroll_y > max_scroll) hs->scroll_y = max_scroll;
  if (hs->scroll_y < 0) hs->scroll_y = 0;

  SCROLLINFO si;
  memset(&si, 0, sizeof(si));
  si.cbSize = sizeof(si);
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  si.nMin = 0;
  si.nMax = hs->content_h > 0 ? hs->content_h : 1;
  si.nPage = (UINT)view_h;
  si.nPos = hs->scroll_y;
  SetScrollInfo(gw->hwnd, SB_VERT, &si, TRUE);

  int32_t view_w = gui_unscale(win, rc.right - rc.left);
  if (view_w < 1) view_w = 1;
  int32_t max_sx = hs->content_w - view_w;
  if (max_sx < 0) max_sx = 0;
  if (hs->scroll_x > max_sx) hs->scroll_x = max_sx;
  if (hs->scroll_x < 0) hs->scroll_x = 0;

  memset(&si, 0, sizeof(si));
  si.cbSize = sizeof(si);
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  si.nMin = 0;
  si.nMax = hs->content_w > 0 ? hs->content_w : 1;
  si.nPage = (UINT)view_w;
  si.nPos = hs->scroll_x;
  SetScrollInfo(gw->hwnd, SB_HORZ, &si, TRUE);
}

static void gui_html_render(MylangGuiWindow* win, GuiWidget* gw,
                            GuiHtmlState* hs, HDC hdc, int32_t px_w,
                            int32_t px_h) {
  (void)gw;
  int32_t view_w = gui_unscale(win, px_w);
  int32_t view_h = gui_unscale(win, px_h);
  if (hs->dirty_layout || hs->layout_w != view_w ||
      hs->layout_dpi != (int32_t)win->dpi) {
    hs->layout_dpi = (int32_t)win->dpi;
    gui_html_layout(hs, hdc, win, view_w);
    gui_html_update_scrollbar(win, gw, hs);
  }

  HBRUSH bgb = CreateSolidBrush(html_rgb(hs->bg_rgb));
  RECT bg_rc = {0, 0, px_w, px_h};
  FillRect(hdc, &bg_rc, bgb);
  DeleteObject(bgb);

  int32_t sx = hs->scroll_x;
  int32_t sy = hs->scroll_y;
  for (int32_t i = 0; i < hs->box_len; i++) {
    HtmlDrawBox* b = &hs->boxes[i];
    if (b->y + b->h < sy || b->y > sy + view_h) continue;
    if (b->x + b->w < sx || b->x > sx + view_w) continue;
    int32_t x1 = gui_scale(win, b->x - sx);
    int32_t y1 = gui_scale(win, b->y - sy);
    int32_t x2 = gui_scale(win, b->x + b->w - sx);
    int32_t y2 = gui_scale(win, b->y + b->h - sy);
    if (b->border_radius > 0 && (b->has_bg || b->border_w > 0)) {
      int32_t rad = gui_scale(win, b->border_radius) * 2;
      HBRUSH br = b->has_bg ? CreateSolidBrush(html_rgb(b->bg_rgb))
                            : (HBRUSH)GetStockObject(NULL_BRUSH);
      HPEN pen = b->border_w > 0
                     ? CreatePen(PS_SOLID,
                                 gui_scale(win, b->border_w) > 0
                                     ? gui_scale(win, b->border_w)
                                     : 1,
                                 html_rgb(b->border_rgb))
                     : (HPEN)GetStockObject(NULL_PEN);
      HGDIOBJ ob = SelectObject(hdc, br);
      HGDIOBJ op = SelectObject(hdc, pen);
      RoundRect(hdc, x1, y1, x2, y2, rad, rad);
      SelectObject(hdc, op);
      SelectObject(hdc, ob);
      if (b->has_bg) DeleteObject(br);
      if (b->border_w > 0) DeleteObject(pen);
    } else {
      if (b->has_bg) {
        HBRUSH br = CreateSolidBrush(html_rgb(b->bg_rgb));
        RECT r = {x1, y1, x2, y2};
        FillRect(hdc, &r, br);
        DeleteObject(br);
      }
      if (b->border_w > 0) {
        int32_t pw = gui_scale(win, b->border_w);
        if (pw < 1) pw = 1;
        HPEN pen = CreatePen(PS_SOLID, pw, html_rgb(b->border_rgb));
        HGDIOBJ op = SelectObject(hdc, pen);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, x1, y1, x2, y2);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(pen);
      }
    }
    if (b->border_t_w > 0) {
      int32_t tw_b = gui_scale(win, b->border_t_w);
      if (tw_b < 1) tw_b = 1;
      HBRUSH br = CreateSolidBrush(html_rgb(b->border_rgb));
      RECT r = {x1, y1, x2, y1 + tw_b};
      FillRect(hdc, &r, br);
      DeleteObject(br);
    }
    if (b->border_r_w > 0) {
      int32_t rw_b = gui_scale(win, b->border_r_w);
      if (rw_b < 1) rw_b = 1;
      HBRUSH br = CreateSolidBrush(html_rgb(b->border_rgb));
      RECT r = {x2 - rw_b, y1, x2, y2};
      FillRect(hdc, &r, br);
      DeleteObject(br);
    }
    if (b->border_l_w > 0) {
      int32_t lw = gui_scale(win, b->border_l_w);
      if (lw < 1) lw = 1;
      HBRUSH br = CreateSolidBrush(html_rgb(b->border_rgb));
      RECT r = {x1, y1, x1 + lw, y2};
      FillRect(hdc, &r, br);
      DeleteObject(br);
    }
    if (b->border_b_w > 0) {
      int32_t bw = gui_scale(win, b->border_b_w);
      if (bw < 1) bw = 1;
      HBRUSH br = CreateSolidBrush(html_rgb(b->border_rgb));
      RECT r = {x1, y2 - bw, x2, y2};
      FillRect(hdc, &r, br);
      DeleteObject(br);
    }
  }

  HtmlFontCache fc;
  memset(&fc, 0, sizeof(fc));
  SetBkMode(hdc, TRANSPARENT);

  for (int32_t i = 0; i < hs->img_len; i++) {
    HtmlDrawImg* im = &hs->imgs[i];
    if (im->y + im->h < sy || im->y > sy + view_h) continue;
    if (im->x + im->w < sx || im->x > sx + view_w) continue;
    int32_t ix = gui_scale(win, im->x - sx);
    int32_t iy = gui_scale(win, im->y - sy);
    int32_t iw = gui_scale(win, im->w);
    int32_t ih = gui_scale(win, im->h);
    if (im->gp_img && gui_gdip_ensure() && g_gdip.create_from_hdc &&
        g_gdip.draw_points && g_gdip.delete_graphics) {
      GpPointF pts[3];
      pts[0].X = (float)ix;
      pts[0].Y = (float)iy;
      pts[1].X = (float)(ix + iw);
      pts[1].Y = (float)iy;
      pts[2].X = (float)ix;
      pts[2].Y = (float)(iy + ih);
      void* gp_gfx = NULL;
      if (g_gdip.create_from_hdc(hdc, &gp_gfx) == 0 && gp_gfx) {
        if (g_gdip.set_interp) g_gdip.set_interp(gp_gfx, 7);
        g_gdip.draw_points(gp_gfx, im->gp_img, pts, 3);
        g_gdip.delete_graphics(gp_gfx);
      }
    } else {
      HBRUSH pbr = CreateSolidBrush(html_rgb(0xF1F5F9u));
      RECT pr = {ix, iy, ix + iw, iy + ih};
      FillRect(hdc, &pr, pbr);
      DeleteObject(pbr);
      HPEN ppen = CreatePen(PS_SOLID, 1, html_rgb(0xCBD5E1u));
      HGDIOBJ op = SelectObject(hdc, ppen);
      HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
      Rectangle(hdc, ix, iy, ix + iw, iy + ih);
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      DeleteObject(ppen);
      const char* label = (im->alt && im->alt[0]) ? im->alt : "[image]";
      wchar_t* walt = gui_utf8_to_wide(label);
      if (walt) {
        HFONT ihf = html_get_font(&fc, win, 11, 0, 0, 0, 0, 0);
        HGDIOBJ iof = SelectObject(hdc, ihf);
        SetTextColor(hdc, html_rgb(0x64748Bu));
        RECT tr = {ix + 6, iy + 6, ix + iw - 6, iy + ih - 6};
        DrawTextW(hdc, walt, -1, &tr, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(hdc, iof);
        mylang_free(walt);
      }
    }
    if (im->border_w > 0) {
      int32_t pw = gui_scale(win, im->border_w);
      if (pw < 1) pw = 1;
      HPEN pen = CreatePen(PS_SOLID, pw, html_rgb(im->border_rgb));
      HGDIOBJ op = SelectObject(hdc, pen);
      HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
      Rectangle(hdc, ix, iy, ix + iw, iy + ih);
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      DeleteObject(pen);
    }
  }

  int32_t find_seen = 0;
  for (int32_t i = 0; i < hs->text_len; i++) {
    HtmlDrawText* dt = &hs->texts[i];
    int32_t is_find = (hs->find_query && hs->find_query[0] &&
                       html_strcasestr(dt->text, hs->find_query));
    int32_t cur_find_idx = is_find ? find_seen++ : -1;
    if (dt->y + dt->h < sy || dt->y > sy + view_h) continue;
    if (dt->x + dt->w < sx || dt->x > sx + view_w) continue;
    int32_t tx = gui_scale(win, dt->x - sx);
    int32_t ty = gui_scale(win, dt->y - sy);
    int32_t tw = gui_scale(win, dt->w);
    int32_t th = gui_scale(win, dt->h);
    int32_t is_hovered = (hs->hovered_href && hs->hovered_href[0] &&
                          dt->href && strcmp(hs->hovered_href, dt->href) == 0);
    if (hs->sel_active && html_text_in_sel(hs, dt)) {
      HBRUSH sbr = CreateSolidBrush(html_rgb(0xBFDBFEu));
      RECT sr = {tx, ty, tx + tw, ty + th};
      FillRect(hdc, &sr, sbr);
      DeleteObject(sbr);
    } else if (is_find) {
      uint32_t fbg = (cur_find_idx == hs->find_active_idx) ? 0xFB923Cu : 0xFEF08Au;
      HBRUSH fbr = CreateSolidBrush(html_rgb(fbg));
      RECT fr = {tx, ty, tx + tw, ty + th};
      FillRect(hdc, &fr, fbr);
      DeleteObject(fbr);
    } else if (is_hovered) {
      HBRUSH hbr = CreateSolidBrush(html_rgb(0xDBEAFEu));
      RECT hr = {tx, ty, tx + tw, ty + th};
      FillRect(hdc, &hr, hbr);
      DeleteObject(hbr);
    } else if (dt->has_bg) {
      HBRUSH br = CreateSolidBrush(html_rgb(dt->bg_rgb));
      RECT r = {tx, ty, tx + tw, ty + th};
      FillRect(hdc, &r, br);
      DeleteObject(br);
    }
    HFONT hf = html_get_font(&fc, win, dt->font_size, dt->bold, dt->italic,
                             dt->underline, dt->strike, dt->mono);
    HGDIOBJ of = SelectObject(hdc, hf);
    SetTextColor(hdc, html_rgb(is_hovered ? 0x0284C7u : dt->fg_rgb));
    wchar_t* wtxt = gui_utf8_to_wide(dt->text);
    int wlen = (int)wcslen(wtxt);
    if (wlen > 0) TextOutW(hdc, tx, ty, wtxt, wlen);
    mylang_free(wtxt);
    SelectObject(hdc, of);
  }
  html_font_cache_clear(&fc);
}

#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif

static int32_t html_scroll_to_anchor(MylangGuiWindow* win, GuiWidget* gw,
                                     GuiHtmlState* hs, const char* aid) {
  if (!hs || !aid || !aid[0]) return 0;
  for (int32_t i = 0; i < hs->anchor_len; i++) {
    if (hs->anchors[i].id && strcmp(hs->anchors[i].id, aid) == 0) {
      int32_t ty = hs->anchors[i].y > 6 ? hs->anchors[i].y - 6 : 0;
      hs->scroll_y = ty;
      if (win && gw && gw->hwnd) {
        gui_html_update_scrollbar(win, gw, hs);
        InvalidateRect(gw->hwnd, NULL, FALSE);
      }
      return 1;
    }
  }
  return 0;
}

static const char* html_hit_link(GuiHtmlState* hs, int32_t lx, int32_t ly) {
  int32_t dx = lx + hs->scroll_x;
  int32_t dy = ly + hs->scroll_y;
  for (int32_t i = 0; i < hs->link_len; i++) {
    HtmlLinkHit* lh = &hs->links[i];
    if (dx >= lh->x && dx <= lh->x + lh->w && dy >= lh->y &&
        dy <= lh->y + lh->h) {
      return lh->href;
    }
  }
  return NULL;
}

static LRESULT CALLBACK mylang_gui_html_wndproc(HWND hwnd, UINT msg, WPARAM wp,
                                                LPARAM lp) {
  MylangGuiWindow* win = NULL;
  for (HWND p = GetParent(hwnd); p && !win; p = GetParent(p)) {
    win = (MylangGuiWindow*)GetWindowLongPtrW(p, GWLP_USERDATA);
  }
  GuiWidget* gw = win ? gui_find_by_hwnd(win, hwnd) : NULL;
  GuiHtmlState* hs =
      (gw && gw->kind == GUI_W_HTML) ? (GuiHtmlState*)gw->html_state : NULL;

  if (msg == WM_ERASEBKGND) return 1;
  if (msg == WM_GETDLGCODE) return DLGC_WANTARROWS;

  if (msg == WM_SIZE && win && gw && hs) {
    hs->dirty_layout = 1;
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_PAINT && win && gw && hs) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w > 0 && h > 0) {
      if (!hs->cache_dc || !hs->cache_bmp || hs->cache_w != w ||
          hs->cache_h != h) {
        if (hs->cache_dc && hs->cache_old) {
          SelectObject(hs->cache_dc, hs->cache_old);
          hs->cache_old = NULL;
        }
        if (hs->cache_bmp) {
          DeleteObject(hs->cache_bmp);
          hs->cache_bmp = NULL;
        }
        if (!hs->cache_dc) hs->cache_dc = CreateCompatibleDC(hdc);
        if (hs->cache_dc) {
          hs->cache_bmp = CreateCompatibleBitmap(hdc, w, h);
          if (hs->cache_bmp) {
            hs->cache_old = SelectObject(hs->cache_dc, hs->cache_bmp);
            hs->cache_w = w;
            hs->cache_h = h;
          }
        }
      }
      if (hs->cache_dc && hs->cache_bmp) {
        gui_html_render(win, gw, hs, hs->cache_dc, w, h);
        BitBlt(hdc, 0, 0, w, h, hs->cache_dc, 0, 0, SRCCOPY);
      }
    }
    EndPaint(hwnd, &ps);
    return 0;
  }

  if (msg == WM_VSCROLL && win && gw && hs) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int32_t page = gui_unscale(win, rc.bottom - rc.top);
    int32_t max_s = hs->content_h - page;
    if (max_s < 0) max_s = 0;
    int32_t ny = hs->scroll_y;
    WORD code = LOWORD(wp);
    if (code == SB_LINEUP) ny -= 24;
    else if (code == SB_LINEDOWN) ny += 24;
    else if (code == SB_PAGEUP) ny -= page - 24;
    else if (code == SB_PAGEDOWN) ny += page - 24;
    else if (code == SB_THUMBTRACK || code == SB_THUMBPOSITION) {
      SCROLLINFO si;
      si.cbSize = sizeof(si);
      si.fMask = SIF_TRACKPOS;
      GetScrollInfo(hwnd, SB_VERT, &si);
      ny = si.nTrackPos;
    }
    if (ny < 0) ny = 0;
    if (ny > max_s) ny = max_s;
    hs->scroll_y = ny;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_HSCROLL && win && gw && hs) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int32_t page = gui_unscale(win, rc.right - rc.left);
    int32_t max_s = hs->content_w - page;
    if (max_s < 0) max_s = 0;
    int32_t nx = hs->scroll_x;
    WORD code = LOWORD(wp);
    if (code == SB_LINELEFT) nx -= 24;
    else if (code == SB_LINERIGHT) nx += 24;
    else if (code == SB_PAGELEFT) nx -= page - 24;
    else if (code == SB_PAGERIGHT) nx += page - 24;
    else if (code == SB_THUMBTRACK || code == SB_THUMBPOSITION) {
      SCROLLINFO si;
      si.cbSize = sizeof(si);
      si.fMask = SIF_TRACKPOS;
      GetScrollInfo(hwnd, SB_HORZ, &si);
      nx = si.nTrackPos;
    }
    if (nx < 0) nx = 0;
    if (nx > max_s) nx = max_s;
    hs->scroll_x = nx;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_MOUSEWHEEL && win && gw && hs) {
    int16_t delta = (int16_t)HIWORD(wp);
    if (GetKeyState(VK_CONTROL) & 0x8000) {
      int32_t cur_z = (hs->zoom_pct >= 50 && hs->zoom_pct <= 300) ? hs->zoom_pct : 100;
      int32_t nz = cur_z + (delta > 0 ? 10 : -10);
      if (nz < 50) nz = 50;
      if (nz > 300) nz = 300;
      if (nz != cur_z) {
        hs->zoom_pct = nz;
        html_parse_doc(hs, hs->raw_html);
        hs->dirty_layout = 1;
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;
    }
    int32_t step = -(int32_t)delta * 42 / 120;
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (GetKeyState(VK_SHIFT) & 0x8000) {
      int32_t page = gui_unscale(win, rc.right - rc.left);
      int32_t max_s = hs->content_w - page;
      if (max_s < 0) max_s = 0;
      int32_t nx = hs->scroll_x + step;
      if (nx < 0) nx = 0;
      if (nx > max_s) nx = max_s;
      hs->scroll_x = nx;
    } else {
      int32_t page = gui_unscale(win, rc.bottom - rc.top);
      int32_t max_s = hs->content_h - page;
      if (max_s < 0) max_s = 0;
      int32_t ny = hs->scroll_y + step;
      if (ny < 0) ny = 0;
      if (ny > max_s) ny = max_s;
      hs->scroll_y = ny;
    }
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_MOUSEHWHEEL && win && gw && hs) {
    int16_t delta = (int16_t)HIWORD(wp);
    int32_t step = (int32_t)delta * 42 / 120;
    RECT rc;
    GetClientRect(hwnd, &rc);
    int32_t page = gui_unscale(win, rc.right - rc.left);
    int32_t max_s = hs->content_w - page;
    if (max_s < 0) max_s = 0;
    int32_t nx = hs->scroll_x + step;
    if (nx < 0) nx = 0;
    if (nx > max_s) nx = max_s;
    hs->scroll_x = nx;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_KEYDOWN && win && gw && hs) {
    if ((GetKeyState(VK_CONTROL) & 0x8000) &&
        (wp == VK_OEM_PLUS || wp == VK_ADD || wp == VK_OEM_MINUS ||
         wp == VK_SUBTRACT || wp == '0' || wp == VK_NUMPAD0)) {
      int32_t cur_z = (hs->zoom_pct >= 50 && hs->zoom_pct <= 300) ? hs->zoom_pct : 100;
      int32_t nz = cur_z;
      if (wp == '0' || wp == VK_NUMPAD0)
        nz = 100;
      else if (wp == VK_OEM_PLUS || wp == VK_ADD)
        nz = cur_z + 10;
      else
        nz = cur_z - 10;
      if (nz < 50) nz = 50;
      if (nz > 300) nz = 300;
      if (nz != cur_z) {
        hs->zoom_pct = nz;
        html_parse_doc(hs, hs->raw_html);
        hs->dirty_layout = 1;
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;
    }
    if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
      hs->sel_active = 1;
      hs->sel_x1 = 0;
      hs->sel_y1 = 0;
      hs->sel_x2 = hs->content_w > 0 ? hs->content_w : 10000;
      hs->sel_y2 = hs->content_h > 0 ? hs->content_h : 10000;
      InvalidateRect(hwnd, NULL, FALSE);
      return 0;
    }
    if (wp == VK_ESCAPE) {
      if (hs->sel_active) {
        hs->sel_active = 0;
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;
    }
    if (wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
      char* sel = html_collect_selected_text(hs);
      if (sel && sel[0]) {
        wchar_t* wsel = gui_utf8_to_wide(sel);
        size_t bytes = (wcslen(wsel) + 1) * sizeof(wchar_t);
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hg) {
          void* dst = GlobalLock(hg);
          if (dst) {
            memcpy(dst, wsel, bytes);
            GlobalUnlock(hg);
            if (OpenClipboard(hwnd)) {
              EmptyClipboard();
              SetClipboardData(CF_UNICODETEXT, hg);
              CloseClipboard();
              hg = NULL;
            }
          }
          if (hg) GlobalFree(hg);
        }
        mylang_free(wsel);
      }
      mylang_free(sel);
      return 0;
    }
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (wp == VK_LEFT || wp == VK_RIGHT) {
      int32_t page_w = gui_unscale(win, rc.right - rc.left);
      int32_t max_sx = hs->content_w - page_w;
      if (max_sx < 0) max_sx = 0;
      int32_t nx = hs->scroll_x + (wp == VK_LEFT ? -28 : 28);
      if (nx < 0) nx = 0;
      if (nx > max_sx) nx = max_sx;
      hs->scroll_x = nx;
      gui_html_update_scrollbar(win, gw, hs);
      InvalidateRect(hwnd, NULL, FALSE);
      return 0;
    }
    int32_t ny = hs->scroll_y;
    int32_t page = gui_unscale(win, rc.bottom - rc.top);
    int32_t max_s = hs->content_h - page;
    if (max_s < 0) max_s = 0;
    if (wp == VK_UP) ny -= 28;
    else if (wp == VK_DOWN) ny += 28;
    else if (wp == VK_PRIOR) ny -= page - 24;
    else if (wp == VK_NEXT) ny += page - 24;
    else if (wp == VK_HOME) ny = 0;
    else if (wp == VK_END) ny = max_s;
    else return DefWindowProcW(hwnd, msg, wp, lp);
    if (ny < 0) ny = 0;
    if (ny > max_s) ny = max_s;
    hs->scroll_y = ny;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_SETCURSOR && win && hs) {
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    int32_t lx = gui_unscale(win, pt.x);
    int32_t ly = gui_unscale(win, pt.y);
    if (html_hit_link(hs, lx, ly)) {
      SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(32649)));
      return TRUE;
    }
  }

  if (msg == WM_LBUTTONDOWN && win && gw && hs) {
    SetFocus(hwnd);
    SetCapture(hwnd);
    int32_t lx = gui_unscale(win, (int)(short)LOWORD(lp));
    int32_t ly = gui_unscale(win, (int)(short)HIWORD(lp));
    hs->is_selecting = 1;
    hs->drag_moved = 0;
    hs->sel_active = 0;
    hs->sel_x1 = lx + hs->scroll_x;
    hs->sel_y1 = ly + hs->scroll_y;
    hs->sel_x2 = lx + hs->scroll_x;
    hs->sel_y2 = ly + hs->scroll_y;
    return 0;
  }

  if (msg == WM_LBUTTONDBLCLK && win && gw && hs) {
    SetFocus(hwnd);
    int32_t lx = gui_unscale(win, (int)(short)LOWORD(lp)) + hs->scroll_x;
    int32_t ly = gui_unscale(win, (int)(short)HIWORD(lp)) + hs->scroll_y;
    for (int32_t i = 0; i < hs->text_len; i++) {
      HtmlDrawText* dt = &hs->texts[i];
      if (lx >= dt->x && lx <= dt->x + dt->w && ly >= dt->y &&
          ly <= dt->y + dt->h) {
        hs->sel_active = 1;
        hs->sel_x1 = dt->x;
        hs->sel_y1 = dt->y + dt->h / 2;
        hs->sel_x2 = dt->x + dt->w;
        hs->sel_y2 = dt->y + dt->h / 2;
        InvalidateRect(hwnd, NULL, FALSE);
        break;
      }
    }
    return 0;
  }

  if (msg == WM_MOUSELEAVE && win && gw && hs) {
    hs->hover_tracking = 0;
    if (hs->hovered_href) {
      mylang_free(hs->hovered_href);
      hs->hovered_href = NULL;
      InvalidateRect(hwnd, NULL, FALSE);
    }
    return 0;
  }

  if (msg == WM_MOUSEMOVE && win && gw && hs) {
    int32_t lx = gui_unscale(win, (int)(short)LOWORD(lp));
    int32_t ly = gui_unscale(win, (int)(short)HIWORD(lp));
    if (hs->is_selecting) {
      int32_t dx_pos = lx + hs->scroll_x;
      int32_t dy = ly + hs->scroll_y;
      int32_t dx = dx_pos - hs->sel_x1;
      int32_t ddy = dy - hs->sel_y1;
      if (dx < 0) dx = -dx;
      if (ddy < 0) ddy = -ddy;
      if (dx > 3 || ddy > 3) {
        hs->drag_moved = 1;
        hs->sel_active = 1;
      }
      hs->sel_x2 = dx_pos;
      hs->sel_y2 = dy;
      if (hs->sel_active) InvalidateRect(hwnd, NULL, FALSE);
      return 0;
    }
    const char* hov = html_hit_link(hs, lx, ly);
    int changed = 0;
    if (hov && (!hs->hovered_href || strcmp(hs->hovered_href, hov) != 0)) {
      mylang_free(hs->hovered_href);
      hs->hovered_href = gui_strdup(hov);
      changed = 1;
    } else if (!hov && hs->hovered_href) {
      mylang_free(hs->hovered_href);
      hs->hovered_href = NULL;
      changed = 1;
    }
    if (!hs->hover_tracking) {
      TRACKMOUSEEVENT tme;
      memset(&tme, 0, sizeof(tme));
      tme.cbSize = sizeof(tme);
      tme.dwFlags = TME_LEAVE;
      tme.hwndTrack = hwnd;
      TrackMouseEvent(&tme);
      hs->hover_tracking = 1;
    }
    if (changed) InvalidateRect(hwnd, NULL, FALSE);
    return 0;
  }

  if (msg == WM_LBUTTONUP && win && gw && hs) {
    if (hs->is_selecting) {
      ReleaseCapture();
      hs->is_selecting = 0;
    }
    SetFocus(hwnd);
    int32_t lx = gui_unscale(win, (int)(short)LOWORD(lp));
    int32_t ly = gui_unscale(win, (int)(short)HIWORD(lp));
    if (!hs->drag_moved) {
      if (hs->sel_active) {
        hs->sel_active = 0;
        InvalidateRect(hwnd, NULL, FALSE);
      }
      const char* href = html_hit_link(hs, lx, ly);
      if (href) {
        if (href[0] == '#' && href[1]) {
          html_scroll_to_anchor(win, gw, hs, href + 1);
        }
        mylang_free(hs->last_link);
        hs->last_link = gui_strdup(href);
        gui_ev_push(win, gw->id);
      }
    }
    return 0;
  }

  return DefWindowProcW(hwnd, msg, wp, lp);
}
#endif

static GuiHtmlState* gui_html_state(MylangGuiWindow* win, int32_t id,
                                    GuiWidget** out_gw) {
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_HTML || !gw->html_state) return NULL;
  if (out_gw) *out_gw = gw;
  return (GuiHtmlState*)gw->html_state;
}

int32_t mylang_gui_add_html(void* wp, const char* html, const char* bg,
                            int32_t x, int32_t y, int32_t w, int32_t h) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (w <= 0) w = 420;
  if (h <= 0) h = 300;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_HTML, "", x, y, w, h);
  if (!gw) return 0;
  GuiHtmlState* hs = (GuiHtmlState*)mylang_calloc(1, sizeof(GuiHtmlState));
  if (!hs) exit(1);
  hs->default_bg_rgb = 0xFFFFFFu;
  if (bg && bg[0]) html_parse_color(bg, &hs->default_bg_rgb);
  hs->bg_rgb = hs->default_bg_rgb;
  hs->zoom_pct = 100;
  hs->raw_html = gui_strdup(html ? html : "");
  hs->last_link = gui_strdup("");
  hs->dirty_layout = 1;
  gw->html_state = hs;
  html_parse_doc(hs, hs->raw_html);
  gui_html_layout(hs, NULL, NULL, w);
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"MylangHtmlView",
                        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL |
                            WS_HSCROLL | WS_CLIPSIBLINGS,
                        0, gw->h);
  gui_html_update_scrollbar(win, gw, hs);
#endif
  return gw->id;
}

void mylang_gui_html_set(void* wp, int32_t id, const char* html) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  mylang_free(hs->raw_html);
  hs->raw_html = gui_strdup(html ? html : "");
  mylang_free(hs->hovered_href);
  hs->hovered_href = NULL;
  mylang_free(hs->find_query);
  hs->find_query = NULL;
  hs->find_match_count = 0;
  hs->find_active_idx = 0;
  hs->sel_active = 0;
  hs->scroll_y = 0;
  hs->scroll_x = 0;
  html_parse_doc(hs, hs->raw_html);
  gui_html_layout(hs, NULL, NULL, gw->w > 0 ? gw->w : 420);
#ifdef _WIN32
  if (gw && gw->hwnd) {
    hs->dirty_layout = 1;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

const char* mylang_gui_html_get(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return gui_strdup((hs && hs->raw_html) ? hs->raw_html : "");
}

const char* mylang_gui_html_last_link(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return gui_strdup((hs && hs->last_link) ? hs->last_link : "");
}

void mylang_gui_html_scroll_to(void* wp, int32_t id, int32_t y) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  if (y < 0) y = 0;
  hs->scroll_y = y;
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

int32_t mylang_gui_html_content_height(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return hs ? hs->content_h : 0;
}

int32_t mylang_gui_html_content_width(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return hs ? hs->content_w : 0;
}

int32_t mylang_gui_html_stats(void* wp, int32_t id, int32_t which) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  if (!hs) return 0;
  if (which == 0) return hs->block_len;
  if (which == 1) return hs->table_count;
  if (which == 2) return hs->doc_link_count;
  if (which == 3) return hs->link_len;
  if (which == 4) return hs->css_rule_count;
  if (which == 5) return hs->find_match_count;
  if (which == 6) return hs->find_active_idx;
  return 0;
}

int32_t mylang_gui_html_sim_link(void* wp, int32_t id, int32_t link_idx) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || link_idx < 0 || link_idx >= hs->link_len) return 0;
  const char* href = hs->links[link_idx].href;
  if (href && href[0] == '#' && href[1]) {
    for (int32_t i = 0; i < hs->anchor_len; i++) {
      if (hs->anchors[i].id && strcmp(hs->anchors[i].id, href + 1) == 0) {
        hs->scroll_y = hs->anchors[i].y > 6 ? hs->anchors[i].y - 6 : 0;
#ifdef _WIN32
        if (gw && gw->hwnd) {
          gui_html_update_scrollbar(win, gw, hs);
          InvalidateRect(gw->hwnd, NULL, FALSE);
        }
#endif
        break;
      }
    }
  }
  mylang_free(hs->last_link);
  hs->last_link = gui_strdup(href);
  gui_ev_push(win, id);
  return 1;
}

int32_t mylang_gui_html_scroll_to_id(void* wp, int32_t id,
                                     const char* anchor_id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || !anchor_id || !anchor_id[0]) return 0;
  for (int32_t i = 0; i < hs->anchor_len; i++) {
    if (hs->anchors[i].id && strcmp(hs->anchors[i].id, anchor_id) == 0) {
      hs->scroll_y = hs->anchors[i].y > 6 ? hs->anchors[i].y - 6 : 0;
#ifdef _WIN32
      if (gw && gw->hwnd) {
        gui_html_update_scrollbar(win, gw, hs);
        InvalidateRect(gw->hwnd, NULL, FALSE);
      }
#endif
      return 1;
    }
  }
  return 0;
}

int32_t mylang_gui_html_find(void* wp, int32_t id, const char* query) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return 0;
  mylang_free(hs->find_query);
  hs->find_query = (query && query[0]) ? gui_strdup(query) : NULL;
  hs->find_match_count = 0;
  hs->find_active_idx = 0;
  int32_t first_y = -1;
  if (hs->find_query) {
    for (int32_t i = 0; i < hs->text_len; i++) {
      if (html_strcasestr(hs->texts[i].text, hs->find_query)) {
        if (first_y < 0) first_y = hs->texts[i].y;
        hs->find_match_count++;
      }
    }
  }
  if (first_y >= 0) {
    hs->scroll_y = first_y > 24 ? first_y - 24 : 0;
  }
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
  return hs->find_match_count;
}

int32_t mylang_gui_html_find_next(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || !hs->find_query || hs->find_match_count <= 0) return 0;
  hs->find_active_idx = (hs->find_active_idx + 1) % hs->find_match_count;
  int32_t seen = 0;
  for (int32_t i = 0; i < hs->text_len; i++) {
    if (html_strcasestr(hs->texts[i].text, hs->find_query)) {
      if (seen == hs->find_active_idx) {
        hs->scroll_y = hs->texts[i].y > 24 ? hs->texts[i].y - 24 : 0;
        break;
      }
      seen++;
    }
  }
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
  return 1;
}

void mylang_gui_html_clear_find(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  mylang_free(hs->find_query);
  hs->find_query = NULL;
  hs->find_match_count = 0;
  hs->find_active_idx = 0;
#ifdef _WIN32
  if (gw && gw->hwnd) InvalidateRect(gw->hwnd, NULL, FALSE);
#endif
}

const char* mylang_gui_html_selected_text(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return html_collect_selected_text(hs);
}

void mylang_gui_html_sim_select(void* wp, int32_t id, int32_t x1, int32_t y1,
                                int32_t x2, int32_t y2) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  hs->sel_active = 1;
  hs->sel_x1 = x1;
  hs->sel_y1 = y1;
  hs->sel_x2 = x2;
  hs->sel_y2 = y2;
#ifdef _WIN32
  if (gw && gw->hwnd) InvalidateRect(gw->hwnd, NULL, FALSE);
#endif
}

void mylang_gui_html_set_base_dir(void* wp, int32_t id, const char* dir) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  if (!hs) return;
  mylang_free(hs->base_dir);
  hs->base_dir = (dir && dir[0]) ? gui_strdup(dir) : NULL;
}

int32_t mylang_gui_html_set_file(void* wp, int32_t id, const char* path) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || !path || !path[0]) return 0;
  char* txt = mylang_fs_read_text(path);
  if (!txt) return 0;
  const char* last_sep = NULL;
  for (const char* q = path; *q; q++) {
    if (*q == '/' || *q == '\\') last_sep = q;
  }
  mylang_free(hs->base_dir);
  if (last_sep && last_sep > path) {
    size_t dlen = (size_t)(last_sep - path);
    char* bd = (char*)mylang_alloc(dlen + 1);
    memcpy(bd, path, dlen);
    bd[dlen] = 0;
    hs->base_dir = bd;
  } else {
    hs->base_dir = NULL;
  }
  mylang_gui_html_set(wp, id, txt);
  return 1;
}

void mylang_gui_html_set_css(void* wp, int32_t id, const char* css) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  mylang_free(hs->user_css);
  hs->user_css = (css && css[0]) ? gui_strdup(css) : NULL;
  html_parse_doc(hs, hs->raw_html);
  gui_html_layout(hs, NULL, NULL, gw->w > 0 ? gw->w : 420);
#ifdef _WIN32
  if (gw && gw->hwnd) {
    hs->dirty_layout = 1;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

void mylang_gui_html_append(void* wp, int32_t id, const char* fragment) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || !fragment || !fragment[0]) return;
  size_t old_len = hs->raw_html ? strlen(hs->raw_html) : 0;
  size_t add_len = strlen(fragment);
  char* merged = (char*)mylang_alloc(old_len + add_len + 1);
  if (old_len > 0) memcpy(merged, hs->raw_html, old_len);
  memcpy(merged + old_len, fragment, add_len + 1);
  mylang_free(hs->raw_html);
  hs->raw_html = merged;
  html_parse_doc(hs, hs->raw_html);
  gui_html_layout(hs, NULL, NULL, gw->w > 0 ? gw->w : 420);
#ifdef _WIN32
  if (gw && gw->hwnd) {
    hs->dirty_layout = 1;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

const char* mylang_gui_html_title(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return gui_strdup((hs && hs->doc_title) ? hs->doc_title : "");
}

const char* mylang_gui_html_hovered_link(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return gui_strdup((hs && hs->hovered_href) ? hs->hovered_href : "");
}

const char* mylang_gui_html_plain_text(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  if (!hs || hs->text_len <= 0) return gui_strdup("");
  size_t total = 1;
  for (int32_t i = 0; i < hs->text_len; i++) {
    if (hs->texts[i].text) total += strlen(hs->texts[i].text) + 2;
  }
  char* out = (char*)mylang_alloc(total);
  size_t pos = 0;
  int32_t prev_y = -100000;
  for (int32_t i = 0; i < hs->text_len; i++) {
    const char* t = hs->texts[i].text;
    if (!t || !t[0]) continue;
    if (pos > 0) {
      int32_t dy = hs->texts[i].y - prev_y;
      if (dy < 0) dy = -dy;
      if (dy > 4) {
        if (out[pos - 1] != '\n') out[pos++] = '\n';
      } else if (out[pos - 1] != ' ' && out[pos - 1] != '\n' && t[0] != ' ') {
        out[pos++] = ' ';
      }
    }
    size_t tl = strlen(t);
    memcpy(out + pos, t, tl);
    pos += tl;
    prev_y = hs->texts[i].y;
  }
  out[pos] = 0;
  return out;
}

int32_t mylang_gui_html_scroll_y(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return hs ? hs->scroll_y : 0;
}

int32_t mylang_gui_html_scroll_x(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  return hs ? hs->scroll_x : 0;
}

void mylang_gui_html_scroll_to_x(void* wp, int32_t id, int32_t x) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  if (x < 0) x = 0;
  hs->scroll_x = x;
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

void mylang_gui_html_scroll_to_bottom(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  int32_t view_h = (gw && gw->h > 0) ? gw->h : 300;
  int32_t ny = hs->content_h - view_h;
  if (ny < 0) ny = 0;
  hs->scroll_y = ny;
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

int32_t mylang_gui_html_find_prev(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs || !hs->find_query || hs->find_match_count <= 0) return 0;
  hs->find_active_idx =
      (hs->find_active_idx - 1 + hs->find_match_count) % hs->find_match_count;
  int32_t seen = 0;
  for (int32_t i = 0; i < hs->text_len; i++) {
    if (html_strcasestr(hs->texts[i].text, hs->find_query)) {
      if (seen == hs->find_active_idx) {
        hs->scroll_y = hs->texts[i].y > 24 ? hs->texts[i].y - 24 : 0;
        break;
      }
      seen++;
    }
  }
#ifdef _WIN32
  if (gw && gw->hwnd) {
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
  return 1;
}

void mylang_gui_html_set_zoom(void* wp, int32_t id, int32_t pct) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  if (pct < 50) pct = 50;
  if (pct > 300) pct = 300;
  hs->zoom_pct = pct;
  html_parse_doc(hs, hs->raw_html);
  gui_html_layout(hs, NULL, NULL, gw->w > 0 ? gw->w : 420);
#ifdef _WIN32
  if (gw && gw->hwnd) {
    hs->dirty_layout = 1;
    gui_html_update_scrollbar(win, gw, hs);
    InvalidateRect(gw->hwnd, NULL, FALSE);
  }
#endif
}

int32_t mylang_gui_html_zoom(void* wp, int32_t id) {
  GuiHtmlState* hs = gui_html_state((MylangGuiWindow*)wp, id, NULL);
  if (!hs) return 100;
  return (hs->zoom_pct >= 50 && hs->zoom_pct <= 300) ? hs->zoom_pct : 100;
}

void mylang_gui_html_select_all(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  hs->sel_active = 1;
  hs->sel_x1 = 0;
  hs->sel_y1 = 0;
  hs->sel_x2 = hs->content_w > 0 ? hs->content_w : 10000;
  hs->sel_y2 = hs->content_h > 0 ? hs->content_h : 10000;
#ifdef _WIN32
  if (gw && gw->hwnd) InvalidateRect(gw->hwnd, NULL, FALSE);
#endif
}

void mylang_gui_html_clear_selection(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  GuiWidget* gw = NULL;
  GuiHtmlState* hs = gui_html_state(win, id, &gw);
  if (!hs) return;
  hs->sel_active = 0;
#ifdef _WIN32
  if (gw && gw->hwnd) InvalidateRect(gw->hwnd, NULL, FALSE);
#endif
}
