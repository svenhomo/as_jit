#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -lt 1 ]; then
  echo "Usage: $0 <host-executable> [args...]" >&2
  exit 2
fi

DEVICE_DIR="${ASJIT_ADB_DIR:-/data/local/tmp/asjit}"
HOST_SCRIPTS_DIR="${ASJIT_HOST_SCRIPTS_DIR:-}"

HOST_EXE="$1"
shift
EXE_NAME="$(basename "$HOST_EXE")"
REMOTE_EXE="${DEVICE_DIR}/${EXE_NAME}"

adb push -p "$HOST_EXE" "$REMOTE_EXE" >/dev/null
adb shell "chmod +x '$REMOTE_EXE'"

REMOTE_ARGS=()
for arg in "$@"; do
  if [ -n "$HOST_SCRIPTS_DIR" ] && [[ "$arg" == "$HOST_SCRIPTS_DIR"* ]]; then
    suffix="${arg#"$HOST_SCRIPTS_DIR"}"
    REMOTE_ARGS+=("${DEVICE_DIR}/scripts${suffix}")
  else
    REMOTE_ARGS+=("$arg")
  fi
done

CMD="LD_LIBRARY_PATH='${DEVICE_DIR}' '${REMOTE_EXE}'"
for arg in "${REMOTE_ARGS[@]}"; do
  CMD+=" '$(printf "%s" "$arg" | sed "s/'/'\\\\''/g")'"
done

adb shell "$CMD"
