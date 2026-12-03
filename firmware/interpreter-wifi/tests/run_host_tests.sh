#!/usr/bin/env bash
# Linux/gcc version of run_vehicle_tests.cmd (same tests, same sources).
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
run test_driving_engine test_driving_engine.c ../main/driving_engine.c
run test_driving_settings -I stubs -I "$CJSON_INC" test_driving_settings.c -lcjson
run test_admin_policy test_admin_policy.c
run test_admin_auth -I admin_stubs -I ota_stubs -I stubs test_admin_auth.c
run test_remote_ota_policy -I "$CJSON_INC" test_remote_ota_policy.c -lcjson
run test_remote_ota -I remote_stubs -I ota_stubs -I stubs -I "$CJSON_INC" test_remote_ota.c -lcjson
run test_ota_policy test_ota_policy.c
run test_web_ota -I ota_stubs -I "$CJSON_INC" test_web_ota.c -lcjson
run test_compact_json -I "$CJSON_INC" test_compact_json.c ../main/event_engine.c -lcjson
run test_live_buffer test_live_buffer.c
run test_config -I stubs -I "$CJSON_INC" test_config.c -lcjson
run test_store -I stubs test_store.c
run test_engine test_engine.c ../main/event_engine.c
run test_ap_access test_ap_access.c
run test_led -I stubs test_led.c
run test_metrics -I "$CJSON_INC" test_metrics.c -lcjson
run test_gyro_diag_core test_gyro_diag_core.c
echo "ALL TESTS PASSED"
