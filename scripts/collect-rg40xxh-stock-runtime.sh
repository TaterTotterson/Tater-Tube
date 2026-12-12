#!/bin/sh
# Read-only compatibility probe for the stock display/media runtime.
# Prints to stdout; never starts programs that use the display or changes settings.

echo 'Tater Tube stock userspace compatibility report'
uname -a
getconf GNU_LIBC_VERSION 2>/dev/null || true
cat /etc/os-release 2>/dev/null || true

echo
echo 'Display, GPU and audio device nodes'
for device in /dev/dri /dev/fb0 /dev/fb1 /dev/disp /dev/mali /dev/snd; do
    [ ! -e "$device" ] || ls -ld "$device"
done
for property in /sys/class/graphics/fb*/name /sys/class/graphics/fb*/modes \
    /sys/class/graphics/fb*/virtual_size /sys/class/graphics/fb*/bits_per_pixel; do
    [ -r "$property" ] || continue
    printf '%s: ' "$property"
    tr '\n' ' ' <"$property"
    echo
done

echo
echo 'Display and launcher process names (arguments omitted)'
# pgrep -a includes arguments; this intentionally reports names only.
# shellcheck disable=SC2009
ps -eo comm= 2>/dev/null | grep -Ei 'weston|sway|kwin|Xorg|Xwayland|gmenu|dmenu|emulation|simplemenu|launcher|anbernic|MainUI' || true

echo
echo 'Relevant library loader entries'
ldconfig -p 2>/dev/null | grep -Ei 'lib(EGL|GLES|GLX|GL\.so|gbm|drm|Mali|SDL2|Qt[56]|wayland|xkbcommon|asound|pulse|avcodec|avformat|mpv)' || true

echo
echo 'Media, Qt and display executables (paths only)'
for program in mpv ffmpeg ffplay weston sway Xorg qmake qmake6 qtpaths6 sdl2-config; do
    command -v "$program" 2>/dev/null || true
done

echo
echo 'Relevant package versions'
dpkg-query -W -f='${Package} ${Version}\n' 'libegl*' 'libgles*' 'libgbm*' \
    'libdrm*' 'libmali*' 'libsdl2*' 'libqt5*' 'libqt6*' 'mpv' 'ffmpeg' 2>/dev/null || true
