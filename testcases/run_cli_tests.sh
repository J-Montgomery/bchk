#!/usr/bin/env bash
set -euo pipefail

TOOL="${1:?Usage: $0 <path-to-tool>}"

for f in testcases/*.c; do
  [ -f "$f" ] || continue

  run_line=$(grep -m1 '^// *RUN:' "$f" || true)
  [ -z "$run_line" ] && continue

  cmd=$(echo "$run_line" | sed 's/.*RUN: *//')
  cmd="${cmd//%bchk/$TOOL}"
  cmd="${cmd//%s/$f}"

  expected=$(grep '^// *CHECK:' "$f" | sed 's/.*CHECK: *//' || true)
  actual=$(eval "$cmd" 2>&1 || true)

  failed=0
  while IFS= read -r line; do
    [ -z "$line" ] && continue
    if ! grep -Fq -- "$line" <<< "$actual"; then
      echo "FAIL: $(basename "$f") missing: $line"
      failed=1
    fi
  done <<< "$expected"

  if [ "$failed" -ne 0 ]; then
    echo "--- Actual output ---"
    echo "$actual"
    exit 1
  fi
done

echo "All tests passed!"
