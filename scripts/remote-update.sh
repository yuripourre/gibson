#!/usr/bin/env bash
# Updates Gibson on another computer over SSH, without Git: sends this source
# tree with rsync, builds it there, keeps the previous binary for rollback and
# reloads the desktop. Run it through `make remote-update REMOTE=user@host`.
#
#   REMOTE       ssh target, the same user that runs the desktop there (required)
#   REMOTE_DIR   where the source lives there (default ~/git/gibson)
#   DRY          1 to only list what would be sent, then stop
#   SSH_OPTS     options for ssh and rsync's ssh, such as "-p 2222 -i ~/.ssh/key"
#   NO_RELOAD    1 to send and build only: nothing is installed or restarted there, so what
#                is running (jobs included) is left alone; run it again without it to finish

set -euo pipefail

readonly DEFAULT_REMOTE_DIR='~/git/gibson'
readonly EXTENSION_UUID='gibson@supergamebuilder.com'
readonly REMOTE_BIN='$HOME/.local/bin/gibson-desktop'
readonly EXTENSION_FILES=(extension.js metadata.json jobs.js settings.js prefs.js)

remote="${REMOTE:-}"
remote_dir="${REMOTE_DIR:-$DEFAULT_REMOTE_DIR}"
dry="${DRY:-0}"
no_reload="${NO_RELOAD:-0}"
# Word-split on purpose: SSH_OPTS is a list of ssh options.
read -r -a ssh_opts <<<"${SSH_OPTS:-}"
ssh_cmd=(ssh "${ssh_opts[@]}")

if [[ -z "$remote" ]]; then
    echo "usage: make remote-update REMOTE=user@host [REMOTE_DIR=~/git/gibson] [DRY=1]" >&2
    exit 2
fi

source_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/"

# Checksums, and the receive time as the modification time, so a file that is
# older than the remote's last build still triggers a rebuild. The anchored
# excludes keep the remote's own build/ (so builds stay incremental).
rsync_args=(-rlpzc --no-times --delete -i -e "${ssh_cmd[*]}")
# What is not source is listed once, in source-excludes.txt (anchored to the top folder).
while IFS= read -r name; do
    case "$name" in '' | '#'*) continue ;; esac
    rsync_args+=("--exclude=/$name/")
done < "$source_dir/scripts/source-excludes.txt"

echo "==> Source: $source_dir"
echo "==> Target: $remote:$remote_dir"

"${ssh_cmd[@]}" "$remote" "mkdir -p $remote_dir"

if [[ "$dry" == "1" ]]; then
    echo "==> Dry run: nothing is changed"
    rsync "${rsync_args[@]}" --dry-run "$source_dir" "$remote:$remote_dir/"
    exit 0
fi

echo "==> Sending source"
rsync "${rsync_args[@]}" "$source_dir" "$remote:$remote_dir/"

# Compare the new extension with the one installed there, before installing.
extension_check="installed=\$HOME/.local/share/gnome-shell/extensions/$EXTENSION_UUID; cd $remote_dir"
for file in "${EXTENSION_FILES[@]}"; do
    extension_check+=" && cmp -s extension/$file \"\$installed/$file\""
done
if "${ssh_cmd[@]}" "$remote" "$extension_check"; then
    extension_changed=0
else
    extension_changed=1
fi

echo "==> Building"
"${ssh_cmd[@]}" "$remote" "cd $remote_dir && make deps-check && make build"

if [[ "$no_reload" == "1" ]]; then
    echo
    echo "Built on $remote; nothing was installed or restarted. To finish: run this again without NO_RELOAD."
    exit 0
fi

echo "==> Keeping the previous binary as gibson-desktop.prev"
"${ssh_cmd[@]}" "$remote" "if [ -f $REMOTE_BIN ]; then cp -p $REMOTE_BIN $REMOTE_BIN.prev; fi"

echo "==> Installing and reloading"
"${ssh_cmd[@]}" "$remote" "cd $remote_dir && make reload"

echo
echo "Done. Check it with:"
echo "  ssh $remote 'pgrep -a gibson; journalctl --user -t gibson -n 20 --no-pager'"
echo "Roll back with:"
echo "  ssh $remote 'mv -f $REMOTE_BIN.prev $REMOTE_BIN && pkill -xf $REMOTE_BIN'"
if [[ "$extension_changed" == "1" ]]; then
    echo
    echo "The extension differs from the one installed there (or is not installed yet):"
    echo "log out and back in on $remote, then run: gnome-extensions enable $EXTENSION_UUID"
fi