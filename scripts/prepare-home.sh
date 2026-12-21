#!/usr/bin/env bash
# Create once; never format an existing user volume. Copy before publishing.
set -euo pipefail
system_image="$1"
home_image="$2"
for tool in mdir mcopy mkfs.fat flock fuser; do
  command -v "$tool" >/dev/null || { echo "Missing tool: $tool" >&2; exit 1; }
done
mkdir -p "$(dirname -- "$home_image")"
exec 9>"$home_image.lock"
flock -n 9 || { echo "Home image is being prepared: $home_image" >&2; exit 1; }
if [[ ( -e "$home_image" || -L "$home_image" ) && ! -f "$home_image" ]]; then
  echo "Home image path is not a regular file: $home_image" >&2; exit 1
fi
if [[ -f "$home_image" ]]; then
  # An attached volume is owned by QEMU; do not inspect live FAT metadata.
  if ! fuser -s "$home_image"; then mdir -i "$home_image" ::/ >/dev/null; fi
  exit 0
fi
[[ -f "$system_image" ]] || { echo "Missing migration source: $system_image" >&2; exit 1; }
if fuser -s "$system_image"; then
  echo "Stop the VM before migrating HOME: $system_image" >&2; exit 1
fi
stage="$(mktemp -d "${home_image}.stage.XXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
source_volume="$system_image@@1048576"
# A missing or unreadable HOME is an error, never a reason to create an empty disk.
mdir -i "$source_volume" ::/HOME >/dev/null
mcopy -s -p -i "$source_volume" ::/HOME "$stage/"
truncate -s 256M "$stage/home.img"
mkfs.fat -F 16 -n ZXHOME "$stage/home.img" >/dev/null
shopt -s nullglob dotglob
files=("$stage/HOME"/*)
if (( ${#files[@]} )); then mcopy -s -p -i "$stage/home.img" "${files[@]}" ::/; fi
backup="${3:-${system_image}.pre-home-migration}"
if [[ ! -e "$backup" ]]; then cp --reflink=auto -p -- "$system_image" "$backup"; fi
mv -- "$stage/home.img" "$home_image"
echo "Persistent HOME created: $home_image (source retained at $backup)"
