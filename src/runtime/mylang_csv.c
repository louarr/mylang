/* RFC 4180 CSV/TSV parser and serializer for mylang (included by mylang_rt.c). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_csv_err[256] = {0};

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
  return d->rows[row].cells[col];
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

char* mylang_csv_stringify(void* dp) {
  MylangCsvDoc* d = (MylangCsvDoc*)dp;
  CsvBuf out = {NULL, 0, 0};
  cb_append(&out, "", 0);
  out.len = 0;
  if (!d) return out.data;

  for (int32_t r = 0; r < d->len; ++r) {
    for (int32_t c = 0; c < d->rows[r].len; ++c) {
      if (c > 0) cb_push(&out, d->delim);
      const char* s = d->rows[r].cells[c];
      int need_q = 0;
      for (const char* p = s; *p; ++p) {
        if (*p == d->delim || *p == '"' || *p == '\n' || *p == '\r') {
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
