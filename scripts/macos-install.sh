#!/bin/bash
# Installs a cross-built Gibson for a Mac with no screen in use (the
# gibson-headless-macos-<arch>.tar.gz that scripts/macos-cross.sh packs, where
# this is install.sh) and starts gibson-headless as a launchd agent:
#
#   ./install.sh                 install into ~/.local and start the agent
#   ./install.sh --no-service    only the files (run gibson-headless yourself)
#   ./install.sh --uninstall     stop the agent and remove what it installed
#   PREFIX=/somewhere ./install.sh
#
# The programs carry their libraries (GLib, OpenSSL, GnuTLS for GIO's TLS) in
# lib/gibson, so nothing else needs installing. They are signed again here,
# ad hoc: rewriting where they find their libraries undid the linker's
# signature, and Apple silicon runs no unsigned code.

set -euo pipefail

readonly LABEL='io.github.yuripourre.gibson-headless'
readonly PROGRAMS=(gibson-headless gibson-gen gibson-exec gibson-attach gibson-audit)
readonly SCRIPTS=(gen-dispatch gibson-run gibson-update)

here=$(cd "$(dirname "$0")" && pwd)
prefix=${PREFIX:-$HOME/.local}
bin_dir=$prefix/bin
lib_dir=$prefix/lib/gibson
share_dir=$prefix/share/gibson
agent_dir=$HOME/Library/LaunchAgents
agent=$agent_dir/$LABEL.plist
log=$HOME/Library/Logs/gibson-headless.log
service=1
uninstall=0

for arg in "$@"; do
    case $arg in
        --no-service) service=0 ;;
        --uninstall) uninstall=1 ;;
        -h | --help)
            sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "install.sh: unknown option $arg" >&2
            exit 2
            ;;
    esac
done

if [[ $(uname -s) != Darwin ]]; then
    echo "install.sh: this copy is for macOS; on Linux run make install-headless from the source." >&2
    exit 1
fi

# The launchd domain this user's agents run in: the login session's, or the
# user's own when nobody is logged in at the screen (over SSH).
domain() {
    local uid
    uid=$(id -u)
    if launchctl print "gui/$uid" >/dev/null 2>&1; then
        echo "gui/$uid"
    else
        echo "user/$uid"
    fi
}

stop_agent() {
    launchctl bootout "$(domain)/$LABEL" 2>/dev/null || true
}

if [[ $uninstall == 1 ]]; then
    stop_agent
    rm -f "$agent"
    for name in "${PROGRAMS[@]}" "${SCRIPTS[@]}"; do
        rm -f "$bin_dir/$name"
    done
    rm -rf "$lib_dir"
    echo "Removed the agent and the programs. Your settings, identity and pairings stay in"
    echo "~/.config/gibson and ~/.local/share/gibson."
    exit 0
fi

arch=$(uname -m)
packed=$(cat "$here/ARCH" 2>/dev/null || echo unknown)
if [[ $packed != "$arch" ]]; then
    echo "install.sh: this copy was built for $packed, and this Mac is $arch." >&2
    echo "Build one for it with ARCH=$arch scripts/macos-cross.sh." >&2
    exit 1
fi

# A downloaded copy is quarantined: Gatekeeper would stop each program and library.
xattr -dr com.apple.quarantine "$here" 2>/dev/null || true

install -d "$bin_dir" "$lib_dir" "$share_dir"
# Replaced, not written over: a running gibson-headless keeps its old copy mapped.
rm -rf "$lib_dir.new"
cp -R "$here/lib/gibson" "$lib_dir.new"
rm -rf "$lib_dir"
mv "$lib_dir.new" "$lib_dir"
for name in "${PROGRAMS[@]}"; do
    rm -f "$bin_dir/$name"
    cp -p "$here/bin/$name" "$bin_dir/$name"
done
for name in "${SCRIPTS[@]}"; do
    install -m 755 "$here/bin/$name" "$bin_dir/$name"
done
cp -R "$here/share/gibson/." "$share_dir/"

echo "Signing the programs and their libraries (ad hoc)..."
while IFS= read -r -d '' file; do
    if file -b "$file" | grep -q 'Mach-O'; then
        codesign --force --sign - "$file" 2>/dev/null || {
            echo "install.sh: could not sign $file" >&2
            exit 1
        }
    fi
done < <(find "$bin_dir" "$lib_dir" -type f -print0)

if ! "$bin_dir/gibson-headless" --help >/dev/null; then
    echo "install.sh: gibson-headless does not start on this Mac (see the error above)." >&2
    exit 1
fi

# Jobs from paired computers (gen-dispatch's run worker), as make install-files
# does. Needs a real python3: without the command line tools it is only a stub
# that asks to install them.
if xcode-select -p >/dev/null 2>&1 && command -v python3 >/dev/null; then
    python3 "$share_dir/setup-generate" "$bin_dir/gen-dispatch" || true
fi

if [[ $service == 0 ]]; then
    echo
    echo "Installed in $prefix. Run $bin_dir/gibson-headless to start it."
    exit 0
fi

install -d "$agent_dir" "$(dirname "$log")"
sed -e "s|@BIN_DIR@|$bin_dir|g" -e "s|@LOG@|$log|g" "$share_dir/launchd/$LABEL.plist.in" >"$agent"
chmod 644 "$agent"
stop_agent
launchctl bootstrap "$(domain)" "$agent"
launchctl enable "$(domain)/$LABEL" 2>/dev/null || true

echo
echo "Installed. gibson-headless runs now as a launchd agent ($LABEL):"
echo "  tail -f $log     its log"
echo "  gibson-headless status | pair <computer>"
echo "Other computers reach it by logging in with ssh: turn on Remote Login (System Settings,"
echo "General, Sharing) and put their keys in ~/.ssh/authorized_keys."
case :$PATH: in
    *:"$bin_dir":*) ;;
    *) echo "Add $bin_dir to your PATH to type those (it is not on it now)." ;;
esac
echo "It starts at every login. For a Mac nobody logs in to, turn on automatic login"
echo "(System Settings, Users & Groups), or the agent waits for the first login."
echo "If other computers do not see this one, allow gibson-headless in System Settings,"
echo "Privacy & Security, Local Network, and allow incoming connections in the firewall."
