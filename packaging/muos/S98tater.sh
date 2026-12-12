#!/bin/sh
case "${1:-start}" in
    start)
        /usr/bin/tater-muos-start > /tmp/tater-start.log 2>&1 </dev/null &
        ;;
    stop) ;;
esac
