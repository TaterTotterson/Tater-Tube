#!/bin/sh
# HELP: Tater Tube media player and device settings.
# ICON: application

# muOS helpers use nonzero statuses for optional settings and reads without a
# trailing newline. Do not apply errexit to those shared functions.
RUN_ROOT=/run/muos/tater-tube
mkdir -p "$RUN_ROOT" || exit 1
rm -f "$RUN_ROOT/ui-ready"
exec >"$RUN_ROOT/launcher.log" 2>&1
FAIL() {
    printf 'Tater Tube launch failed: %s\n' "$*" >&2
    exit 1
}
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || FAIL 'Cannot locate application folder'
VERSION=$(cat /opt/muos/config/system/version) || FAIL 'Cannot read muOS version'
BOARD=$(cat /opt/muos/device/config/board/name) || FAIL 'Cannot read device model'
if [ -f "$HERE/device-profile.json" ]; then
    PROFILE_ENV=$(/usr/bin/python3 "$HERE/device-profile.py") || FAIL 'The device or firmware does not match this package'
elif [ "$VERSION" != 2606.0_ANDROMEDA ] || [ "$BOARD" != rg40xx-h ]; then
    FAIL 'This package does not match the handheld and firmware base.'
fi

# Use the installed release's controller/hardware setup.
. /opt/muos/script/var/func.sh
SETUP_APP 240mp ""
BOOT_PROGRESS_STOP
export TATER_TUBE_READY_FILE="$RUN_ROOT/ui-ready"
export TATER_TUBE_PLAYBACK_POWER_HELPER="$HERE/playback-power.py"
export TATER_TUBE_IDLE_RUN_DIR="$MUOS_RUN_DIR"
export TATER_TUBE_DEVICE_HELPER="$HERE/device-settings.py"
export TATER_TUBE_SESSION_RUN="$RUN_ROOT"

export APP_ROOT="$HERE/usr/share/240mp"
if [ -f "$HERE/menu-test" ]; then
    export DATA_ROOT="$HERE/test-data"
    export MP240_PROBE_QUIT_AFTER_MS=20000
else
    ROM_MOUNT=$(GET_VAR "device" "storage/rom/mount")
    if [ "${TATER_TUBE_SETUP:-0}" = 1 ]; then
        export DATA_ROOT="$RUN_ROOT/setup-data"
    elif [ "${TATER_TUBE_START_RECOVERY:-0}" = 1 ] && ! mountpoint -q "$ROM_MOUNT"; then
        export DATA_ROOT="$RUN_ROOT/recovery-data"
    else
        [ -n "$ROM_MOUNT" ] && [ -d "$ROM_MOUNT" ] || FAIL 'Media storage is not mounted'
        export DATA_ROOT="$ROM_MOUNT/MUOS/tater-tube/data"
    fi
    unset MP240_PROBE_QUIT_AFTER_MS MP240_PROBE_MEDIA_FILE
fi
mkdir -p "$DATA_ROOT" "$RUN_ROOT/runtime" || FAIL 'Cannot create data/runtime folders'
if [ "${TATER_TUBE_SETUP:-0}" != 1 ] && [ ! -e "$DATA_ROOT/config.json" ] && [ -f "$HERE/defaults.json" ]; then
    cp "$HERE/defaults.json" "$DATA_ROOT/config.json" || FAIL 'Cannot install default settings'
fi
chmod 700 "$RUN_ROOT/runtime" || FAIL 'Cannot protect runtime folder'
export XDG_RUNTIME_DIR="$RUN_ROOT/runtime"
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0
if [ -n "${PROFILE_ENV:-}" ]; then
    eval "$PROFILE_ENV"
fi
export QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic
export QSG_RENDER_LOOP=basic
export QT_QPA_FB_DISABLE_INPUT=1 QT_QPA_FB_HIDECURSOR=1
export MP240_MPV_FRAMEBUFFER=1
export QT_PLUGIN_PATH="$APP_ROOT/runtime/plugins"
export QML2_IMPORT_PATH="$APP_ROOT/runtime/qml"
export MP240_API_ENABLED=0
export XDG_CACHE_HOME="$DATA_ROOT/cache"
mkdir -p "$XDG_CACHE_HOME" || FAIL 'Cannot create cache folder'
if [ -d "$APP_ROOT/vendor/handheld/bin" ]; then
    export PATH="$APP_ROOT/vendor/handheld/bin:$PATH"
fi
if [ -x "$HERE/player/bin/mpv" ]; then
    export PATH="$HERE/player/bin:$PATH"
fi

# Per-process lookup keeps the OS's SDL/graphics libraries and prevents private
# Qt dependencies from leaking into mpv or other child processes.
[ -x "$HERE/usr/bin/240mp" ] || FAIL 'Application executable is missing or not executable'
printf 'Starting Tater Tube; application log: %s/tater-tube.log\n' "$DATA_ROOT"
if [ "${TATER_TUBE_SETUP:-0}" = 1 ]; then
    export TATER_TUBE_READY_FILE="$RUN_ROOT/setup-ready"
    export TATER_TUBE_SETUP_STATE="${TATER_TUBE_SETUP_STATE:-$RUN_ROOT/setup-state.json}"
fi
if [ -f "$HERE/menu-test" ] || [ "${TATER_TUBE_SETUP:-0}" = 1 ]; then
    exec /lib/ld-linux-aarch64.so.1 --library-path "$APP_ROOT/runtime/lib" \
        --argv0 "$HERE/usr/bin/240mp" "$HERE/usr/bin/240mp" >"$DATA_ROOT/tater-tube.log" 2>&1
fi
printf '%s' '{"operation":"restore"}' | /usr/bin/python3 "$HERE/device-settings.py"
exec "$HERE/tater-frontend.sh"
