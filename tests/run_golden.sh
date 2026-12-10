#!/bin/sh
set -e
compiler="$1"
source="$2"
expected="$3"
tmpout="$(mktemp)"
tmperr="$(mktemp)"
trap 'rm -f "$tmpout" "$tmperr"' EXIT
if ! "$compiler" run "$source" >"$tmpout" 2>"$tmperr"; then
  echo "program failed"
  cat "$tmperr" >&2
  exit 1
fi
grep -v '^warning:' "$tmperr" | grep -v '^clang: warning:' | grep -v ': error:' || true
actual="$(tr -d '\r' <"$tmpout")"
expected_text="$(tr -d '\r' <"$expected")"
if [ "$actual" != "$expected_text" ]; then
  echo "stdout mismatch"
  echo "--- expected ---"
  printf '%s\n' "$expected_text"
  echo "--- actual ---"
  printf '%s\n' "$actual"
  exit 1
fi
exit 0