#!/usr/bin/env bash
set -euo pipefail
runner="$(realpath -- "$1")"
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
stage="$(mktemp -d)"
trap 'rm -rf -- "$stage"' EXIT
truncate -s 128M "$stage/system.img"
printf 'label: gpt\nstart=2048,size=245760,type=U\n' | sfdisk "$stage/system.img" >/dev/null
truncate -s 120M "$stage/root.img"
mkfs.fat -F16 "$stage/root.img" >/dev/null
mmd -i "$stage/root.img" ::/HOME ::/TMP ::/MNT ::/HOME/NESTED
printf 'persistent user data\n' > "$stage/KEEP.BAS"
mcopy -i "$stage/root.img" "$stage/KEEP.BAS" ::/HOME/NESTED/KEEP.BAS
dd if="$stage/root.img" of="$stage/system.img" bs=512 seek=2048 conv=notrunc status=none
bash "$root/scripts/prepare-home.sh" "$stage/system.img" "$stage/home.img"
mcopy -i "$stage/home.img" ::/NESTED/KEEP.BAS "$stage/copied"
cmp "$stage/KEEP.BAS" "$stage/copied"
# Preparing an existing volume is idempotent and keeps newly created files.
mcopy -i "$stage/home.img" "$stage/KEEP.BAS" ::/NEW.BAS
bash "$root/scripts/prepare-home.sh" "$stage/system.img" "$stage/home.img"
mcopy -i "$stage/home.img" ::/NEW.BAS "$stage/new-copy"
cmp "$stage/KEEP.BAS" "$stage/new-copy"
mkdir "$stage/not-a-disk"
if bash "$root/scripts/prepare-home.sh" "$stage/system.img" "$stage/not-a-disk" >/dev/null 2>&1; then
  echo 'Invalid HOME path accepted' >&2; exit 1
fi
printf 'invalid volume' > "$stage/invalid.img"
if bash "$root/scripts/prepare-home.sh" "$stage/system.img" "$stage/invalid.img" >/dev/null 2>&1; then
  echo 'Invalid HOME filesystem accepted' >&2; exit 1
fi
truncate -s 64M "$stage/vdisk.img"
mkfs.fat -F16 "$stage/vdisk.img" >/dev/null
"$runner" "$stage/system.img" "$stage/vdisk.img" "$stage/home.img"
fsck.fat -n "$stage/home.img"
dd if="$stage/system.img" of="$stage/root.img" bs=512 skip=2048 count=245760 status=none
fsck.fat -n "$stage/root.img"
echo 'Migration PASS: nested files, repeated preparation, FAT consistency'
