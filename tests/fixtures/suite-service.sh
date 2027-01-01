#!/bin/sh
# The suite's command, for test_updates: it logs what it is asked, and the timer is on while the
# file `on` is there.
echo "$*" >>"$HOME/suite.log"
case "$2 $4" in
    "status --json")
        enabled=false
        [ ! -e "$HOME/on" ] || enabled=true
        echo "{\"load\": \"loaded\", \"active\": \"active\", \"enabled\": $enabled}"
        ;;
    "auto-update on") : >"$HOME/on" ;;
    "auto-update off") rm -f "$HOME/on" ;;
esac
