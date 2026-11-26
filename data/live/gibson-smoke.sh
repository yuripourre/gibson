#!/bin/bash
# Qemu check only. The unit starts when the kernel command line carries
# gibson.smoke=desktop or gibson.smoke=console, writes a marker on the
# persistence partition, and powers off. A normal boot does not start it.
#
# DESKTOP_WAIT_SECONDS must stay below TimeoutStartSec in gibson-smoke.service.

set -euo pipefail

readonly DESKTOP_WAIT_SECONDS=240
readonly CONSOLE_WAIT_SECONDS=120
readonly GIBSON_USER=gibson
readonly HOME_DIR=/home/gibson
readonly NOTICE_DESKTOP=$HOME_DIR/smoke-desktop.txt
readonly NOTICE_CONSOLE=$HOME_DIR/smoke-status.txt
readonly SETTLE_SECONDS=2

cmdline=$(tr -d '\n' </proc/cmdline)

finish() {
    sync
    sleep "$SETTLE_SECONDS"
    systemctl poweroff
}

desktop_ready() {
    local display kind
    systemctl is-active --quiet gdm || return 1
    display=$(loginctl show-user "$GIBSON_USER" -p Display --value 2>/dev/null || true)
    [[ -n $display && $display != 0 ]] || return 1
    kind=$(loginctl show-session "$display" -p Type --value 2>/dev/null || true)
    printf 'gdm-active\ndisplay=%s\nsession=%s\n' "$display" "$kind" >"$NOTICE_DESKTOP"
    return 0
}

tty1_session() {
    local session name tty
    while read -r session _; do
        [[ -n $session ]] || continue
        name=$(loginctl show-session "$session" -p Name --value 2>/dev/null || true)
        tty=$(loginctl show-session "$session" -p TTY --value 2>/dev/null || true)
        if [[ $name == "$GIBSON_USER" && $tty == tty1 ]]; then
            return 0
        fi
    done < <(loginctl list-sessions --no-legend 2>/dev/null || true)
    return 1
}

console_ready() {
    local uid runtime execstart out autologin=no
    uid=$(id -u "$GIBSON_USER")
    runtime=/run/user/$uid
    # agetty replaces itself with login, so the live command line no longer
    # says --autologin once the session exists. The unit's ExecStart still does.
    execstart=$(systemctl show -p ExecStart --value getty@tty1.service 2>/dev/null || true)
    if [[ $execstart == *"--autologin $GIBSON_USER"* ]] && tty1_session; then
        autologin=yes
    fi
    out=
    if [[ -S $runtime/gibson/headless.sock ]]; then
        out=$(runuser -u "$GIBSON_USER" -- env XDG_RUNTIME_DIR="$runtime" gibson-headless status 2>/dev/null || true)
    fi
    if [[ $autologin == yes && $out == *'fingerprint: '* ]]; then
        {
            printf 'autologin=yes\n'
            printf '%s\n' "$out"
        } >"$NOTICE_CONSOLE"
        return 0
    fi
    return 1
}

if [[ $cmdline == *'gibson.smoke=desktop'* ]]; then
    echo "gibson-smoke: waiting for the desktop"
    for ((i = 0; i < DESKTOP_WAIT_SECONDS; i++)); do
        if desktop_ready; then
            echo "gibson-smoke: desktop is up"
            finish
            exit 0
        fi
        sleep 1
    done
    printf 'gdm-inactive\n' >"$NOTICE_DESKTOP"
    echo "gibson-smoke: desktop did not come up" >&2
    finish
    exit 1
fi

if [[ $cmdline == *'gibson.smoke=console'* ]]; then
    echo "gibson-smoke: waiting for the console"
    for ((i = 0; i < CONSOLE_WAIT_SECONDS; i++)); do
        if console_ready; then
            echo "gibson-smoke: console is up"
            finish
            exit 0
        fi
        sleep 1
    done
    printf 'autologin=no\n' >"$NOTICE_CONSOLE"
    echo "gibson-smoke: console did not come up" >&2
    finish
    exit 1
fi

exit 0
