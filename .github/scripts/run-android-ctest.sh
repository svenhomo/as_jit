#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -lt 1 ]; then
  echo "Usage: $0 <build-dir>" >&2
  exit 2
fi

BUILD_DIR="$1"
export ASJIT_ADB_DIR="/data/local/tmp/asjit"
export ASJIT_HOST_SCRIPTS_DIR="$PWD/tests/scripts"

adb shell "rm -rf '$ASJIT_ADB_DIR' && mkdir -p '$ASJIT_ADB_DIR'"
adb push "${BUILD_DIR}/libasjit.so" "${ASJIT_ADB_DIR}/libasjit.so"
if [ -f "${BUILD_DIR}/libc++_shared.so" ]; then
  adb push "${BUILD_DIR}/libc++_shared.so" "${ASJIT_ADB_DIR}/libc++_shared.so"
fi
adb push "${ASJIT_HOST_SCRIPTS_DIR}" "${ASJIT_ADB_DIR}/scripts"

ctest --test-dir "${BUILD_DIR}" --output-on-failure
