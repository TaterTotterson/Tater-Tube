#!/bin/sh
# Run packaged tools in the pristine muOS userspace. Mounts ordinary images
# inside the isolated Linux build VM; never opens a removable device.
set -eu
PREFIX=/work/muos-runtime-abi
LOWER=$PREFIX/lower
ROOT=$PREFIX/root
LOOP=
cleanup() {
    if mountpoint -q "$ROOT/proc"; then umount "$ROOT/proc" || :; fi
    if mountpoint -q "$ROOT"; then umount "$ROOT" || :; fi
    if mountpoint -q "$LOWER"; then umount "$LOWER" || :; fi
    if [ -n "$LOOP" ]; then losetup -d "$LOOP" || :; fi
}
trap cleanup EXIT INT TERM
mkdir -p "$LOWER" "$ROOT" "$PREFIX/upper" "$PREFIX/overlay-work"
LOOP=$(losetup --find --show --read-only /cache/rootfs.img)
mount -t ext4 -o ro,noload "$LOOP" "$LOWER"
mount -t overlay overlay -o "lowerdir=$LOWER,upperdir=$PREFIX/upper,workdir=$PREFIX/overlay-work" "$ROOT"
mkdir -p "$ROOT/opt/tater-runtime" "$ROOT/proc" "$ROOT/dev" "$ROOT/tmp"
cp -a /features/moonlight-sdl "$ROOT/opt/tater-runtime/"
mount -t proc proc "$ROOT/proc"
for item in 'null 1 3' 'zero 1 5' 'urandom 1 9'; do
    set -- $item
    [ -e "$ROOT/dev/$1" ] || mknod "$ROOT/dev/$1" c "$2" "$3"
done
printf '\nMoonlight eager-link and CLI check:\n'
LD_BIND_NOW=1 chroot "$ROOT" /opt/tater-runtime/moonlight-sdl/bin/moonlight --help
printf 'Runtime ABI checks passed.\n'
