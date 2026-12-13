#!/bin/sh

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
# Nothing to do at stop: init stops sshd at the end of shutdown.
case "$1" in
    start|"")
        /usr/sbin/sshd
        ;;
esac
