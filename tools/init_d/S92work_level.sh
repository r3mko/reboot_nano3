#!/bin/sh

# Add this script to /etc/init.d/rcS at the following location:
#
# cd /mnt/heater/app
# /etc/init.d/S92work_level.sh
# ./btcminer &
# cd -

# rcS runs this with "start", rcK with "stop"; no argument when run by hand.
# Only act at startup, so the config on flash is not rewritten during shutdown.
case "$1" in
    start|"")
        CFG="/data/usrcon/systemcfg.ini"

        # Step 1: Ensure config file exists
        [ -f "$CFG" ] || exit 0

        # Step 2: Ensure [syscfg] section exists
        grep -q '^\[syscfg\]' "$CFG" || exit 0

        # Step 3: Read current work_level value
        CURRENT="$(grep '^work_level' "$CFG" | awk -F= '{print $2}' | tr -d ' ')"

        # Step 4: If already set to 1, do nothing
        [ "$CURRENT" = "1" ] && exit 0

        # Step 5: Force work_level to 1
        sed -i 's/^work_level[[:space:]]*=.*/work_level                     = 1/' "$CFG"
        ;;
esac

exit 0
