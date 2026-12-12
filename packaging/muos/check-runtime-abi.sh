#!/bin/sh
# Run packaged tools in the pristine muOS userspace. Mounts ordinary images
# inside the isolated Linux build VM; never opens a removable device.
set -eu
PREFIX=/work/muos-runtime-abi
LOWER=$PREFIX/lower
ROOT=$PREFIX/root
LOOP=
cleanup() {
    if mountpoint -q "$ROOT/tmp/nas-mounted"; then umount "$ROOT/tmp/nas-mounted" || :; fi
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
cp -a /features/handheld /features/moonlight-sdl "$ROOT/opt/tater-runtime/"
mount -t proc proc "$ROOT/proc"
for item in 'null 1 3' 'zero 1 5' 'urandom 1 9' 'fuse 10 229'; do
    set -- $item
    [ -e "$ROOT/dev/$1" ] || mknod "$ROOT/dev/$1" c "$2" "$3"
done
printf 'QuickJS in muOS userspace: '
chroot "$ROOT" /opt/tater-runtime/handheld/bin/qjs -e 'console.log(1+1)'
printf '\nYouTube runtime in muOS userspace: '
chroot "$ROOT" /opt/tater-runtime/handheld/bin/yt-dlp --version
printf '\nRclone in muOS userspace:\n'
chroot "$ROOT" /opt/tater-runtime/handheld/bin/rclone version
printf '\nMoonlight eager-link and CLI check:\n'
LD_BIND_NOW=1 chroot "$ROOT" /opt/tater-runtime/moonlight-sdl/bin/moonlight --help
printf '\nFUSE fixture check:\n'
mkdir -p "$ROOT/tmp/nas-fixture" "$ROOT/tmp/nas-mounted"
printf 'tater-fuse-fixture\n' >"$ROOT/tmp/nas-fixture/probe.txt"
chroot "$ROOT" /opt/tater-runtime/handheld/bin/rclone mount /tmp/nas-fixture /tmp/nas-mounted \
    --config /dev/null --read-only --daemon --daemon-wait 5s --cache-dir /tmp/rclone-cache
[ "$(cat "$ROOT/tmp/nas-mounted/probe.txt")" = tater-fuse-fixture ]
if touch "$ROOT/tmp/nas-mounted/should-not-write" 2>/dev/null; then
    printf 'Read-only FUSE test unexpectedly accepted a write.\n' >&2
    exit 1
fi
chroot "$ROOT" /usr/bin/fusermount3 -u /tmp/nas-mounted
printf 'Runtime ABI and read-only FUSE fixture passed.\n'
