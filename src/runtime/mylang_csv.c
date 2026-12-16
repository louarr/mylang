/* RFC 4180 CSV/TSV parser and serializer for mylang (included by mylang_rt.c). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
static __declspec(thread) char g_csv_err[256] = {0};
#else
static _Thread_local char g_csv_err[256] = {0};
#endif

const char* mylang_csv_last_error(void) { return g_csv_err; }

static char* csv_strdup_n(const char* s, size_t n) {
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

typedef struct {
  char** cells;
  int32_t len;
  int32_t cap;
} CsvRow;

typedef struct {
  CsvRow* rows;
  int32_t len;
  int32_t cap;
  char delim;
} MylangCsvDoc;

static int32_t csv_push_row(MylangCsvDoc* d) {
  if (d->len >= d->cap) {
    int32_t ncap = d->cap == 0 ? 8 : (d->cap * 1618 + 999) / 1000;
    if (ncap <= d->cap) ncap = d->cap + 4;
    CsvRow* nr = (CsvRow*)mylang_realloc(d->rows, (size_t)ncap * sizeof(CsvRow));
    if (!nr) exit(1);
    d->rows = nr;
    d->cap = ncap;
  }
  int32_t idx = d->len++;
  d->rows[idx].cells = NULL;
  d->rows[idx].len = 0;
  d->rows[idx].cap = 0;
  return idx;
}

static void csv_row_push_owned(CsvRow* r, char* s) {
  if (r->len >= r->cap) {
    int32_t ncap = r->cap == 0 ? 4 : (r->cap * 1618 + 999) / 1000;
    if (ncap <= r->cap) ncap = r->cap + 4;
    char** nc = (char**)mylang_realloc(r->cells, (size_t)ncap * sizeof(char*));
    if (!nc) exit(1);
    r->cells = nc;
    r->cap = ncap;
  }
  r->cells[r->len++] = s;
}

void* mylang_csv_new(int32_t delim) {
  MylangCsvDoc* d = (MylangCsvDoc*)mylang_calloc(1, sizeof(*d));
  if (!d) exit(1);
  d->delim = (delim > 0 && delim <= 127) ? (char)delim : ',';
  return d;
}

void mylang_csv_free(void* dp) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d) return;
  for (int32_t i = 0; i < d->len; ++i) {
    for (int32_t j = 0; j < d->rows[i].len; ++j) {
      mylang_free(d->rows[i].cells[j]);
    }
    mylang_free(d->rows[i].cells);
  }
  mylang_free(d->rows);
  mylang_free(d);
}

int32_t mylang_csv_add_row(void* dp) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d) return -1;
  return csv_push_row(d);
}

void mylang_csv_push_cell(void* dp, int32_t row, const char* val) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || row < 0 || row >= d->len) return;
  if (!val) val = "";
  csv_row_push_owned(&d->rows[row], csv_strdup_n(val, strlen(val)));
}

int32_t mylang_csv_row_count(void* dp) {
  return dp ? ((MylangCsvDoc*)dp)->len : 0;
}

int32_t mylang_csv_col_count(void* dp, int32_t row) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || row < 0 || row >= d->len) return 0;
  return d->rows[row].len;
}

const char* mylang_csv_cell(void* dp, int32_t row, int32_t col) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || row < 0 || row >= d->len) return "";
  if (col < 0 || col >= d->rows[row].len) return "";
  const char* s = d->rows[row].cells[col];
  if (!s || !s[0]) return "";
  return csv_strdup_n(s, strlen(s));
}

int32_t mylang_csv_set_cell(void* dp, int32_t row, int32_t col,
                            const char* val) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || row < 0 || row >= d->len || col < 0) return 0;
  if (!val) val = "";
  CsvRow* r = &d->rows[row];
  while (r->len <= col) {
    csv_row_push_owned(r, csv_strdup_n("", 0));
  }
  mylang_free(r->cells[col]);
  r->cells[col] = csv_strdup_n(val, strlen(val));
  return 1;
}

int32_t mylang_csv_remove_row(void* dp, int32_t row) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || row < 0 || row >= d->len) return 0;
  for (int32_t j = 0; j < d->rows[row].len; ++j) {
    mylang_free(d->rows[row].cells[j]);
  }
  mylang_free(d->rows[row].cells);
  if (row + 1 < d->len) {
    memmove(&d->rows[row], &d->rows[row + 1],
            (size_t)(d->len - row - 1) * sizeof(CsvRow));
  }
  d->len--;
  return 1;
}

int32_t mylang_csv_col_index(void* dp, const char* name) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || !name || d->len <= 0) return -1;
  CsvRow* hdr = &d->rows[0];
  for (int32_t c = 0; c < hdr->len; ++c) {
    if (hdr->cells[c] && strcmp(hdr->cells[c], name) == 0) return c;
  }
  return -1;
}

int32_t mylang_csv_delim(void* dp) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  return d ? (int32_t)(unsigned char)d->delim : (int32_t)',';
}

static int csv_cmp_rows(const CsvRow* a, const CsvRow* b, int32_t col,
                        int32_t numeric, int32_t desc) {
  const char* sa = (col >= 0 && col < a->len && a->cells[col]) ? a->cells[col] : "";
  const char* sb = (col >= 0 && col < b->len && b->cells[col]) ? b->cells[col] : "";
  int cmp = 0;
  if (numeric) {
    char* ea = NULL;
    char* eb = NULL;
    double da = strtod(sa, &ea);
    double db = strtod(sb, &eb);
    int va = (ea && ea != sa);
    int vb = (eb && eb != sb);
    if (va && vb) {
      if (da < db) cmp = -1;
      else if (da > db) cmp = 1;
      else cmp = 0;
    } else if (va != vb) {
      cmp = va ? -1 : 1;
    } else {
      cmp = strcmp(sa, sb);
    }
  } else {
    cmp = strcmp(sa, sb);
  }
  return desc ? -cmp : cmp;
}

int32_t mylang_csv_sort_by_col(void* dp, int32_t col, int32_t numeric,
                               int32_t desc) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  if (!d || col < 0) return 0;
  if (d->len <= 2) return 1;
  /* Stable bottom-up merge sort on data rows [1 .. d->len - 1]. */
  int32_t n = d->len - 1;
  CsvRow* data = &d->rows[1];
  CsvRow* tmp = (CsvRow*)malloc((size_t)n * sizeof(CsvRow));
  if (!tmp) return 0;
  for (int32_t width = 1; width < n; width *= 2) {
    for (int32_t i = 0; i < n; i += 2 * width) {
      int32_t mid = i + width;
      int32_t end = i + 2 * width;
      if (mid > n) mid = n;
      if (end > n) end = n;
      int32_t l = i, r = mid, k = i;
      while (l < mid && r < end) {
        if (csv_cmp_rows(&data[l], &data[r], col, numeric, desc) <= 0) {
          tmp[k++] = data[l++];
        } else {
          tmp[k++] = data[r++];
        }
      }
      while (l < mid) tmp[k++] = data[l++];
      while (r < end) tmp[k++] = data[r++];
    }
    memcpy(data, tmp, (size_t)n * sizeof(CsvRow));
  }
  free(tmp);
  return 1;
}

int32_t mylang_csv_sniff_delim(const char* text) {
  if (!text) return (int32_t)',';
  size_t len = strlen(text);
  size_t i = 0;
  if (len >= 3 && (unsigned char)text[0] == 0xEF &&
      (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
    i = 3;
  }
  static const char kCands[4] = {',', '\t', ';', '|'};
  int32_t counts[4] = {0, 0, 0, 0};
  int in_q = 0;
  int lines = 0;
  while (i < len && lines < 10) {
    char c = text[i++];
    if (c == '"') {
      if (in_q && i < len && text[i] == '"') {
        i++;
      } else {
        in_q = !in_q;
      }
      continue;
    }
    if (!in_q) {
      if (c == '\n') {
        lines++;
        continue;
      }
      for (int k = 0; k < 4; ++k) {
        if (c == kCands[k]) counts[k]++;
      }
    }
  }
  int best = 0;
  for (int k = 1; k < 4; ++k) {
    if (counts[k] > counts[best]) best = k;
  }
  return counts[best] > 0 ? (int32_t)(unsigned char)kCands[best] : (int32_t)',';
}

typedef struct {
  char* data;
  size_t len;
  size_t cap;
} CsvBuf;

static void cb_append(CsvBuf* b, const char* s, size_t n) {
  if (b->len + n + 1 > b->cap) {
    size_t ncap = b->cap == 0 ? 64 : b->cap;
    while (ncap < b->len + n + 1) {
      size_t next = (ncap * 1618 + 999) / 1000;
      ncap = next > ncap ? next : ncap + 64;
    }
    char* nd = (char*)mylang_realloc(b->data, ncap);
    if (!nd) exit(1);
    b->data = nd;
    b->cap = ncap;
  }
  if (n > 0) memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = '\0';
}

static void cb_push(CsvBuf* b, char c) { cb_append(b, &c, 1); }

void* mylang_csv_parse(const char* text, int32_t delim_ch) {
  g_csv_err[0] = '\0';
  if (!text) text = "";
  char delim = (delim_ch > 0 && delim_ch <= 127) ? (char)delim_ch : ',';
  MylangCsvDoc* d = (MylangCsvDoc*)mylang_csv_new((int32_t)delim);

  size_t len = strlen(text);
  size_t i = 0;
  if (len >= 3 && (unsigned char)text[0] == 0xEF &&
      (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
    i = 3;
  }
  int32_t line = 1;

  while (i < len) {
    int32_t r = csv_push_row(d);
    for (;;) {
      CsvBuf cell = {NULL, 0, 0};
      cb_append(&cell, "", 0);
      cell.len = 0;

      if (i < len && text[i] == '"') {
        int32_t q_line = line;
        i++; /* skip opening quote */
        int closed = 0;
        while (i < len) {
          if (text[i] == '"') {
            if (i + 1 < len && text[i + 1] == '"') {
              cb_push(&cell, '"');
              i += 2;
            } else {
              i++;
              closed = 1;
              break;
            }
          } else {
            if (text[i] == '\n') line++;
            cb_push(&cell, text[i++]);
          }
        }
        if (!closed) {
          mylang_free(cell.data);
          mylang_csv_free(d);
          snprintf(g_csv_err, sizeof(g_csv_err),
                   "line %d: unclosed quoted CSV field", q_line);
          return NULL;
        }
        while (i < len && text[i] != delim && text[i] != '\n' &&
               text[i] != '\r') {
          i++;
        }
      } else {
        while (i < len && text[i] != delim && text[i] != '\n' &&
               text[i] != '\r') {
          cb_push(&cell, text[i++]);
        }
      }

      csv_row_push_owned(&d->rows[r], cell.data);
      if (i < len && text[i] == delim) {
        i++;
        continue;
      }
      if (i < len && text[i] == '\r') {
        i++;
        if (i < len && text[i] == '\n') i++;
        line++;
      } else if (i < len && text[i] == '\n') {
        i++;
        line++;
      }
      break;
    }
  }
  return d;
}

void* mylang_csv_parse_file(const char* path, int32_t delim_ch) {
  g_csv_err[0] = '\0';
  if (!path || !path[0]) {
    snprintf(g_csv_err, sizeof(g_csv_err), "empty CSV file path");
    return NULL;
  }
  char* raw = (char*)mylang_fs_read_text(path);
  if (!raw) {
    snprintf(g_csv_err, sizeof(g_csv_err), "cannot read '%s': %s", path,
             mylang_fs_last_error());
    return NULL;
  }
  void* doc = mylang_csv_parse(raw, delim_ch);
  free(raw);
  return doc;
}

char* mylang_csv_stringify_with(void* dp, int32_t delim_ch) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  CsvBuf out = {NULL, 0, 0};
  cb_append(&out, "", 0);
  out.len = 0;
  if (!d) return out.data;

  char delim = (delim_ch > 0 && delim_ch <= 127) ? (char)delim_ch : d->delim;
  for (int32_t r = 0; r < d->len; ++r) {
    for (int32_t c = 0; c < d->rows[r].len; ++c) {
      if (c > 0) cb_push(&out, delim);
      const char* s = d->rows[r].cells[c];
      int need_q = 0;
      for (const char* p = s; *p; ++p) {
        if (*p == delim || *p == '"' || *p == '\n' || *p == '\r') {
          need_q = 1;
          break;
        }
      }
      if (!need_q) {
        cb_append(&out, s, strlen(s));
      } else {
        cb_push(&out, '"');
        for (const char* p = s; *p; ++p) {
          if (*p == '"') cb_push(&out, '"');
          cb_push(&out, *p);
        }
        cb_push(&out, '"');
      }
    }
    cb_push(&out, '\n');
  }
  return out.data;
}

char* mylang_csv_stringify(void* dp) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  return mylang_csv_stringify_with(dp, d ? (int32_t)(unsigned char)d->delim : (int32_t)',');
}

int32_t mylang_csv_save_file(void* dp, const char* path) {
  g_csv_err[0] = '\0';
  if (!dp || !path || !path[0]) {
    snprintf(g_csv_err, sizeof(g_csv_err), "invalid CSV document or file path");
    return 0;
  }
  char* text = mylang_csv_stringify(dp);
  int ok = mylang_fs_write_text(path, text);
  mylang_free(text);
  if (!ok) {
    snprintf(g_csv_err, sizeof(g_csv_err), "cannot write '%s': %s", path,
             mylang_fs_last_error());
    return 0;
  }
  return 1;
}
