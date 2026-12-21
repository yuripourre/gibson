#!/usr/bin/env bash
# Builds and installs a new Gibson from a source archive that a paired
# computer sent, then restarts the desktop on it. Gibson starts this detached
# (so it outlives the restart):
#
#   apply-update.sh <archive> <source-dir> [sender name]
#
# The archive is unpacked in a scratch folder, checked, and only the files
# that differ are copied into <source-dir> (which keeps its build/ folder, so
# only what changed is compiled); files it no longer has are removed there. The previous desktop
# is kept as gibson-desktop.prev, and the previous service as gibson.prev (`make reload`
# restarts both: the service as its systemd user service, the desktop through the extension).
# Everything is logged in ~/.local/share/gibson/update/update.log.
#
# On Windows (MSYS2's bash) the same, with gibson-desktop.exe kept as gibson-desktop.prev.exe,
# the log in %LOCALAPPDATA%\gibson\update (where Gibson's GLib keeps its data),
# and gibson-supervisor restarting Gibson (make reload).

set -Eeuo pipefail

readonly EXTENSION_UUID='gibson@supergamebuilder.com'
readonly EXTENSION_FILES=(extension.js metadata.json jobs.js settings.js prefs.js)
readonly KEPT_SUFFIX='.prev'
readonly LOG_NAME='update.log'

archive=${1:?archive}
source_dir=${2:?source folder}
sender=${3:-another computer}

windows=0
case $(uname -s) in
    MINGW* | MSYS* | CYGWIN*) windows=1 ;;
esac

if [[ $windows == 1 ]]; then
    work_dir=${XDG_DATA_HOME:-$(cygpath -u "$LOCALAPPDATA")}/gibson/update
    binary=$HOME/.local/bin/gibson-desktop.exe
    kept=$HOME/.local/bin/gibson-desktop$KEPT_SUFFIX.exe
else
    work_dir=${XDG_DATA_HOME:-$HOME/.local/share}/gibson/update
    binary=$HOME/.local/bin/gibson-desktop
    kept=$binary$KEPT_SUFFIX
fi
headless_binary=$HOME/.local/bin/gibson
log=$work_dir/$LOG_NAME
installed_extension=$HOME/.local/share/gnome-shell/extensions/$EXTENSION_UUID

mkdir -p "$work_dir"
exec >>"$log" 2>&1
echo "== $(date) update from $sender"

notify() {
    if [[ $windows == 1 ]]; then
        "$HOME/.local/bin/gibson-supervisor.exe" --notify "$1" "${2:-}" &
        return 0
    fi
    if command -v notify-send >/dev/null; then
        notify-send --app-name=Gibson "$1" "${2:-}" || true
    fi
}

fail() {
    echo "FAILED: $1"
    notify "Gibson was not updated" "$1 The details are in $log"
    exit 1
}

stage=$(mktemp -d "$work_dir/stage.XXXXXX")
if [[ $windows == 1 ]]; then
    # How gibson-update sees that this is running there (no pgrep on Windows).
    echo "$$" >"$work_dir/apply-update.pid"
    trap 'rm -rf "$stage" "$work_dir/apply-update.pid"' EXIT
else
    trap 'rm -rf "$stage"' EXIT
fi
trap 'fail "The update stopped unexpectedly."' ERR

mv -f "$archive" "$stage/update.tar.gz"
mkdir "$stage/tree"
tar -xzf "$stage/update.tar.gz" -C "$stage/tree" --no-same-owner --no-same-permissions

if [[ ! -f $stage/tree/CMakeLists.txt || ! -f $stage/tree/Makefile ]]; then
    fail "That is not a Gibson source tree."
fi
if [[ -n $(find "$stage/tree" ! -type f ! -type d -print -quit) ]]; then
    fail "The update holds links or special files, so it was refused."
fi

mkdir -p "$source_dir"
copied=0
while IFS= read -r -d '' file; do
    relative=${file#"$stage/tree/"}
    target=$source_dir/$relative
    if ! cmp -s "$file" "$target" 2>/dev/null; then
        mkdir -p "$(dirname "$target")"
        cp -f "$file" "$target"
        copied=$((copied + 1))
    fi
done < <(find "$stage/tree" -type f -print0)
echo "$copied files changed"
# What the update no longer has goes too: a file left from an older one (moved
# since, as src/ui/sharing/UpdateCommands.h was to src/share/) is found first by
# an #include beside it, and the build fails on the old declarations. The build
# folders stay, so only what changed is compiled. <source-dir> is the update's
# own copy (<update folder>/src), never a checkout someone works in.
removed=0
while IFS= read -r -d '' target; do
    relative=${target#"$source_dir/"}
    if [[ ! -e $stage/tree/$relative ]]; then
        rm -f -- "$target"
        removed=$((removed + 1))
    fi
done < <(find "$source_dir" \( -path "$source_dir/build*" -o -path "$source_dir/.cache" -o -path "$source_dir/.git" \) -prune -o -type f -print0)
echo "$removed files removed"

extension_changed=0
# Windows has no GNOME extension; gibson-supervisor restarts Gibson there. A
# computer with no screen has none installed: gibson needs no logout.
if [[ $windows == 0 && -d $installed_extension ]]; then
    for name in "${EXTENSION_FILES[@]}"; do
        if ! cmp -s "$source_dir/extension/$name" "$installed_extension/$name" 2>/dev/null; then
            extension_changed=1
        fi
    done
fi

cd "$source_dir"
make deps-check || fail "Some build tools are missing here (see the log)."
make build || fail "The new version did not build."

if [[ -f $binary ]]; then
    cp -p "$binary" "$kept"
fi
if [[ $windows == 0 && -f $headless_binary ]]; then
    cp -p "$headless_binary" "$headless_binary$KEPT_SUFFIX"
fi
make reload

if [[ $extension_changed == 1 ]]; then
    echo "extension changed: log out and back in once to finish"
    notify "Gibson was updated" "Log out and back in once to finish."
else
    notify "Gibson was updated" "Now running the version from $sender."
fi
echo "done"
