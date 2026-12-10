/* Portable time, monotonic clock, duration, and calendar DateTime helpers (included by mylang_rt.c). */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static char g_time_err[256] = {0};

const char* mylang_time_last_error(void) { return g_time_err; }

int64_t mylang_time_now_ms(void) {
#ifdef _WIN32
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
  /* Windows epoch (1601-01-01) to Unix epoch (1970-01-01) in 100ns ticks */
  const uint64_t epoch_diff = 116444736000000000ULL;
  if (t < epoch_diff) return 0;
  return (int64_t)((t - epoch_diff) / 10000ULL);
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
  return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000L);
#endif
}

int64_t mylang_time_now_ns(void) {
#ifdef _WIN32
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
  const uint64_t epoch_diff = 116444736000000000ULL;
  if (t < epoch_diff) return 0;
  return (int64_t)((t - epoch_diff) * 100ULL);
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
  return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
#endif
}

int64_t mylang_time_monotonic_ns(void) {
#ifdef _WIN32
  static LARGE_INTEGER freq = {0};
  if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  int64_t f = (int64_t)freq.QuadPart;
  if (f <= 0) return 0;
  int64_t q = (int64_t)now.QuadPart / f;
  int64_t r = (int64_t)now.QuadPart % f;
  return q * 1000000000LL + (r * 1000000000LL) / f;
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
#endif
}

int64_t mylang_time_monotonic_ms(void) {
  return mylang_time_monotonic_ns() / 1000000LL;
}

void mylang_time_sleep_ms(int64_t ms) {
  if (ms <= 0) return;
#ifdef _WIN32
  while (ms > 0) {
    DWORD chunk = ms > 0x7FFFFFFFLL ? 0x7FFFFFFFUL : (DWORD)ms;
    Sleep(chunk);
    ms -= (int64_t)chunk;
  }
#else
  struct timespec req, rem;
  req.tv_sec = (time_t)(ms / 1000LL);
  req.tv_nsec = (long)((ms % 1000LL) * 1000000LL);
  while (nanosleep(&req, &rem) == -1 && errno == EINTR) {
    req = rem;
  }
#endif
}

int32_t mylang_time_is_leap_year(int32_t y) {
  return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 1 : 0;
}

int32_t mylang_time_days_in_month(int32_t y, int32_t m) {
  static const int32_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                    31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) return 0;
  if (m == 2 && mylang_time_is_leap_year(y)) return 29;
  return kDays[m - 1];
}

/* Howard Hinnant civil-from-days / days-from-civil (exact 64-bit proleptic Gregorian). */
static int64_t time_days_from_civil(int64_t y, int32_t m, int32_t d) {
  y -= (m <= 2) ? 1 : 0;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static void time_civil_from_days(int64_t z, int32_t* out_y, int32_t* out_m,
                                 int32_t* out_d) {
  z += 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  int64_t doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t y = yoe + era * 400;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int64_t mp = (5 * doy + 2) / 153;
  int64_t d = doy - (153 * mp + 2) / 5 + 1;
  int64_t m = mp + (mp < 10 ? 3 : -9);
  y += (m <= 2) ? 1 : 0;
  *out_y = (int32_t)y;
  *out_m = (int32_t)m;
  *out_d = (int32_t)d;
}

static int32_t time_yearday(int32_t y, int32_t m, int32_t d) {
  static const int32_t kCum[12] = {0,   31,  59,  90,  120, 151,
                                   181, 212, 243, 273, 304, 334};
  if (m < 1 || m > 12) return 0;
  int32_t yd = kCum[m - 1] + d;
  if (m > 2 && mylang_time_is_leap_year(y)) yd += 1;
  return yd;
}

int32_t mylang_time_local_offset_min(int64_t unix_ms) {
  int64_t sec = unix_ms / 1000LL;
  if (unix_ms < 0 && (unix_ms % 1000LL) != 0) sec -= 1;
  struct tm local_tm;
#ifdef _WIN32
  __time64_t t64 = (__time64_t)sec;
  if (_localtime64_s(&local_tm, &t64) != 0) return 0;
#else
  time_t tt = (time_t)sec;
  if (!localtime_r(&tt, &local_tm)) return 0;
#endif
  int64_t local_days = time_days_from_civil(
      (int64_t)(local_tm.tm_year + 1900), local_tm.tm_mon + 1,
      local_tm.tm_mday);
  int64_t local_sec = local_days * 86400LL +
                      (int64_t)local_tm.tm_hour * 3600LL +
                      (int64_t)local_tm.tm_min * 60LL +
                      (int64_t)local_tm.tm_sec;
  return (int32_t)((local_sec - sec) / 60LL);
}

void mylang_time_decompose(int64_t unix_ms, int32_t tz_offset_min,
                           int32_t* out9) {
  if (!out9) return;
  int64_t adj_ms = unix_ms + (int64_t)tz_offset_min * 60000LL;
  int64_t total_sec = adj_ms / 1000LL;
  int32_t ms = (int32_t)(adj_ms % 1000LL);
  if (ms < 0) {
    ms += 1000;
    total_sec -= 1;
  }
  int64_t days = total_sec / 86400LL;
  int64_t sod = total_sec % 86400LL;
  if (sod < 0) {
    sod += 86400LL;
    days -= 1;
  }
  int32_t y = 1970, m = 1, d = 1;
  time_civil_from_days(days, &y, &m, &d);
  int32_t hour = (int32_t)(sod / 3600LL);
  int32_t minute = (int32_t)((sod % 3600LL) / 60LL);
  int32_t second = (int32_t)(sod % 60LL);
  /* 1970-01-01 was Thursday (4) */
  int32_t wday = (int32_t)((days + 4) % 7);
  if (wday < 0) wday += 7;
  out9[0] = y;
  out9[1] = m;
  out9[2] = d;
  out9[3] = hour;
  out9[4] = minute;
  out9[5] = second;
  out9[6] = ms;
  out9[7] = wday;
  out9[8] = time_yearday(y, m, d);
}

int64_t mylang_time_compose(int32_t year, int32_t month, int32_t day,
                            int32_t hour, int32_t minute, int32_t second,
                            int32_t ms, int32_t tz_offset_min) {
  int64_t days = time_days_from_civil((int64_t)year, month, day);
  int64_t sec = days * 86400LL + (int64_t)hour * 3600LL +
                (int64_t)minute * 60LL + (int64_t)second;
  return sec * 1000LL + (int64_t)ms - (int64_t)tz_offset_min * 60000LL;
}

char* mylang_time_format_iso(int32_t year, int32_t month, int32_t day,
                             int32_t hour, int32_t minute, int32_t second,
                             int32_t ms, int32_t tz_offset_min) {
  char buf[64];
  char tz[16];
  if (tz_offset_min == 0) {
    snprintf(tz, sizeof(tz), "Z");
  } else {
    char sign = tz_offset_min >= 0 ? '+' : '-';
    int32_t abs_m = tz_offset_min >= 0 ? tz_offset_min : -tz_offset_min;
    snprintf(tz, sizeof(tz), "%c%02d:%02d", sign, abs_m / 60, abs_m % 60);
  }
  if (ms != 0) {
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03d%s", year,
             month, day, hour, minute, second, ms, tz);
  } else {
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d%s", year, month,
             day, hour, minute, second, tz);
  }
  size_t n = strlen(buf);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, buf, n + 1);
  return out;
}

char* mylang_time_format_date(int32_t year, int32_t month, int32_t day) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
  size_t n = strlen(buf);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, buf, n + 1);
  return out;
}

char* mylang_time_format_time(int32_t hour, int32_t minute, int32_t second) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d", hour, minute, second);
  size_t n = strlen(buf);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, buf, n + 1);
  return out;
}

static int time_parse_digits(const char* p, int count, int32_t* out) {
  int32_t v = 0;
  for (int i = 0; i < count; ++i) {
    unsigned char c = (unsigned char)p[i];
    if (c < '0' || c > '9') return 0;
    v = v * 10 + (int32_t)(c - '0');
  }
  *out = v;
  return 1;
}

int32_t mylang_time_parse_iso(const char* s, int32_t* out10) {
  g_time_err[0] = '\0';
  if (!s || !s[0]) {
    snprintf(g_time_err, sizeof(g_time_err), "empty datetime string");
    return 0;
  }
  size_t len = strlen(s);
  if (len < 10) {
    snprintf(g_time_err, sizeof(g_time_err), "expected YYYY-MM-DD in '%s'", s);
    return 0;
  }
  int32_t y = 0, mo = 0, d = 0;
  if (!time_parse_digits(s, 4, &y) || s[4] != '-' ||
      !time_parse_digits(s + 5, 2, &mo) || s[7] != '-' ||
      !time_parse_digits(s + 8, 2, &d)) {
    snprintf(g_time_err, sizeof(g_time_err), "invalid date format in '%s'", s);
    return 0;
  }
  if (mo < 1 || mo > 12) {
    snprintf(g_time_err, sizeof(g_time_err), "month out of range (%d)", mo);
    return 0;
  }
  int32_t max_d = mylang_time_days_in_month(y, mo);
  if (d < 1 || d > max_d) {
    snprintf(g_time_err, sizeof(g_time_err), "day out of range (%d) for %04d-%02d",
             d, y, mo);
    return 0;
  }

  int32_t h = 0, mi = 0, se = 0, ms = 0, tz = 0;
  size_t pos = 10;
  if (pos < len) {
    if (s[pos] != 'T' && s[pos] != 't' && s[pos] != ' ') {
      snprintf(g_time_err, sizeof(g_time_err),
               "expected 'T' or space after date in '%s'", s);
      return 0;
    }
    pos++;
    if (pos + 8 > len || !time_parse_digits(s + pos, 2, &h) ||
        s[pos + 2] != ':' || !time_parse_digits(s + pos + 3, 2, &mi) ||
        s[pos + 5] != ':' || !time_parse_digits(s + pos + 6, 2, &se)) {
      snprintf(g_time_err, sizeof(g_time_err), "invalid time format in '%s'", s);
      return 0;
    }
    if (h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 59) {
      snprintf(g_time_err, sizeof(g_time_err),
               "time component out of range (%02d:%02d:%02d)", h, mi, se);
      return 0;
    }
    pos += 8;
    if (pos < len && s[pos] == '.') {
      pos++;
      int frac_digits = 0;
      int32_t mul = 100;
      while (pos < len && s[pos] >= '0' && s[pos] <= '9') {
        if (mul > 0) {
          ms += (int32_t)(s[pos] - '0') * mul;
          mul /= 10;
        }
        frac_digits++;
        pos++;
      }
      if (frac_digits == 0) {
        snprintf(g_time_err, sizeof(g_time_err),
                 "expected digits after '.' in '%s'", s);
        return 0;
      }
    }
    if (pos < len) {
      if (s[pos] == 'Z' || s[pos] == 'z') {
        tz = 0;
        pos++;
      } else if (s[pos] == '+' || s[pos] == '-') {
        int32_t sign = (s[pos] == '+') ? 1 : -1;
        pos++;
        int32_t tzh = 0, tzm = 0;
        if (pos + 2 > len || !time_parse_digits(s + pos, 2, &tzh)) {
          snprintf(g_time_err, sizeof(g_time_err),
                   "invalid timezone offset in '%s'", s);
          return 0;
        }
        pos += 2;
        if (pos < len && s[pos] == ':') pos++;
        if (pos + 2 <= len && s[pos] >= '0' && s[pos] <= '9') {
          if (!time_parse_digits(s + pos, 2, &tzm)) {
            snprintf(g_time_err, sizeof(g_time_err),
                     "invalid timezone minutes in '%s'", s);
            return 0;
          }
          pos += 2;
        }
        if (tzh > 23 || tzm > 59) {
          snprintf(g_time_err, sizeof(g_time_err),
                   "timezone offset out of range in '%s'", s);
          return 0;
        }
        tz = sign * (tzh * 60 + tzm);
      } else {
        snprintf(g_time_err, sizeof(g_time_err),
                 "unexpected trailing character '%c' in '%s'", s[pos], s);
        return 0;
      }
    }
    if (pos != len) {
      snprintf(g_time_err, sizeof(g_time_err),
               "unexpected trailing text in '%s'", s);
      return 0;
    }
  }

  int64_t unix_ms = mylang_time_compose(y, mo, d, h, mi, se, ms, tz);
  mylang_time_decompose(unix_ms, tz, out10);
  out10[9] = tz;
  return 1;
}

const char* mylang_time_weekday_name(int32_t wday) {
  static const char* kNames[7] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                  "Thursday", "Friday", "Saturday"};
  if (wday < 0 || wday > 6) return "Unknown";
  return kNames[wday];
}

const char* mylang_time_month_name(int32_t month) {
  static const char* kMonths[12] = {
      "January", "February", "March",     "April",   "May",      "June",
      "July",    "August",   "September", "October", "November", "December"};
  if (month < 1 || month > 12) return "Unknown";
  return kMonths[month - 1];
}

int32_t mylang_time_slot(const int32_t* p, int32_t idx) {
  if (!p || idx < 0) return 0;
  return p[idx];
}

void* mylang_time_alloc_buf(void) { return mylang_alloc(40); }
