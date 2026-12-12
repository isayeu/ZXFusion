#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
VDISK_DIR="$ROOT_DIR/vdisk"
OVMF_CODE="${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}"
OVMF_VARS_TEMPLATE="${OVMF_VARS_TEMPLATE:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}"
OVMF_VARS="$BUILD_DIR/OVMF_VARS.4m.fd"
SERIAL_LOG="${ZXFUSION_SERIAL_LOG:-$BUILD_DIR/qemu-serial.log}"
DEBUG_LOG="${ZXFUSION_DEBUG_LOG:-$BUILD_DIR/qemu-debug.log}"
PCSPK_AUDIO_DRIVER="${ZXFUSION_AUDIO_DRIVER:-pa}"

case "$PCSPK_AUDIO_DRIVER" in
  pa|pipewire|alsa|sdl|none) ;;
  *) echo "Unsupported ZXFUSION_AUDIO_DRIVER: $PCSPK_AUDIO_DRIVER (use pa, pipewire, alsa, sdl, or none)." >&2; exit 2 ;;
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

QEMU_ARGS=(
  -machine "q35,accel=$ACCEL,pcspk-audiodev=pcspk"
  -audiodev "$PCSPK_AUDIO_DRIVER,id=pcspk"
  -cpu "$CPU"
  -smp 2
  -m 2048
  -drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODE"
  -drive "if=pflash,format=raw,file=$OVMF_VARS"
  -nic "user,model=e1000,hostfwd=udp:127.0.0.1:2307-:2307,hostfwd=tcp:127.0.0.1:2307-:2307,hostfwd=tcp:127.0.0.1:2322-:2322"
  -serial "file:$SERIAL_LOG"
  -debugcon "file:$DEBUG_LOG"
  -global isa-debugcon.iobase=0xe9
)

if [[ -n "${ZXFUSION_QMP_SOCKET:-}" ]]; then
  QEMU_ARGS+=(-monitor none -qmp "unix:$ZXFUSION_QMP_SOCKET,server=on,wait=off")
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
if [[ ${#VDISK_FILES[@]} -gt 0 ]]; then
  mcopy -s -i "$VDISK_IMAGE" "${VDISK_FILES[@]}" ::/
fi
QEMU_ARGS+=(-drive "if=ide,index=1,format=raw,file=$VDISK_IMAGE")

if [[ "${DEBUG:-0}" == "1" ]]; then
  QEMU_ARGS+=(-S -gdb tcp:127.0.0.1:1234)
  echo "QEMU paused at reset; connect GDB to 127.0.0.1:1234."
fi

echo "Starting ZX Fusion VM with $ACCEL acceleration. Serial log: $SERIAL_LOG"
qemu-system-x86_64 "${QEMU_ARGS[@]}"
