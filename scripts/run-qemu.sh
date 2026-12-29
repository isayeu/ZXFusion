#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
VDISK_DIR="${ZXFUSION_VDISK_DIR:-$ROOT_DIR/vdisk}"
if [[ -n "${ZXFUSION_VDISK_DIR:-}" ]]; then
  EXTERNAL_VDISK_DIR="${ZXFUSION_EXTERNAL_VDISK_DIR:-}"
else
  CORPUS_DIR="${ZXFUSION_CORPUS_DIR:-$ROOT_DIR/external}"
  if [[ "$CORPUS_DIR" != /* ]]; then
    CORPUS_DIR="$ROOT_DIR/$CORPUS_DIR"
  fi
  EXTERNAL_VDISK_DIR="${ZXFUSION_EXTERNAL_VDISK_DIR:-$CORPUS_DIR/vdisk}"
fi
OVMF_CODE="${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}"
OVMF_VARS_TEMPLATE="${OVMF_VARS_TEMPLATE:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}"
OVMF_VARS="$BUILD_DIR/OVMF_VARS.4m.fd"
SERIAL_LOG="${ZXFUSION_SERIAL_LOG:-$BUILD_DIR/qemu-serial.log}"
DEBUG_LOG="${ZXFUSION_DEBUG_LOG:-$BUILD_DIR/qemu-debug.log}"
QMP_SOCKET="${ZXFUSION_QMP_SOCKET:-$BUILD_DIR/qmp.sock}"
PCSPK_AUDIO_DRIVER="${ZXFUSION_AUDIO_DRIVER:-pa}"
PCM_DEVICE="${ZXFUSION_PCM_DEVICE:-ac97}"
AUDIO_WAV_PATH="${ZXFUSION_AUDIO_WAV:-$BUILD_DIR/qemu-audio.wav}"
SSH_HOST_PORT="${ZXFUSION_SSH_HOST_PORT:-2322}"
NET_HOST_PORT="${ZXFUSION_NET_HOST_PORT:-2307}"
SSH_REMOTE_HOST_PORT="${ZXFUSION_SSH_REMOTE_HOST_PORT:-24443}"
SSH_REMOTE_DYNAMIC_HOST_PORT="${ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT:-24444}"

for port_name in SSH_HOST_PORT NET_HOST_PORT SSH_REMOTE_HOST_PORT SSH_REMOTE_DYNAMIC_HOST_PORT; do
  port_value="${!port_name}"
  if [[ ! "$port_value" =~ ^[0-9]+$ ]] || (( 10#$port_value < 1 || 10#$port_value > 65535 )); then
    echo "ZXFUSION_${port_name} must be a port from 1 to 65535." >&2
    exit 2
  fi
done

case "$PCSPK_AUDIO_DRIVER" in
  pa|pipewire|alsa|sdl|none|wav) ;;
  *) echo "Unsupported ZXFUSION_AUDIO_DRIVER: $PCSPK_AUDIO_DRIVER (use pa, pipewire, alsa, sdl, wav, or none)." >&2; exit 2 ;;
esac
case "$PCM_DEVICE" in
  none|ac97) ;;
  *) echo "Unsupported ZXFUSION_PCM_DEVICE: $PCM_DEVICE (use none or ac97)." >&2; exit 2 ;;
esac

if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
  echo "qemu-system-x86_64 is not installed." >&2
  exit 1
fi

if [[ ! -r "$OVMF_CODE" || ! -r "$OVMF_VARS_TEMPLATE" ]]; then
  echo "OVMF firmware files not found. Install edk2-ovmf or set OVMF_CODE and OVMF_VARS_TEMPLATE." >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"
if [[ -S "$QMP_SOCKET" ]]; then
  if python3 - "$QMP_SOCKET" <<'PY'
import socket
import sys

connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
connection.settimeout(0.25)
try:
    connection.connect(sys.argv[1])
except (ConnectionRefusedError, FileNotFoundError):
    raise SystemExit(1)
except OSError:
    # Fail closed if access is denied or the socket state is ambiguous.
    raise SystemExit(0)
else:
    raise SystemExit(0)
finally:
    connection.close()
PY
  then
    echo "QMP control socket is already active: $QMP_SOCKET" >&2
    exit 1
  fi
  rm -f -- "$QMP_SOCKET"
elif [[ -e "$QMP_SOCKET" || -L "$QMP_SOCKET" ]]; then
  echo "QMP socket path exists and is not a stale socket: $QMP_SOCKET" >&2
  exit 1
fi
QEMU_TMPDIR="${QEMU_TMPDIR:-$BUILD_DIR/tmp}"
mkdir -p "$QEMU_TMPDIR"
export TMPDIR="$QEMU_TMPDIR"
if [[ ! -f "$OVMF_VARS" ]]; then
  cp "$OVMF_VARS_TEMPLATE" "$OVMF_VARS"
fi

if [[ -r /dev/kvm && -w /dev/kvm ]]; then
  ACCEL="kvm"
  CPU="host"
else
  ACCEL="tcg"
  CPU="max"
fi

NET_EXTRA="${ZXFUSION_NET_EXTRA:-}"

QEMU_ARGS=(
  -machine "q35,accel=$ACCEL,pcspk-audiodev=pcspk"
  -cpu "$CPU"
  -smp "${ZXFUSION_SMP:-2}"
  -m 2048
  -drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODE"
  -drive "if=pflash,format=raw,file=$OVMF_VARS"
  -nic "user,model=e1000${NET_EXTRA},hostfwd=udp:127.0.0.1:${NET_HOST_PORT}-:2307,hostfwd=tcp:127.0.0.1:${NET_HOST_PORT}-:2307,hostfwd=tcp:127.0.0.1:${SSH_HOST_PORT}-:2322,hostfwd=tcp:127.0.0.1:${SSH_REMOTE_HOST_PORT}-:24443,hostfwd=tcp:127.0.0.1:${SSH_REMOTE_DYNAMIC_HOST_PORT}-:30000"
  -serial "file:$SERIAL_LOG"
  -debugcon "file:$DEBUG_LOG"
  -global isa-debugcon.iobase=0xe9
)

if [[ "$PCSPK_AUDIO_DRIVER" == "wav" ]]; then
  QEMU_ARGS+=(-audiodev "wav,id=pcspk,path=$AUDIO_WAV_PATH")
else
  QEMU_ARGS+=(-audiodev "$PCSPK_AUDIO_DRIVER,id=pcspk")
fi

if [[ "$PCM_DEVICE" == "ac97" ]]; then
  QEMU_ARGS+=(-device "ac97,audiodev=pcspk")
fi

QEMU_ARGS+=(-monitor none -qmp "unix:$QMP_SOCKET,server=on,wait=off")

if [[ -n "${ZXFUSION_QEMU_DEBUG:-}" ]]; then
  QEMU_ARGS+=(-d "$ZXFUSION_QEMU_DEBUG" -D "${ZXFUSION_QEMU_DEBUG_LOG:-$BUILD_DIR/qemu-internal.log}")
fi

if [[ "${HEADLESS:-0}" == "1" ]]; then
  QEMU_ARGS+=(-display none)
fi

if [[ $# -gt 1 ]]; then
  echo "Usage: $0 [disk-image]" >&2
  exit 2
fi

if [[ $# -eq 1 ]]; then
  BOOT_MEDIA="$1"
elif [[ -n "${ZXFUSION_IMAGE:-}" && -f "$ZXFUSION_IMAGE" ]]; then
  BOOT_MEDIA="$ZXFUSION_IMAGE"
elif [[ -f "$BUILD_DIR/ZXFusion.img" ]]; then
  BOOT_MEDIA="$BUILD_DIR/ZXFusion.img"
elif [[ -d "$BUILD_DIR/esp" ]]; then
  BOOT_MEDIA="$BUILD_DIR/esp"
else
  BOOT_MEDIA=""
fi

if [[ -d "$BOOT_MEDIA" ]]; then
  QEMU_ARGS+=(-drive "if=ide,format=raw,file=fat:rw:$(realpath -- "$BOOT_MEDIA")")
elif [[ -f "$BOOT_MEDIA" ]]; then
  QEMU_ARGS+=(-drive "if=ide,format=raw,file=$(realpath -- "$BOOT_MEDIA")")
elif [[ -n "$BOOT_MEDIA" ]]; then
  echo "Boot media not found: $BOOT_MEDIA" >&2
  exit 1
fi

# IDE disks cannot be attached read-only in this QEMU configuration. Build a
# disposable FAT16 snapshot from the host folder for each run: guest writes, if
# any, affect only this temporary image and are discarded on the next launch.
mkdir -p "$VDISK_DIR"
VDISK_IMAGE="$(mktemp "$QEMU_TMPDIR/ZXFusion-vdisk.XXXXXX.img")"
trap 'rm -f -- "$VDISK_IMAGE"' EXIT
for tool in truncate mkfs.fat mcopy; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "$tool is required to prepare the /MNT/VDISK snapshot." >&2
    exit 1
  fi
done
truncate -s 64M "$VDISK_IMAGE"
mkfs.fat -F 16 -n ZXVDISK "$VDISK_IMAGE" >/dev/null
shopt -s nullglob dotglob
VDISK_FILES=("$VDISK_DIR"/*)
if [[ -n "$EXTERNAL_VDISK_DIR" && -d "$EXTERNAL_VDISK_DIR" ]]; then
  for external_file in "$EXTERNAL_VDISK_DIR"/*; do
    [[ -e "$external_file" ]] || continue
    external_name="$(basename -- "$external_file")"
    if [[ -e "$VDISK_DIR/$external_name" ]]; then
      echo "warning: external VDisk file skipped (core file exists): $external_name" >&2
      continue
    fi
    VDISK_FILES+=("$external_file")
  done
fi
if [[ ${#VDISK_FILES[@]} -gt 0 ]]; then
  mcopy -s -i "$VDISK_IMAGE" "${VDISK_FILES[@]}" ::/
fi
QEMU_ARGS+=(-drive "if=ide,index=1,format=raw,file=$VDISK_IMAGE")
if [[ -f "$BOOT_MEDIA" ]]; then
  HOME_IMAGE="${ZXFUSION_HOME_IMAGE:-${BOOT_MEDIA%.img}.home.img}"
  bash "$ROOT_DIR/scripts/prepare-home.sh" "$BOOT_MEDIA" "$HOME_IMAGE"
  QEMU_ARGS+=(-drive "if=ide,index=2,format=raw,file=$(realpath -- "$HOME_IMAGE")")
fi

if [[ "${DEBUG:-0}" == "1" ]]; then
  QEMU_ARGS+=(-S -gdb tcp:127.0.0.1:1234)
  echo "QEMU paused at reset; connect GDB to 127.0.0.1:1234."
fi

echo "Starting ZX Fusion VM with $ACCEL acceleration. Serial log: $SERIAL_LOG"
echo "QMP control socket: $QMP_SOCKET"
echo "SSH port forward: 127.0.0.1:$SSH_HOST_PORT -> guest:2322"
echo "Network diagnostic port forward: 127.0.0.1:$NET_HOST_PORT -> guest:2307"
qemu-system-x86_64 "${QEMU_ARGS[@]}"
