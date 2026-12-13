#!/bin/sh

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
case "$1" in
    start|"")
        /usr/sbin/reboot_nano3 -i 60 -d 30 -l /data/reboot_nano3.log
        ;;
    stop)
        # Leave the running daemon alone. During a reboot it requested, it waits
        # as a fallback until init stops all processes. Starting it again here
        # would request a second reboot.
        ;;
esac
