#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -lt 3 ]; then
  echo "Usage: $0 <build-dir> <rounds> <output-file>" >&2
  exit 2
fi

BUILD_DIR="$1"
ROUNDS="$2"
OUT_FILE="$3"
DEVICE_DIR="/data/local/tmp/asjit_bench"

mkdir -p "$(dirname "$OUT_FILE")"

adb shell "rm -rf '$DEVICE_DIR' && mkdir -p '$DEVICE_DIR'"
adb push "${BUILD_DIR}/libasjit.so" "${DEVICE_DIR}/libasjit.so" >/dev/null
if [ -f "${BUILD_DIR}/libc++_shared.so" ]; then
  adb push "${BUILD_DIR}/libc++_shared.so" "${DEVICE_DIR}/libc++_shared.so" >/dev/null
fi
adb push "${BUILD_DIR}/tests/asjit_bench" "${DEVICE_DIR}/asjit_bench" >/dev/null
adb push "tests/benchmarks/scripts" "${DEVICE_DIR}/scripts" >/dev/null
adb shell "chmod +x '${DEVICE_DIR}/asjit_bench'"

adb shell "LD_LIBRARY_PATH='${DEVICE_DIR}' '${DEVICE_DIR}/asjit_bench' --suite all --rounds '${ROUNDS}' --scripts-dir '${DEVICE_DIR}/scripts'" \
  | tr -d '\r' \
  | tee "$OUT_FILE"
