#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -lt 2 ]; then
  echo "Usage: $0 <sdk-package> <output-rootfs-dir>" >&2
  exit 2
fi

SDK_PKG="$1"
OUT_ROOT="$2"

if [ -x "${OUT_ROOT}/system/bin/linker64" ] && [ -f "${OUT_ROOT}/system/lib64/libc.so" ]; then
  echo "Using cached Bionic rootfs at ${OUT_ROOT}"
  exit 0
fi

SDK_ROOT="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/usr/local/lib/android/sdk}}"
SDKMANAGER="$(command -v sdkmanager || echo "${SDK_ROOT}/cmdline-tools/latest/bin/sdkmanager")"

yes | "$SDKMANAGER" --licenses >/dev/null || true
"$SDKMANAGER" --install "$SDK_PKG" >/dev/null

PKG_REL="$(echo "$SDK_PKG" | tr ';' '/')"
IMG="${SDK_ROOT}/${PKG_REL}/system.img"
if [ ! -f "$IMG" ]; then
  echo "system.img not found at $IMG" >&2
  exit 1
fi

MNT="$(mktemp -d)"
LOOP=""
RAW_IMG=""
cleanup() {
  sudo umount "$MNT" 2>/dev/null || true
  [ -n "$LOOP" ] && sudo losetup -d "$LOOP" 2>/dev/null || true
  [ -n "$RAW_IMG" ] && rm -f "$RAW_IMG" || true
  rmdir "$MNT" 2>/dev/null || true
}
trap cleanup EXIT

# Convert Android sparse image to raw image if needed
if file "$IMG" | grep -qi "Android sparse image"; then
  RAW_IMG="$(mktemp --suffix=.img)"
  simg2img "$IMG" "$RAW_IMG"
  TARGET_IMG="$RAW_IMG"
else
  TARGET_IMG="$IMG"
fi

if ! sudo mount -o loop,ro "$TARGET_IMG" "$MNT" 2>/dev/null; then
  LOOP="$(sudo losetup --partscan --find --show --read-only "$TARGET_IMG")"
  sudo mount -o ro "${LOOP}p1" "$MNT"
fi

if [ -f "${MNT}/system/bin/linker64" ]; then
  SYS_DIR="${MNT}/system"
else
  SYS_DIR="${MNT}"
fi

mkdir -p "${OUT_ROOT}/system/bin" "${OUT_ROOT}/system/lib64"
cp -L "${SYS_DIR}/bin/linker64" "${OUT_ROOT}/system/bin/linker64"
cp -L "${SYS_DIR}/lib64/libc.so" "${OUT_ROOT}/system/lib64/libc.so"
cp -L "${SYS_DIR}/lib64/libm.so" "${OUT_ROOT}/system/lib64/libm.so"
cp -L "${SYS_DIR}/lib64/libdl.so" "${OUT_ROOT}/system/lib64/libdl.so"
chmod +x "${OUT_ROOT}/system/bin/linker64"

echo "Extracted Bionic rootfs to ${OUT_ROOT}:"
ls -lh "${OUT_ROOT}/system/bin/linker64" "${OUT_ROOT}/system/lib64/"
