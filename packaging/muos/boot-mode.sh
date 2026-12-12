#!/bin/sh
# HELP: Choose the menu shown on the next boot. No reboot is performed.
# ICON: application
. /opt/muos/script/var/runtime.sh
ROM_MOUNT=$(GET_VAR device storage/rom/mount)
[ -n "$ROM_MOUNT" ] && [ -d "$ROM_MOUNT/MUOS" ] || exit 1
STATE="$ROM_MOUNT/MUOS/tater-tube"
mkdir -p "$STATE" || exit 1
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
MODE=$(cat "$HERE/boot-mode") || exit 1
case "$MODE" in
    0|1) printf '%s\n' "$MODE" >"$STATE/start-at-boot.new" &&
         mv "$STATE/start-at-boot.new" "$STATE/start-at-boot" ;;
    *) exit 1 ;;
esac
