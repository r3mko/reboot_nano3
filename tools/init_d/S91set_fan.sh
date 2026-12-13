#!/bin/sh
# Set fan speed.

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
# Only act at startup.
case "$1" in
    start|"")
        HOST="127.0.0.1"
        PORT="4028"
        JSON='{"command":"ascset","parameter":"0,fan-spd,35"}'

        (
            sleep 60
            {
                printf '%s\n' "$JSON"
                sleep 1
            } | /usr/bin/telnet "$HOST" "$PORT" 2>/dev/null | /bin/grep -q '"STATUS":"S"'

            if [ $? -eq 0 ]; then
                echo "Fan command acknowledged: ASC 0 set OK"
            else
                echo "Fan command failed or no response"
            fi
        ) &
        ;;
esac
