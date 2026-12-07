#!/usr/bin/env bash
# mayhem/build.sh — build libcimbar's fuzz harnesses (ASan+UBSan, DWARF 3) and its unit tests.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export CC CXX
cd "${SRC:-/mayhem}"

# 1+2) Project libraries (cimb_translator, extractor, libcorrect, wirehair, zstd) and the harnesses,
# all compiled with the sanitizer + debug flags. mayhem/fuzz/CMakeLists.txt pulls in upstream's own
# per-library CMakeLists (without the top-level LTO setting).
# Coverage-instrument the project code too (not just the harness): -fsanitize=fuzzer-no-link on every
# compile; at link time it also brings in the sancov callbacks for the -standalone binaries.
FUZZ_COMPILE=""
case "$LIB_FUZZING_ENGINE" in *-fsanitize=fuzzer*) FUZZ_COMPILE="-fsanitize=fuzzer-no-link" ;; esac
cmake -S mayhem/fuzz -B build-fuzz \
  -DCMAKE_BUILD_TYPE=None \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS $FUZZ_COMPILE $DEBUG_FLAGS -O1" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $FUZZ_COMPILE $DEBUG_FLAGS -O1" \
  -DFUZZ_ENGINE="$LIB_FUZZING_ENGINE" \
  -DSTANDALONE_MAIN="$STANDALONE_FUZZ_MAIN" \
  -DLSAN_OFF="$PWD/mayhem/lsan_off.cc"
cmake --build build-fuzz -j"$MAYHEM_JOBS"
for t in fuzz_decode_nodeskew fuzz_decode_extract fuzz_fountain_decode fuzz_scan_extract_decode fuzz_encode_roundtrip; do
  cp -f "build-fuzz/$t" "/mayhem/$t"
  cp -f "build-fuzz/$t-standalone" "/mayhem/$t-standalone"
done

# 3) Upstream unit tests (catch), normal flags, upstream's own top-level CMake build.
#    All nine suites; several read images from the `samples` git submodule, which the CI checkout
#    fetches (`submodules: recursive`) and COPY brings into the image. cimbar_js_test links glfw/GLES.
cmake -S . -B build-tests -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build build-tests -j"$MAYHEM_JOBS" --target \
  bit_file_test chromatic_adaptation_test cimb_translator_test compression_test fountain_test image_hash_test \
  encoder_test extractor_test cimbar_js_test cimbar
# Upstream CI's "Usage test" (test/py, run by mayhem/test.sh) runs the installed CLI from <src>/dist/bin
# (upstream's install prefix; dist/ is gitignored, so it is recreated here on every build).
mkdir -p dist/bin
cp -f build-tests/build/src/exe/cimbar/cimbar dist/bin/cimbar
