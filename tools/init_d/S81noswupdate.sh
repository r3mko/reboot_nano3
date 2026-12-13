#!/bin/sh

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
# Only act at startup.
case "$1" in
    start|"")
        ( sleep 60 && /usr/bin/killall swupdate ) &
        ;;
esac
