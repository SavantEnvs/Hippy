#!/usr/bin/env bash
#
# mayhem/test.sh — run the known-answer self-test built by mayhem/build.sh (mayhem/selftest/selftest.cc):
# footstone value (de)serializer, string_view transcoding, DomArgument, devtools FrameCodec, and the
# DOM tree + Taitank layout, each checked against expected values. (Upstream's gtest unit tests
# under dom/src/dom/*_unittests.cc no longer compile: they use the removed `tdf::base` namespace.)
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

EXPECTED=28   # number of checks selftest.cc runs

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

BIN="$SRC/mayhem/out/selftest"
if [ ! -x "$BIN" ]; then
  echo "test.sh: $BIN missing — run mayhem/build.sh first" >&2
  emit_ctrf "hippy-selftest" 0 "$EXPECTED"
  exit 1
fi
out="$("$BIN" 2>&1)"; rc=$?
echo "$out"
passed=$(grep -c '^PASS ' <<<"$out" || true)
failed=$(grep -c '^FAIL ' <<<"$out" || true)
# Checks that never reported (crash, early exit, neutered binary) count as failures.
missing=$(( EXPECTED - passed - failed ))
[ "$missing" -gt 0 ] && failed=$(( failed + missing ))
grep -q '^SUMMARY ' <<<"$out" || { [ "$failed" -gt 0 ] || failed=1; }
[ "$rc" -eq 0 ] || [ "$failed" -gt 0 ] || failed=1
emit_ctrf "hippy-selftest" "$passed" "$failed"
