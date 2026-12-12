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
APP_PROCESS_DEMO="$BUILD_DIR/PROCS.ELF"
APP_SSHD="$BUILD_DIR/SSHD.ELF"
HISTORY_FILE="$BUILD_DIR/SHELL.HST"
PARTITION_OFFSET_SECTORS=2048
PARTITION_SIZE_SECTORS=245760
PARTITION_SIZE_BLOCKS=122880
IMAGE_PARTITION="${IMAGE}@@$((PARTITION_OFFSET_SECTORS * 512))"
PARTITION_IMAGE="$BUILD_DIR/ZXFusion-fat16.img"

for tool in sfdisk mkfs.fat mmd mcopy; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required image tool is missing: $tool" >&2
    exit 1
  fi
done

if [[ ! -f "$EFI_APP" || ! -f "$KERNEL_BIN" || ! -f "$APP_HELLO" || ! -f "$APP_BASIC" || ! -f "$APP_DRAW" || ! -f "$APP_ZXFM" || ! -f "$APP_PROTECT" || ! -f "$APP_PROCESS_DEMO" || ! -f "$APP_SSHD" ]]; then
  echo "UEFI loader, kernel or native app images not found; run 'make image' first." >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"
# Migrate persistent files from either the new hierarchy or the previous layout.
preserve_file() {
  local destination="$1"
  shift
  local candidate
  for candidate in "$@"; do
    if mcopy -o -i "$IMAGE_PARTITION" "::$candidate" "$destination".previous 2>/dev/null; then
      mv -f "$destination".previous "$destination"
      return 0
    fi
  done
  rm -f "$destination".previous
  return 1
}
if [[ -f "$IMAGE" ]]; then
  preserve_file "$HISTORY_FILE" /VAR/LOG/SHELL.HST /SHELL.HST || true
  preserve_file "$BUILD_DIR/PROGRAM.BAS" /HOME/PROGRAM.BAS /APPS/PROGRAM.BAS || true
  preserve_file "$BUILD_DIR/GOLFCRS.DAT" /HOME/GOLFCRS.DAT /APPS/GOLFCRS.DAT /APPS/GOLFCOURSE.DAT || true
  preserve_file "$BUILD_DIR/BASICDAT.DAT" /HOME/BASICDAT.DAT /APPS/BASICDAT.DAT || true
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
rm -f "$PARTITION_IMAGE"
truncate -s "$((PARTITION_SIZE_SECTORS * 512))" "$PARTITION_IMAGE"
mkfs.fat -F 16 -h "$PARTITION_OFFSET_SECTORS" -n ZX_FUSION \
  "$PARTITION_IMAGE" >/dev/null
IMAGE_PARTITION="$PARTITION_IMAGE"

mmd -i "$IMAGE_PARTITION" ::/EFI
mmd -i "$IMAGE_PARTITION" ::/EFI/BOOT
mmd -i "$IMAGE_PARTITION" ::/BOOT
mmd -i "$IMAGE_PARTITION" ::/USR
mmd -i "$IMAGE_PARTITION" ::/USR/BIN
mmd -i "$IMAGE_PARTITION" ::/ETC
mmd -i "$IMAGE_PARTITION" ::/HOME
mmd -i "$IMAGE_PARTITION" ::/MNT
mmd -i "$IMAGE_PARTITION" ::/TMP
mmd -i "$IMAGE_PARTITION" ::/VAR
mmd -i "$IMAGE_PARTITION" ::/VAR/LOG
mmd -i "$IMAGE_PARTITION" ::/VAR/LIB
mmd -i "$IMAGE_PARTITION" ::/VAR/LIB/ZXFM
mmd -i "$IMAGE_PARTITION" ::/VAR/LIB/ZXFM/DELTEST
mmd -i "$IMAGE_PARTITION" ::/VAR/LIB/ZXFM/DELTEST/EMPTY
mmd -i "$IMAGE_PARTITION" ::/VAR/LIB/ZXFM/DELTEST/FULL
mcopy -o -i "$IMAGE_PARTITION" "$EFI_APP" ::/EFI/BOOT/BOOTX64.EFI
mcopy -o -i "$IMAGE_PARTITION" "$KERNEL_BIN" ::/BOOT/KERNEL.BIN
mcopy -o -i "$IMAGE_PARTITION" "$APP_HELLO" ::/USR/BIN/HELLO.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_BASIC" ::/USR/BIN/BASIC.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_DRAW" ::/USR/BIN/DRAW.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_ZXFM" ::/USR/BIN/ZXFM.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PROTECT" ::/USR/BIN/PROTECT.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PROCESS_DEMO" ::/USR/BIN/PROCS.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_SSHD" ::/USR/BIN/SSHD.ELF
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/DELETE.ME" ::/VAR/LIB/ZXFM/DELTEST/DELETE.ME
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY1.TXT" ::/VAR/LIB/ZXFM/DELTEST/COPY1.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY2.TXT" ::/VAR/LIB/ZXFM/DELTEST/COPY2.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/KEEP.TXT" ::/VAR/LIB/ZXFM/DELTEST/FULL/KEEP.TXT
mcopy -o -i "$IMAGE_PARTITION" "$HISTORY_FILE" ::/VAR/LOG/SHELL.HST
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/PROGRAM.BAS" ::/HOME/PROGRAM.BAS
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/GOLFCRS.DAT" ::/HOME/GOLFCRS.DAT
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/BASICDAT.DAT" ::/HOME/BASICDAT.DAT
printf 'ZXFUSION\n' > "$BUILD_DIR/HOSTNAME"
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/HOSTNAME" ::/ETC/HOSTNAME
dd if="$PARTITION_IMAGE" of="$IMAGE" bs=512 seek="$PARTITION_OFFSET_SECTORS" \
  conv=notrunc status=none
echo "Created bootable UEFI image: $IMAGE"
