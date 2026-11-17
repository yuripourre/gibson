#!/usr/bin/env bash
# Builds and installs a new Gibson from a source archive that a paired
# computer sent, then restarts the desktop on it. Gibson starts this detached
# (so it outlives the restart):
#
#   apply-update.sh <archive> <source-dir> [sender name]
#
# The archive is unpacked in a scratch folder, checked, and only the files
# that differ are copied into <source-dir> (which keeps its build/ folder, so
# only what changed is compiled). The previous binary is kept as gibson.prev.
# Everything is logged in ~/.local/share/gibson/update/update.log.

set -Eeuo pipefail

readonly EXTENSION_UUID='gibson@yuripourre.github.com'
readonly EXTENSION_FILES=(extension.js metadata.json)
readonly KEPT_SUFFIX='.prev'
readonly LOG_NAME='update.log'

archive=${1:?archive}
source_dir=${2:?source folder}
sender=${3:-another computer}

work_dir=${XDG_DATA_HOME:-$HOME/.local/share}/gibson/update
log=$work_dir/$LOG_NAME
binary=$HOME/.local/bin/gibson
installed_extension=$HOME/.local/share/gnome-shell/extensions/$EXTENSION_UUID

mkdir -p "$work_dir"
exec >>"$log" 2>&1
echo "== $(date) update from $sender"

notify() {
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
trap 'rm -rf "$stage"' EXIT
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

extension_changed=0
for name in "${EXTENSION_FILES[@]}"; do
    if ! cmp -s "$source_dir/extension/$name" "$installed_extension/$name" 2>/dev/null; then
        extension_changed=1
    fi
done

cd "$source_dir"
make deps-check || fail "Some build tools are missing here (see the log)."
make build || fail "The new version did not build."

if [[ -f $binary ]]; then
    cp -p "$binary" "$binary$KEPT_SUFFIX"
fi
make reload

if [[ $extension_changed == 1 ]]; then
    echo "extension changed: log out and back in once to finish"
    notify "Gibson was updated" "Log out and back in once to finish."
else
    notify "Gibson was updated" "Now running the version from $sender."
fi
echo "done"
