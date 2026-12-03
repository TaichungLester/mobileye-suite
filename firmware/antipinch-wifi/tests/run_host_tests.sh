#!/usr/bin/env bash
# Linux/gcc version of run_tests.cmd (same tests, same sources).
# Needs gcc and cJSON headers: sudo apt-get install libcjson-dev
set -euo pipefail
cd "$(dirname "$0")"
CJSON_INC="${CJSON_INC:-/usr/include/cjson}"
OUT="${OUT:-$(mktemp -d)}"
run() {
  local name=$1; shift
  echo "::group::$name"
  gcc -std=c11 -D_GNU_SOURCE -o "$OUT/$name" "$@" -lm
  "$OUT/$name"
  echo "::endgroup::"
}
run test_antipinch -I "$CJSON_INC" test_antipinch.c ../main/event_engine.c -lcjson
run test_ota_policy test_ota_policy.c
run test_live_buffer test_live_buffer.c
echo "ALL TESTS PASSED"
