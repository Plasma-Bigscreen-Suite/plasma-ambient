#!/bin/bash
# The idle client against a real KWin: a private, virtual compositor on a private bus, with
# private home and runtime directories, so nothing of the desktop session is touched.
# usage: test_idle_compositor.sh <plasma-ambient-service>
set -u
service=$1
command -v kwin_wayland >/dev/null || { echo "SKIP: kwin_wayland is not installed"; exit 77; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/run" "$work/home"
chmod 700 "$work/run"

# Everything below runs with only these variables: no desktop runtime directory, display or bus.
# The inner script is single-quoted on purpose: it expands inside the private session.
# shellcheck disable=SC2016
env -i PATH="$PATH" HOME="$work/home" XDG_RUNTIME_DIR="$work/run" \
    XDG_CONFIG_HOME="$work/home/.config" XDG_DATA_HOME="$work/home/.local/share" \
    XDG_CACHE_HOME="$work/home/.cache" XDG_STATE_HOME="$work/home/.local/state" GCOV_PREFIX="${GCOV_PREFIX:-}" \
    dbus-run-session -- bash -c '
    # Refuse to start a compositor anywhere but in the private directories.
    case "$HOME:$XDG_RUNTIME_DIR:$XDG_CONFIG_HOME:$XDG_CACHE_HOME:$XDG_STATE_HOME:$XDG_DATA_HOME" in
        "$0/home:$0/run:$0/home/.config:$0/home/.cache:$0/home/.local/state:$0/home/.local/share") ;;
        *) echo "REFUSED: not in the private directories" >"$0/probe.log"; exit 1 ;;
    esac
    kwin_wayland --virtual --socket ambient-test --width 640 --height 480 >"$0/kwin.log" 2>&1 &
    kwin=$!
    for _ in $(seq 100); do [ -S "$XDG_RUNTIME_DIR/ambient-test" ] && break; sleep 0.1; done
    QT_QPA_PLATFORM=wayland WAYLAND_DISPLAY=ambient-test "$1" --probe-idle 2 >"$0/probe.log" 2>&1 &
    probe=$!
    # Once both notifications have idled (at +2 s), user activity must resume them.
    for _ in $(seq 100); do
        [ "$(grep -c "idled at" "$0/probe.log")" -ge 2 ] && break
        sleep 0.1
    done
    dbus-send --session --print-reply --dest=org.freedesktop.ScreenSaver /ScreenSaver \
        org.freedesktop.ScreenSaver.SimulateUserActivity >/dev/null
    wait $probe
    echo "exit=$?" >>"$0/probe.log"
    kill $kwin
    wait $kwin 2>/dev/null
    true' "$work" "$service"

cat "$work/probe.log"
fail=0
expect() {
    grep -qE "$1" "$work/probe.log" || { echo "FAIL: missing: $1"; fail=1; }
}
expect '^ext_idle_notifier_v1: version 2$'
expect '^inhibitions: PolicyAgent not on the session bus$'
expect '^inhibitions: blocking=false$'
expect '^honour_inhibitors: idled at \+(1\.[89]|2\.[0-9])s$'
expect '^input_only: idled at \+(1\.[89]|2\.[0-9])s$'
expect '^honour_inhibitors: resumed at \+(1\.[89]|[2-5]\.[0-9])s$'
expect '^input_only: resumed at \+(1\.[89]|[2-5]\.[0-9])s$'
expect '^probe-idle: done$'
expect '^exit=0$'
if [ "$(grep -c 'idled at' "$work/probe.log")" -lt 4 ]; then
    echo "FAIL: fewer than four idled lines"
    fail=1
fi
if [ $fail != 0 ]; then
    echo "--- kwin log"
    tail -20 "$work/kwin.log"
    exit 1
fi
echo "PASS"
