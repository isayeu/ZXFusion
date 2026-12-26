#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
IMAGE="${ZXFUSION_IMAGE:-$BUILD_DIR/ZXFusion.img}"
HOME_IMAGE="${ZXFUSION_HOME_IMAGE:-${IMAGE%.img}.home.img}"
EFI_APP="$BUILD_DIR/esp/EFI/BOOT/BOOTX64.EFI"
KERNEL_BIN="$BUILD_DIR/KERNEL.BIN"
KERNEL_VARIANT_COUNT=32
APP_HELLO="$BUILD_DIR/HELLO.ELF"
APP_BASIC="$BUILD_DIR/BASIC.ELF"
APP_DRAW="$BUILD_DIR/DRAW.ELF"
APP_ZXFM="$BUILD_DIR/ZXFM.ELF"
APP_PROTECT="$BUILD_DIR/PROTECT.ELF"
APP_PROCESS_DEMO="$BUILD_DIR/PROCS.ELF"
APP_SSHD="$BUILD_DIR/SSHD.ELF"
APP_USHELL="$BUILD_DIR/USHELL.ELF"
APP_ZX48="$BUILD_DIR/ZX48.ELF"
APP_PLAYWAV="$BUILD_DIR/PLAYWAV.ELF"
APP_ARGS="$BUILD_DIR/ARGS.ELF"
APP_SLOTS="$BUILD_DIR/SLOTS.ELF"
APP_WAITTEST="$BUILD_DIR/WAITTEST.ELF"
APP_PRIOTEST="$BUILD_DIR/PRIOTEST.ELF"
APP_PTYTEST="$BUILD_DIR/PTYTEST.ELF"
APP_HEAPTEST="$BUILD_DIR/HEAPTEST.ELF"
APP_IPCTEST="$BUILD_DIR/IPCTEST.ELF"
APP_PIPETEST="$BUILD_DIR/PIPETEST.ELF"
APP_SHMTEST="$BUILD_DIR/SHMTEST.ELF"
APP_CAPTEST="$BUILD_DIR/CAPTEST.ELF"
APP_RTTEST="$BUILD_DIR/RTTEST.ELF"
APP_XFRTEST="$BUILD_DIR/XFRTEST.ELF"
APP_AUDTEST="$BUILD_DIR/AUDTEST.ELF"
APP_ASLRTEST="$BUILD_DIR/ASLRTEST.ELF"
APP_SSPTEST="$BUILD_DIR/SSPTEST.ELF"
HISTORY_FILE="$BUILD_DIR/SHELL.HST"
HISTORY_FILE_2="$BUILD_DIR/SHELL2.HST"
HISTORY_FILE_3="$BUILD_DIR/SHELL3.HST"
SSHD_LOG_FILE="$BUILD_DIR/SSHD.LOG"
ZX48_LOG_FILE="$BUILD_DIR/ZX48.LOG"
NETWORK_CONFIG_FILE="$ROOT_DIR/etc/NETWORK.CFG"
PARTITION_OFFSET_SECTORS=2048
PARTITION_SIZE_SECTORS=245760
PARTITION_SIZE_BLOCKS=122880
IMAGE_PARTITION="${IMAGE}@@$((PARTITION_OFFSET_SECTORS * 512))"
PARTITION_IMAGE="$BUILD_DIR/ZXFusion-fat16.img"

for tool in sfdisk mkfs.fat mmd mcopy flock; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required image tool is missing: $tool" >&2
    exit 1
  fi
done

if [[ ! -f "$EFI_APP" || ! -f "$KERNEL_BIN" || ! -f "$APP_HELLO" || ! -f "$APP_BASIC" || ! -f "$APP_DRAW" || ! -f "$APP_ZXFM" || ! -f "$APP_PROTECT" || ! -f "$APP_PROCESS_DEMO" || ! -f "$APP_SSHD" || ! -f "$APP_ZX48" || ! -f "$APP_PLAYWAV" || ! -f "$APP_ARGS" || ! -f "$APP_SLOTS" || ! -f "$APP_WAITTEST" || ! -f "$APP_PRIOTEST" || ! -f "$APP_PTYTEST" || ! -f "$APP_HEAPTEST" || ! -f "$APP_IPCTEST" || ! -f "$APP_PIPETEST" || ! -f "$APP_SHMTEST" || ! -f "$APP_CAPTEST" || ! -f "$APP_RTTEST" || ! -f "$APP_XFRTEST" || ! -f "$APP_AUDTEST" || ! -f "$APP_ASLRTEST" || ! -f "$APP_SSPTEST" || ! -f "$NETWORK_CONFIG_FILE" ]]; then
  echo "UEFI loader, kernel or native app images not found; run 'make image' first." >&2
  exit 1
fi
for ((i=1; i<KERNEL_VARIANT_COUNT; ++i)); do
    if [[ ! -f "$BUILD_DIR/KERNEL$i.BIN" ]]; then
        echo "Missing kernel KASLR variant: $BUILD_DIR/KERNEL$i.BIN" >&2
        exit 1
    fi
done

mkdir -p "$BUILD_DIR" "$(dirname -- "$IMAGE")"
# Shared staging files require one image builder at a time.
exec 8>"$BUILD_DIR/image-build.lock"
flock -n 8 || { echo 'Another image build is running.' >&2; exit 1; }
command -v fuser >/dev/null || { echo 'Required tool is missing: fuser' >&2; exit 1; }
if [[ ( -e "$IMAGE" || -L "$IMAGE" ) && ! -f "$IMAGE" ]]; then
  echo "System image path is not a regular file: $IMAGE" >&2; exit 1
fi
if [[ -f "$IMAGE" ]] && fuser -s "$IMAGE"; then
  echo "Stop the VM before rebuilding: $IMAGE" >&2; exit 1
fi
if [[ -f "$IMAGE" ]]; then
  bash "$ROOT_DIR/scripts/prepare-home.sh" "$IMAGE" "$HOME_IMAGE"
fi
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
  preserve_file "$HISTORY_FILE_2" /VAR/LOG/SHELL2.HST || true
  preserve_file "$HISTORY_FILE_3" /VAR/LOG/SHELL3.HST || true
  preserve_file "$SSHD_LOG_FILE" /VAR/LOG/SSHD.LOG || true
  preserve_file "$ZX48_LOG_FILE" /VAR/LOG/ZX48.LOG || true
  preserve_file "$BUILD_DIR/PROGRAM.BAS" /HOME/PROGRAM.BAS /APPS/PROGRAM.BAS || true
  preserve_file "$BUILD_DIR/GOLFCRS.DAT" /HOME/GOLFCRS.DAT /APPS/GOLFCRS.DAT /APPS/GOLFCOURSE.DAT || true
  preserve_file "$BUILD_DIR/BASICDAT.DAT" /HOME/BASICDAT.DAT /APPS/BASICDAT.DAT || true
  preserve_file "$BUILD_DIR/SSHD.HOSTKEY" /ETC/SSH/HOSTKEY || true
  if [[ -z "${ZXFUSION_SSH_PUBLIC_KEYS+x}" && -z "${ZXFUSION_SSH_PUBLIC_KEY+x}" ]]; then
    preserve_file "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" /ETC/SSH/AUTHKEYS || true
    if [[ ! -f "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" ]]; then
      preserve_file "$BUILD_DIR/SSHD.AUTHORIZED_KEY" /ETC/SSH/AUTHKEY /ETC/SSH/AUTHORIZED_KEY || true
      if [[ -f "$BUILD_DIR/SSHD.AUTHORIZED_KEY" ]]; then
        cp "$BUILD_DIR/SSHD.AUTHORIZED_KEY" "$BUILD_DIR/SSHD.AUTHORIZED_KEYS"
      fi
    fi
  fi
  if [[ -z "${ZXFUSION_SSH_PASSWORD+x}" ]]; then
    preserve_file "$BUILD_DIR/SSHD.PASSWORD" /ETC/SSH/PASSWORD || true
  fi
fi
if [[ -n "${ZXFUSION_SSH_PUBLIC_KEYS+x}" || -n "${ZXFUSION_SSH_PUBLIC_KEY+x}" ]]; then
  if [[ -n "${ZXFUSION_SSH_PUBLIC_KEYS+x}" ]]; then
    SSH_PUBLIC_KEYS_INPUT="$ZXFUSION_SSH_PUBLIC_KEYS"
  else
    SSH_PUBLIC_KEYS_INPUT="$ZXFUSION_SSH_PUBLIC_KEY"
  fi
  python3 - "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" "$BUILD_DIR/SSHD.AUTHORIZED_KEY" "$SSH_PUBLIC_KEYS_INPUT" <<'PY'
import base64
import pathlib
import struct
import sys

keys = []
for line_number, line in enumerate(sys.argv[3].splitlines(), 1):
    line = line.strip()
    if not line or line.startswith("#"):
        continue
    fields = line.split()
    if len(fields) < 2 or fields[0] != "ssh-ed25519":
        raise SystemExit(f"authorized key line {line_number} must be an OpenSSH ssh-ed25519 .pub line")
    try:
        blob = base64.b64decode(fields[1], validate=True)
    except Exception as exc:
        raise SystemExit(f"invalid base64 on authorized key line {line_number}: {exc}")
    if len(blob) < 4:
        raise SystemExit(f"invalid Ed25519 key blob on line {line_number}")
    algorithm_size = struct.unpack_from(">I", blob, 0)[0]
    offset = 4 + algorithm_size
    if offset + 4 > len(blob) or blob[4:offset] != b"ssh-ed25519":
        raise SystemExit(f"key blob algorithm mismatch on authorized key line {line_number}")
    key_size = struct.unpack_from(">I", blob, offset)[0]
    offset += 4
    if key_size != 32 or offset + key_size != len(blob):
        raise SystemExit(f"Ed25519 key on line {line_number} must contain exactly 32 key bytes")
    key = blob[offset:]
    if key not in keys:
        keys.append(key)
if len(keys) > 16:
    raise SystemExit("ZX Fusion supports at most 16 authorized Ed25519 keys")
keys_path = pathlib.Path(sys.argv[1])
single_path = pathlib.Path(sys.argv[2])
if keys:
    keys_path.write_bytes(b"".join(keys))
    single_path.write_bytes(keys[0])
else:
    keys_path.unlink(missing_ok=True)
    single_path.unlink(missing_ok=True)
PY
fi
if [[ -f "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" ]]; then
  python3 - "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" "$BUILD_DIR/SSHD.AUTHORIZED_KEY" <<'PY'
import pathlib
import sys

data = pathlib.Path(sys.argv[1]).read_bytes()
if not data or len(data) % 32 or len(data) > 16 * 32:
    raise SystemExit("SSHD authorized key list must contain 1 to 16 raw 32-byte Ed25519 keys")
pathlib.Path(sys.argv[2]).write_bytes(data[:32])
PY
else
  rm -f "$BUILD_DIR/SSHD.AUTHORIZED_KEY"
fi
if [[ ! -f "$BUILD_DIR/SSHD.HOSTKEY" || "$(stat -c '%s' "$BUILD_DIR/SSHD.HOSTKEY")" -ne 32 ]]; then
  truncate -s 32 "$BUILD_DIR/SSHD.HOSTKEY"
fi
if [[ -n "${ZXFUSION_SSH_PASSWORD+x}" ]]; then
  python3 - "$BUILD_DIR/SSHD.PASSWORD" "$ZXFUSION_SSH_PASSWORD" <<'PY'
import pathlib
import sys

password = sys.argv[2].encode("ascii")
if not 1 <= len(password) <= 31 or any(byte < 32 or byte > 126 for byte in password):
    raise SystemExit("ZXFUSION_SSH_PASSWORD must be 1..31 printable ASCII bytes")
pathlib.Path(sys.argv[1]).write_bytes(password + bytes(64 - len(password)))
PY
elif [[ ! -f "$BUILD_DIR/SSHD.PASSWORD" || "$(stat -c '%s' "$BUILD_DIR/SSHD.PASSWORD")" -ne 64 ]]; then
  printf 'zx' > "$BUILD_DIR/SSHD.PASSWORD"
  truncate -s 64 "$BUILD_DIR/SSHD.PASSWORD"
fi
for history_file in "$HISTORY_FILE" "$HISTORY_FILE_2" "$HISTORY_FILE_3"; do
  if [[ ! -f "$history_file" || "$(stat -c '%s' "$history_file")" -ne 4096 ]]; then
    truncate -s 4096 "$history_file"
  fi
done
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
IMAGE_TARGET="$IMAGE"
IMAGE="$(mktemp "${IMAGE_TARGET}.build.XXXXXX")"
trap 'rm -f -- "$IMAGE"' EXIT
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
mmd -i "$IMAGE_PARTITION" ::/ETC/SSH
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
mcopy -o -i "$IMAGE_PARTITION" "$APP_USHELL" ::/USR/BIN/USHELL.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_ZX48" ::/USR/BIN/ZX48.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PLAYWAV" ::/USR/BIN/PLAYWAV.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_ARGS" ::/USR/BIN/ARGS.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_SLOTS" ::/USR/BIN/SLOTS.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_WAITTEST" ::/USR/BIN/WAITTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PRIOTEST" ::/USR/BIN/PRIOTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PTYTEST" ::/USR/BIN/PTYTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_HEAPTEST" ::/USR/BIN/HEAPTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_IPCTEST" ::/USR/BIN/IPCTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_PIPETEST" ::/USR/BIN/PIPETEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_SHMTEST" ::/USR/BIN/SHMTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_CAPTEST" ::/USR/BIN/CAPTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_RTTEST" ::/USR/BIN/RTTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_XFRTEST" ::/USR/BIN/XFRTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_AUDTEST" ::/USR/BIN/AUDTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_ASLRTEST" ::/USR/BIN/ASLRTEST.ELF
mcopy -o -i "$IMAGE_PARTITION" "$APP_SSPTEST" ::/USR/BIN/SSPTEST.ELF
if [[ -f "$SSHD_LOG_FILE" ]]; then
  mcopy -o -i "$IMAGE_PARTITION" "$SSHD_LOG_FILE" ::/VAR/LOG/SSHD.LOG
fi
if [[ -f "$ZX48_LOG_FILE" ]]; then
  mcopy -o -i "$IMAGE_PARTITION" "$ZX48_LOG_FILE" ::/VAR/LOG/ZX48.LOG
fi
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/SSHD.HOSTKEY" ::/ETC/SSH/HOSTKEY
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/SSHD.PASSWORD" ::/ETC/SSH/PASSWORD
if [[ -f "$BUILD_DIR/SSHD.AUTHORIZED_KEY" ]]; then
  mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/SSHD.AUTHORIZED_KEY" ::/ETC/SSH/AUTHKEY
fi
if [[ -f "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" ]]; then
  mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/SSHD.AUTHORIZED_KEYS" ::/ETC/SSH/AUTHKEYS
fi
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/DELETE.ME" ::/VAR/LIB/ZXFM/DELTEST/DELETE.ME
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY1.TXT" ::/VAR/LIB/ZXFM/DELTEST/COPY1.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/COPY2.TXT" ::/VAR/LIB/ZXFM/DELTEST/COPY2.TXT
mcopy -o -i "$IMAGE_PARTITION" "$ROOT_DIR/tests/fixtures/zxfm/KEEP.TXT" ::/VAR/LIB/ZXFM/DELTEST/FULL/KEEP.TXT
mcopy -o -i "$IMAGE_PARTITION" "$NETWORK_CONFIG_FILE" ::/ETC/NETWORK.CFG
mcopy -o -i "$IMAGE_PARTITION" "$HISTORY_FILE" ::/VAR/LOG/SHELL.HST
mcopy -o -i "$IMAGE_PARTITION" "$HISTORY_FILE_2" ::/VAR/LOG/SHELL2.HST
mcopy -o -i "$IMAGE_PARTITION" "$HISTORY_FILE_3" ::/VAR/LOG/SHELL3.HST
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/PROGRAM.BAS" ::/HOME/PROGRAM.BAS
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/GOLFCRS.DAT" ::/HOME/GOLFCRS.DAT
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/BASICDAT.DAT" ::/HOME/BASICDAT.DAT
printf 'ZXFUSION\n' > "$BUILD_DIR/HOSTNAME"
mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/HOSTNAME" ::/ETC/HOSTNAME
for ((i=1; i<KERNEL_VARIANT_COUNT; ++i)); do
    mcopy -o -i "$IMAGE_PARTITION" "$BUILD_DIR/KERNEL$i.BIN" "::/BOOT/KERNEL$i.BIN"
done
dd if="$PARTITION_IMAGE" of="$IMAGE" bs=512 seek="$PARTITION_OFFSET_SECTORS" \
  conv=notrunc status=none
echo "Created bootable UEFI image: $IMAGE"
if [[ ! -f "$HOME_IMAGE" ]]; then
  bash "$ROOT_DIR/scripts/prepare-home.sh" "$IMAGE" "$HOME_IMAGE" "${IMAGE_TARGET}.pre-home-migration"
fi
mv -f -- "$IMAGE" "$IMAGE_TARGET"
trap - EXIT
echo "System image: $IMAGE_TARGET; persistent HOME: $HOME_IMAGE"
