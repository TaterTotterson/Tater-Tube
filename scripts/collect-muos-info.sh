#!/bin/sh
# Read-only muOS runtime inventory. No script sourcing or display operations.
# Print a fixed allowlist; do not read network profiles or process arguments.

echo 'Tater Tube muOS compatibility report'
uname -a
getconf GNU_LIBC_VERSION 2>/dev/null || true
cat /etc/os-release 2>/dev/null || true

echo
echo 'Firmware version and device profile'
for property in \
    /opt/muos/config/system/version /opt/muos/config/system/build \
    /opt/muos/device/config/board/name /opt/muos/device/config/board/platform \
    /opt/muos/device/config/board/architecture \
    /opt/muos/device/config/screen/device /opt/muos/device/config/screen/width \
    /opt/muos/device/config/screen/height /opt/muos/device/config/screen/rotate \
    /opt/muos/device/config/sdl/name /opt/muos/device/config/sdl/driver \
    /opt/muos/device/config/storage/rom/mount; do
    [ -f "$property" ] && [ -r "$property" ] || continue
    printf '%s: ' "$property"
    head -c 512 "$property" | tr '\n' ' '
    echo
done

echo
echo 'Graphics and audio devices'
for device in /dev/dri /dev/fb0 /dev/fb1 /dev/disp /dev/mali /dev/snd; do
    [ ! -e "$device" ] || ls -ld "$device"
done
for property in /sys/class/graphics/fb*/name /sys/class/graphics/fb*/modes \
    /sys/class/graphics/fb*/virtual_size /sys/class/graphics/fb*/bits_per_pixel; do
    [ -r "$property" ] || continue
    printf '%s: ' "$property"
    head -c 512 "$property" | tr '\n' ' '
    echo
done

echo
echo 'Frontend process names (arguments omitted)'
ps -eo comm= 2>/dev/null | grep -Ei 'mux|muos|weston|sway|kwin|Xorg|pipewire' || true

echo
echo 'Launch hook and storage paths (contents omitted)'
for path in /opt/muos/script/var/func.sh /opt/muos/script/var/launch.sh \
    /opt/muos/script/var/display.sh /opt/muos/script/mux/launch.sh \
    /opt/muos/script/init/S99muos.sh /opt/muos/script/launch/ext-mpv.sh \
    /mnt/mmc /mnt/sdcard /run/muos/storage; do
    [ ! -e "$path" ] || ls -ld "$path"
done

echo
echo 'Relevant runtime libraries (paths only)'
for directory in /usr/lib /usr/lib/aarch64-linux-gnu /lib/aarch64-linux-gnu \
    /opt/muos/frontend/lib; do
    [ -d "$directory" ] || continue
    for library in "$directory"/libEGL.so* "$directory"/libGLESv2.so* \
        "$directory"/libMali.so* "$directory"/libmali.so* \
        "$directory"/libSDL2*.so* "$directory"/libQt6Core.so* \
        "$directory"/libgbm.so* "$directory"/libdrm.so* \
        "$directory"/libmpv.so*; do
        [ ! -e "$library" ] || ls -ld "$library"
    done
done

echo
echo 'Available tools (paths only)'
for program in mpv ffmpeg ffplay weston sway Xorg qtpaths6 sdl2-config file readelf; do
    command -v "$program" 2>/dev/null || true
done
