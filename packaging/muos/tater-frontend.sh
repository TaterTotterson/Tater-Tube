#!/bin/sh
# Native hotkey/service control identifies the session by frontend.sh in argv.
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
/usr/bin/python3 "$HERE/tater-session.py" &
SESSION_PID=$!
STOP_SESSION() {
    kill -TERM "$SESSION_PID" 2>/dev/null
    wait "$SESSION_PID" 2>/dev/null
    exit 0
}
trap STOP_SESSION USR1 TERM INT HUP
wait "$SESSION_PID"
RESULT=$?
trap - USR1 TERM INT HUP
case "$RESULT" in
    11) exec /opt/muos/script/mux/quit.sh poweroff frontend ;;
    12) exec /opt/muos/script/mux/quit.sh reboot frontend ;;
    *) exit "$RESULT" ;;
esac
