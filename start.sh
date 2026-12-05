#!/usr/bin/env bash
# Opens Gibson in its own window. The desktop extension and gibson-headless
# share one lock, and only the process that holds it draws the other computers.
# They step aside for this window and come back when it closes.

set -euo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
readonly DESKTOP_BIN=${PREFIX:-$HOME/.local}/bin/gibson
readonly SHELL_DEST=org.gnome.Shell
readonly SHELL_PATH=/io/github/yuripourre/Gibson/Shell
readonly SHELL_IFACE=io.github.yuripourre.Gibson.Shell
readonly EXTENSION_UUID=gibson@yuripourre.github.com
readonly HEADLESS_UNIT=gibson-headless.service
readonly STOP_WAIT_STEPS=25
readonly STOP_WAIT_SECONDS=0.2

cd "$ROOT"

stood_aside=0
disabled_extension=0
headless_was_active=0

shell_call() {
    gdbus call --session --dest "$SHELL_DEST" --object-path "$SHELL_PATH" \
        --method "${SHELL_IFACE}.${1}" "${2}"
}

extension_call() {
    gdbus call --session --dest "$SHELL_DEST" --object-path /org/gnome/Shell \
        --method "org.gnome.Shell.Extensions.${1}" "$EXTENSION_UUID"
}

wait_until() {
    local step
    for ((step = 0; step < STOP_WAIT_STEPS; ++step)); do
        if "$@"; then
            return 0
        fi
        sleep "$STOP_WAIT_SECONDS"
    done
    return 1
}

wait_until_gone() {
    local step
    for ((step = 0; step < STOP_WAIT_STEPS; ++step)); do
        if ! "$@"; then
            return 0
        fi
        sleep "$STOP_WAIT_SECONDS"
    done
    return 1
}

exact_running() {
    pgrep -xf "$1" >/dev/null 2>&1
}

stop_exact() {
    local bin=$1
    if [[ ! -x $bin ]] || ! exact_running "$bin"; then
        return 0
    fi
    pkill -xf "$bin" || true
    if ! wait_until_gone exact_running "$bin"; then
        pkill -9 -xf "$bin" || true
        wait_until_gone exact_running "$bin" || true
    fi
}

built_window_pids() {
    local pid exe
    for pid in $(pgrep -x gibson || true); do
        exe=$(readlink "/proc/${pid}/exe" 2>/dev/null || true)
        exe=${exe%" (deleted)"}
        if [[ $exe == "${ROOT}/build/gibson" ]]; then
            printf '%s\n' "$pid"
        fi
    done
}

built_window_running() {
    [[ -n $(built_window_pids) ]]
}

signal_built_windows() {
    local signal=$1 pid
    while read -r pid; do
        [[ -n $pid ]] || continue
        kill -s "$signal" "$pid" 2>/dev/null || true
    done < <(built_window_pids)
}

stop_built_window() {
    signal_built_windows TERM
    if ! wait_until_gone built_window_running; then
        signal_built_windows KILL
        wait_until_gone built_window_running || true
    fi
}

restore() {
    local status=$?
    trap - EXIT
    if [[ $stood_aside -eq 1 ]]; then
        shell_call SetHeadlessOnly false >/dev/null 2>&1 || true
    fi
    if [[ $disabled_extension -eq 1 ]]; then
        extension_call EnableExtension >/dev/null 2>&1 || true
    fi
    if [[ $stood_aside -eq 1 || $disabled_extension -eq 1 ]]; then
        wait_until exact_running "$DESKTOP_BIN" || true
    fi
    if [[ $headless_was_active -eq 1 ]]; then
        systemctl --user start "$HEADLESS_UNIT" || true
    fi
    exit "$status"
}

make build

trap restore EXIT

if shell_call SetHeadlessOnly true >/dev/null 2>&1; then
    stood_aside=1
else
    reply=$(extension_call DisableExtension 2>/dev/null || true)
    if [[ $reply == *true* ]]; then
        disabled_extension=1
    fi
fi

if command -v systemctl >/dev/null 2>&1 && systemctl --user is-active --quiet "$HEADLESS_UNIT" 2>/dev/null; then
    headless_was_active=1
    systemctl --user stop "$HEADLESS_UNIT"
fi

stop_exact "$DESKTOP_BIN"
if path_bin=$(command -v gibson 2>/dev/null); then
    if [[ $path_bin != "$DESKTOP_BIN" ]]; then
        stop_exact "$path_bin"
    fi
fi
stop_built_window

if [[ $stood_aside -eq 1 || $disabled_extension -eq 1 || $headless_was_active -eq 1 ]]; then
    printf 'The other Gibson on this computer is stepping aside so this window can see the other computers.\n'
fi

set +e
make dev
status=$?
set -e
exit "$status"
