#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
IMAGE="$BUILD_DIR/ZXFusion.img"
EFI_APP="$BUILD_DIR/esp/EFI/BOOT/BOOTX64.EFI"
KERNEL_BIN="$BUILD_DIR/KERNEL.BIN"
APP_HELLO="$BUILD_DIR/HELLO.ELF"
APP_BASIC="$BUILD_DIR/BASIC.ELF"
APP_DRAW="$BUILD_DIR/DRAW.ELF"
APP_ZXFM="$BUILD_DIR/ZXFM.ELF"
APP_PROTECT="$BUILD_DIR/PROTECT.ELF"
HISTORY_FILE="$BUILD_DIR/SHELL.HST"
PARTITION_OFFSET_SECTORS=2048
PARTITION_SIZE_SECTORS=245760
PARTITION_SIZE_BLOCKS=122880
IMAGE_PARTITION="${IMAGE}@@$((PARTITION_OFFSET_SECTORS * 512))"

for tool in sfdisk mkfs.fat mmd mcopy; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required image tool is missing: $tool" >&2
    exit 1
  fi
done

if [[ ! -f "$EFI_APP" || ! -f "$KERNEL_BIN" || ! -f "$APP_HELLO" || ! -f "$APP_BASIC" || ! -f "$APP_DRAW" || ! -f "$APP_ZXFM" || ! -f "$APP_PROTECT" ]]; then
  echo "UEFI loader, kernel or native app images not found; run 'make image' first." >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"
# Keep the on-disk command history when rebuilding the boot image. The image is
# the authoritative copy because the kernel writes each accepted command there.
if [[ -f "$IMAGE" ]]; then
  if mcopy -o -i "$IMAGE_PARTITION" ::/SHELL.HST "$HISTORY_FILE".previous 2>/dev/null; then
    mv -f "$HISTORY_FILE".previous "$HISTORY_FILE"
  else
    rm -f "$HISTORY_FILE".previous
  fi
  if mcopy -o -i "$IMAGE_PARTITION" ::/APPS/PROGRAM.BAS "$BUILD_DIR/PROGRAM.BAS".previous 2>/dev/null; then
    mv -f "$BUILD_DIR/PROGRAM.BAS".previous "$BUILD_DIR/PROGRAM.BAS"
  else
    rm -f "$BUILD_DIR/PROGRAM.BAS".previous
  fi
  if mcopy -o -i "$IMAGE_PARTITION" ::/APPS/GOLFCRS.DAT "$BUILD_DIR/GOLFCRS.DAT".previous 2>/dev/null ||
     mcopy -o -i "$IMAGE_PARTITION" ::/APPS/GOLFCOURSE.DAT "$BUILD_DIR/GOLFCRS.DAT".previous 2>/dev/null; then
    mv -f "$BUILD_DIR/GOLFCRS.DAT".previous "$BUILD_DIR/GOLFCRS.DAT"
  else
    rm -f "$BUILD_DIR/GOLFCRS.DAT".previous
  fi
  if mcopy -o -i "$IMAGE_PARTITION" ::/APPS/BASICDAT.DAT "$BUILD_DIR/BASICDAT.DAT".previous 2>/dev/null; then
    mv -f "$BUILD_DIR/BASICDAT.DAT".previous "$BUILD_DIR/BASICDAT.DAT"
  else
    rm -f "$BUILD_DIR/BASICDAT.DAT".previous
  fi
fi
if [[ ! -f "$HISTORY_FILE" || "$(stat -c '%s' "$HISTORY_FILE")" -ne 4096 ]]; then
  truncate -s 4096 "$HISTORY_FILE"
fi
if [[ ! -f "$BUILD_DIR/PROGRAM.BAS" || "$(stat -c '%s' "$BUILD_DIR/PROGRAM.BAS")" -gt 32768 ||
      "$(od -An -N1 -tu1 "$BUILD_DIR/PROGRAM.BAS" | tr -d '[:space:]')" == "0" ]]; then
  cp "$ROOT_DIR/vdisk/DEMO.BAS" "$BUILD_DIR/PROGRAM.BAS"
fi
truncate -s 32768 "$BUILD_DIR/PROGRAM.BAS"
python3 - "$BUILD_DIR/GOLFCRS.DAT" <<'PY'
import pathlib
import sys

path = pathlib.Path(sys.argv[1])
data = path.read_bytes() if path.exists() else b""
valid = (
    len(data) == 16384
    and data[:6] == b"ZXDA\x01\x02"
    and data[6:10] == b"\x1e\x00\x32\x00"
)
if not valid:
    # BASIC DIM f(30,50) stores exactly 30 x 50 signed 64-bit values.
    # A zero-filled field is a playable empty course; the 16 KiB file matches
    # the fixed DATA-array format used by BASIC SAVE/LOAD.
    header = b"ZXDA\x01\x02\x1e\x00\x32\x00" + bytes(6)
    payload = bytes(30 * 50 * 8)
    path.write_bytes(header + payload + bytes(16384 - len(header) - len(payload)))
PY
if [[ ! -f "$BUILD_DIR/BASICDAT.DAT" || "$(stat -c '%s' "$BUILD_DIR/BASICDAT.DAT")" -ne 16384 ]]; then
  truncate -s 16384 "$BUILD_DIR/BASICDAT.DAT"
fi
rm -f "$IMAGE"
truncate -s 128M "$IMAGE"
printf 'label: gpt\n,120M,U\n' | sfdisk "$IMAGE" >/dev/null
mkfs.fat -F 16 -h "$PARTITION_OFFSET_SECTORS" \
  --offset="$PARTITION_OFFSET_SECTORS" -n ZX_FUSION \
  "$IMAGE" "$PARTITION_SIZE_BLOCKS" >/dev/null

mmd -i "$IMAGE_PARTITION" ::/EFI
mmd -i "$IMAGE_PARTITION" ::/EFI/BOOT
mmd -i "$IMAGE_PARTITION" ::/APPS
mmd -i "$IMAGE_PARTITION" ::/APPS/DELTEST
mmd -i "$IMAGE_PARTITION" ::/APPS/DELTEST/EMPTY
mmd -i "$IMAGE_PARTITION" ::/APPS/DELTEST/FULL
mcopy -o -i "$IMAGE_PARTITION" "$EFI_APP" ::/EFI/BOOT/BOOTX64.EFI
mcopy -o -i "$IMAGE_PARTITION" "$KERNEL_BIN" ::/KERNEL.BIN
mcopy -o -i "$IMAGE_PARTITION" "$APP_HELLO" ::/APPS/HELLO.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_BASIC" ::/APPS/BASIC.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_DRAW" ::/APPS/DRAW.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_ZXFM" ::/APPS/ZXFM.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PROTECT" ::/APPS/PROTECT.ELF
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/DELETE.ME" ::/APPS/DELTEST/DELETE.ME
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY1.TXT" ::/APPS/DELTEST/COPY1.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY2.TXT" ::/APPS/DELTEST/COPY2.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/KEEP.TXT" ::/APPS/DELTEST/FULL/KEEP.TXT
mcopy -o -i "$IMAGE_PARTITION" "$HISTORY_FILE" ::/SHELL.HST
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/PROGRAM.BAS" ::/APPS/PROGRAM.BAS
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/GOLFCRS.DAT" ::/APPS/GOLFCRS.DAT
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/BASICDAT.DAT" ::/APPS/BASICDAT.DAT
echo "Created bootable UEFI image: $IMAGE"
