#!/usr/bin/env bash
# mayhem/test.sh — run libcimbar's own catch unit-test suites and its test/py CLI usage test (built by mayhem/build.sh) and
# report CTRF counts. The suites assert known-answer values (encode/decode bits, zstd round trips,
# fountain reassembly, image hashes), so a neutered program fails them.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
cd "${SRC:-/mayhem}"
# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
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

# Several suites read images from the `samples` git submodule; fail loudly if it was not fetched
# (the CI checkout uses `submodules: recursive`), rather than reporting confusing test failures.
[ -n "$(ls -A samples 2>/dev/null)" ] || { echo 'samples submodule missing (checkout without submodules?)' >&2; exit 1; }
passed=0; failed=0
for t in bit_file chromatic_adaptation cimb_translator compression fountain image_hash encoder extractor cimbar_js; do
  bin=$(find build-tests -type f -name "${t}_test" -perm -u+x | head -1)
  if [ -z "$bin" ]; then
    echo "missing test binary ${t}_test (build.sh should have built it)" >&2
    failed=$((failed+1)); continue
  fi
  out=$( (cd "$(dirname "$bin")" && "./$(basename "$bin")") 2>&1 ); rc=$?
  echo "$out" | tail -4
  # catch2 v2 summary: "All tests passed (A assertions in N test cases)" or
  # "test cases: N | P passed | F failed"
  if [ $rc -eq 0 ] && n=$(echo "$out" | grep -oP 'All tests passed \(\d+ assertions? in \K\d+(?= test cases?\))'); then
    passed=$((passed+n))
  else
    p=$(echo "$out" | grep -oP 'test cases:.*?\K\d+(?= passed)' | tail -1); f=$(echo "$out" | grep -oP 'test cases:.*?\K\d+(?= failed)' | tail -1)
    passed=$((passed+${p:-0})); failed=$((failed+${f:-1}))
  fi
done

# Upstream CI's second suite ("Usage test"): python unittest in test/py, which drives dist/bin/cimbar
# (encode LICENSE -> decode with --no-deskew -> compare bytes). Stdlib only, offline.
if [ ! -x dist/bin/cimbar ]; then
  echo 'missing dist/bin/cimbar (build.sh should have installed it)' >&2
  failed=$((failed+1))
else
  out=$( (cd test/py && PYTHONDONTWRITEBYTECODE=1 python3 -m unittest -v) 2>&1 ); rc=$?
  echo "$out" | tail -8
  n=$(echo "$out" | grep -oP '^Ran \K\d+(?= tests?)' | tail -1)
  f=$(echo "$out" | grep -oP '^FAILED \(.*?failures=\K\d+' | tail -1)
  e=$(echo "$out" | grep -oP '^FAILED \(.*?errors=\K\d+' | tail -1)
  bad=$(( ${f:-0} + ${e:-0} ))
  if [ -z "$n" ] || { [ $rc -ne 0 ] && [ $bad -eq 0 ]; }; then
    failed=$((failed+1))   # runner itself failed / unparseable output
    [ -n "$n" ] && passed=$((passed+n-1))
  else
    passed=$((passed+n-bad)); failed=$((failed+bad))
  fi
fi
emit_ctrf "catch+unittest" "$passed" "$failed" 0
