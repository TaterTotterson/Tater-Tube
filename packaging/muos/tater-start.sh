#!/bin/sh
# S99 calls prepare before starting its frontend, then confirm in the background.
# Shared muOS helpers require their normal shell semantics, without errexit.
MUOS_ROOT=${TATER_MUOS_ROOT:-/opt/muos}
. "$MUOS_ROOT/script/var/runtime.sh"
. "$MUOS_ROOT/script/var/service.sh"
APP_DIRECTORY=${TATER_APP_DIRECTORY:-$MUOS_ROOT/share/application/Tater Tube}
READY="$MUOS_RUN_DIR/tater-tube/ui-ready"

PREPARE() {
    if [ -x /usr/bin/tater-muos-update-recover ]; then
        /usr/bin/tater-muos-update-recover || return 1
    fi
    [ "$(GET_VAR config boot/factory_reset)" = 0 ] || return 1
    [ ! -e "$MUOS_RUN_DIR/quiet_halt" ] || return 1
    [ -x "$APP_DIRECTORY/mux_launch.sh" ] || return 1
    ROM_MOUNT=$(GET_VAR device storage/rom/mount)
    [ -n "$ROM_MOUNT" ] && [ -d "$ROM_MOUNT/MUOS" ] || return 1
    STATE="$ROM_MOUNT/MUOS/tater-tube"
    START_MODE=normal
    if [ -e "$MUOS_RUN_DIR/safe_mode" ] || [ -e "$STATE/no-autostart.txt" ]; then
        START_MODE=recovery
    fi
    if [ -f "$STATE/start-at-boot" ] && [ "$(cat "$STATE/start-at-boot")" = 0 ]; then
        START_MODE=recovery
    fi
    mkdir "$MUOS_RUN_DIR/tater-start.lock" 2>/dev/null || return 1
    mkdir -p "$MUOS_RUN_DIR/tater-tube" || return 1
    printf '%s\n' "$START_MODE" >"$MUOS_RUN_DIR/tater-tube/start-mode"
    rm -f "$READY"
    if ! printf '%s\n' "$APP_DIRECTORY" >"$APP_GO"; then
        rmdir "$MUOS_RUN_DIR/tater-start.lock"
        return 1
    fi
}

CONFIRM() {
    WATCH_PID=
    STABLE=0
    TRIES=0
    while [ "$TRIES" -lt 45 ]; do
        [ ! -e "$MUOS_RUN_DIR/quiet_halt" ] || return 0
        [ ! -e "$MUOS_RUN_DIR/boot_confirmed" ] || return 0
        PID=
        [ ! -r "$READY" ] || IFS= read -r PID <"$READY"
        case "$PID" in '' | *[!0-9]*) PID= ;; esac
        COMM=
        if [ -n "$PID" ] && [ -r "/proc/$PID/comm" ]; then
            IFS= read -r COMM <"/proc/$PID/comm"
        fi
        if [ "$COMM" = 240mp ]; then
            if [ "$PID" = "$WATCH_PID" ]; then STABLE=$((STABLE + 1)); else WATCH_PID=$PID; STABLE=0; fi
            if [ "$STABLE" -ge "${BOOT_CONFIRM_GRACE:-8}" ]; then
                BOOT_GUARD_CONFIRM
                return $?
            fi
        else
            WATCH_PID=
            STABLE=0
        fi
        TRIES=$((TRIES + 1))
        sleep 1
    done
    # The session supervisor handles app failures and displays Tater recovery.
    # Leave an unconfirmed boot to the native boot guard on a later power cycle.
    printf 'Tater has not confirmed a rendered screen.\n' >&2
    return 1
}

LAUNCH() {
    if [ -x /usr/bin/tater-muos-update-recover ]; then
        /usr/bin/tater-muos-update-recover || return 1
    fi
    # No native menu loop is needed in the normal Tater-owned session.
    . "$MUOS_ROOT/script/var/func.sh"
    . "$MUOS_ROOT/script/var/boot.sh"
    WAIT_FOR_AUDIO_READY 100
    SET_DEFAULT_GOVERNOR
    LED_CONTROL_CHANGE restore &
    WATCHDOG_START
    export TATER_TUBE_STANDALONE=1
    if [ "${FORCE_RECOVERY:-0}" = 1 ] || [ "$(cat "$MUOS_RUN_DIR/tater-tube/start-mode" 2>/dev/null)" = recovery ]; then
        export TATER_TUBE_START_RECOVERY=1
    else
        export TATER_TUBE_START_RECOVERY=0
    fi
    setsid -f "$APP_DIRECTORY/mux_launch.sh"
    CONFIRM &
}

case "${1:-start}" in
    prepare) PREPARE ;;
    confirm) CONFIRM ;;
    launch) LAUNCH ;;
    recovery)
        [ "$(GET_VAR config boot/factory_reset)" = 0 ] || exit 1
        [ ! -e "$MUOS_RUN_DIR/quiet_halt" ] || exit 1
        FORCE_RECOVERY=1 LAUNCH
        ;;
    start)
        if PREPARE; then
            FRONTEND stop
            LAUNCH
        fi
        ;;
    *) printf 'Usage: tater-muos-start prepare|confirm|launch|recovery|start\n' >&2; exit 2 ;;
esac
