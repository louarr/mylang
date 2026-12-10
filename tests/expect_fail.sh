#!/bin/sh
compiler="$1"
source="$2"
if "$compiler" check "$source" >/dev/null 2>&1; then
  echo "expected check to fail for $source"
  exit 1
fi
exit 0