#!/bin/bash
# Mounts the persistence partition (filesystem label GIBSON) on /home/gibson
# before the user manager starts, and seeds it the first time. The live image's
# user is gibson, uid 1000 (the kickstart and gibson-persist.service). No such
# partition: this boot keeps nothing, and the console says so.
#
# Only that label is mounted. Other disks, including the PC's own, are left alone.

set -euo pipefail

readonly PERSIST_LABEL=GIBSON
readonly GIBSON_USER=gibson
readonly GIBSON_HOME=/home/gibson
readonly PERSIST_WAIT_SECONDS=20
readonly SEED_CONF=/usr/share/gibson/live/gibson.conf
readonly NOTICE=/run/gibson-live-notice

say() { printf 'gibson-persist: %s\n' "$*"; }

find_persist() {
    local waited=0 dev=
    while [[ $waited -lt $PERSIST_WAIT_SECONDS ]]; do
        dev=$(findfs "LABEL=$PERSIST_LABEL" 2>/dev/null || true)
        if [[ -n $dev ]]; then
            printf '%s\n' "$dev"
            return 0
        fi
        sleep 1
        waited=$((waited + 1))
    done
    return 1
}

seed_home() {
    if [[ -f $GIBSON_HOME/.config/gibson/gibson.conf ]]; then
        return 0
    fi
    install -d -o "$GIBSON_USER" -g "$GIBSON_USER" \
        "$GIBSON_HOME/.config/gibson" \
        "$GIBSON_HOME/.local/share/gibson" \
        "$GIBSON_HOME/Public"
    install -m 644 -o "$GIBSON_USER" -g "$GIBSON_USER" \
        "$SEED_CONF" "$GIBSON_HOME/.config/gibson/gibson.conf"
    say "seeded an empty persistence partition"
}

main() {
    mkdir -p "$GIBSON_HOME"
    local dev=
    if ! dev=$(find_persist); then
        say "no partition labeled $PERSIST_LABEL; this boot keeps nothing"
        printf 'No persistence partition labeled %s. This boot keeps nothing.\n' "$PERSIST_LABEL" >"$NOTICE"
        return 0
    fi
    if ! findmnt -n "$GIBSON_HOME" >/dev/null; then
        mount -o noatime "$dev" "$GIBSON_HOME"
    fi
    chown "$GIBSON_USER:$GIBSON_USER" "$GIBSON_HOME"
    chmod 755 "$GIBSON_HOME"
    seed_home
    printf 'Persistence is on (%s). Identity, config, and the shared folder survive a reboot.\n' "$dev" >"$NOTICE"
    say "mounted $dev on $GIBSON_HOME"
}

main
