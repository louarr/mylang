#!/bin/sh
compiler="$1"
source="$2"
out=$("$compiler" check "$source" 2>&1)
status=$?
if [ "$status" -eq 0 ]; then
  echo "expected check to fail for $source"
  exit 1
fi
printf '%s\n' "$out" | grep -q '^[[:space:]]*\^' || {
  echo "expected caret line in diagnostic for $source"
  printf '%s\n' "$out"
  exit 1
}
exit 0
