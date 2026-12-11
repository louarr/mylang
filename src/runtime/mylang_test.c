/* Lightweight unit-test suite & assertion helpers for mylang (included by mylang_rt.c). */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  char* name;
  int32_t total_cases;
  int32_t passed_cases;
  int32_t failed_cases;
  int32_t skipped_cases;
  int32_t total_asserts;
  int32_t failed_asserts;
} MylangTestSuite;

typedef struct {
  MylangTestSuite* suite;
  char* name;
  int32_t asserts;
  int32_t failed;
} MylangTestCase;

static char* test_strdup(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) exit(1);
  memcpy(out, s, n + 1);
  return out;
}

void* mylang_test_suite_new(const char* name) {
  MylangTestSuite* s = (MylangTestSuite*)mylang_calloc(1, sizeof(*s));
  if (!s) exit(1);
  s->name = test_strdup(name ? name : "suite");
  return s;
}

void* mylang_test_case_begin(void* sp, const char* name) {
  MylangTestSuite* s = (MylangTestSuite*)sp;
  MylangTestCase* c = (MylangTestCase*)mylang_calloc(1, sizeof(*c));
  if (!c) exit(1);
  c->suite = s;
  c->name = test_strdup(name ? name : "case");
  return c;
}

int32_t mylang_test_case_end(void* cp) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return 0;
  MylangTestSuite* s = c->suite;
  int32_t ok = (c->failed == 0) ? 1 : 0;
  if (s) {
    s->total_cases++;
    s->total_asserts += c->asserts;
    s->failed_asserts += c->failed;
    if (ok)
      s->passed_cases++;
    else
      s->failed_cases++;
    printf("[%s] %s :: %s (%d assertions)\n", ok ? "PASS" : "FAIL", s->name,
           c->name, c->asserts);
  }
  mylang_free(c->name);
  mylang_free(c);
  return ok;
}

void mylang_test_skip(void* sp, const char* name, const char* reason) {
  MylangTestSuite* s = (MylangTestSuite*)sp;
  if (!s) return;
  s->total_cases++;
  s->skipped_cases++;
  printf("[SKIP] %s :: %s (%s)\n", s->name, name ? name : "case",
         reason ? reason : "");
}

int32_t mylang_test_suite_passed(void* sp) {
  return sp ? ((MylangTestSuite*)sp)->passed_cases : 0;
}

int32_t mylang_test_suite_failed(void* sp) {
  return sp ? ((MylangTestSuite*)sp)->failed_cases : 0;
}

int32_t mylang_test_suite_finish(void* sp) {
  MylangTestSuite* s = (MylangTestSuite*)sp;
  if (!s) return 1;
  printf("Summary (%s): %d/%d passed, %d failed, %d skipped (%d assertions)\n",
         s->name, s->passed_cases, s->total_cases, s->failed_cases,
         s->skipped_cases, s->total_asserts);
  int32_t rc = (s->failed_cases == 0) ? 0 : 1;
  mylang_free(s->name);
  mylang_free(s);
  return rc;
}

static void test_record_fail(MylangTestCase* c, const char* label,
                             const char* detail) {
  if (!c) return;
  c->failed++;
  printf("  [assertion failed] %s :: %s (%s): %s\n",
         c->suite ? c->suite->name : "", c->name, label ? label : "", detail);
}

void mylang_test_ok(void* cp, int32_t cond, const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (!cond) test_record_fail(c, label, "expected true, got false");
}

void mylang_test_fail(void* cp, const char* msg) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  test_record_fail(c, "fail", msg ? msg : "explicit failure");
}

void mylang_test_eq_int(void* cp, int32_t actual, int32_t expected,
                        const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (actual != expected) {
    char buf[128];
    snprintf(buf, sizeof(buf), "expected %d, got %d", expected, actual);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_ne_int(void* cp, int32_t actual, int32_t unexpected,
                        const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (actual == unexpected) {
    char buf[128];
    snprintf(buf, sizeof(buf), "expected value != %d", unexpected);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_eq_i64(void* cp, int64_t actual, int64_t expected,
                        const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (actual != expected) {
    char buf[128];
    snprintf(buf, sizeof(buf), "expected %lld, got %lld", (long long)expected,
             (long long)actual);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_eq_bool(void* cp, int32_t actual, int32_t expected,
                         const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  int a = actual ? 1 : 0;
  int e = expected ? 1 : 0;
  if (a != e) {
    char buf[64];
    snprintf(buf, sizeof(buf), "expected %s, got %s", e ? "true" : "false",
             a ? "true" : "false");
    test_record_fail(c, label, buf);
  }
}

void mylang_test_eq_str(void* cp, const char* actual, const char* expected,
                        const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (!actual) actual = "";
  if (!expected) expected = "";
  if (strcmp(actual, expected) != 0) {
    char buf[512];
    snprintf(buf, sizeof(buf), "expected '%s', got '%s'", expected, actual);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_ne_str(void* cp, const char* actual, const char* unexpected,
                        const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (!actual) actual = "";
  if (!unexpected) unexpected = "";
  if (strcmp(actual, unexpected) == 0) {
    char buf[512];
    snprintf(buf, sizeof(buf), "expected string != '%s'", unexpected);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_near(void* cp, double actual, double expected, double eps,
                      const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  double diff = fabs(actual - expected);
  if (diff > eps || isnan(diff)) {
    char buf[160];
    snprintf(buf, sizeof(buf), "expected %g +/- %g, got %g", expected, eps,
             actual);
    test_record_fail(c, label, buf);
  }
}

void mylang_test_contains(void* cp, const char* haystack, const char* needle,
                          const char* label) {
  MylangTestCase* c = (MylangTestCase*)cp;
  if (!c) return;
  c->asserts++;
  if (!haystack) haystack = "";
  if (!needle) needle = "";
  if (strstr(haystack, needle) == NULL) {
    char buf[512];
    snprintf(buf, sizeof(buf), "expected '%s' to contain '%s'", haystack,
             needle);
    test_record_fail(c, label, buf);
  }
}
