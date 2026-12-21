#!/usr/bin/env bash
# Installs a cross-built Gibson on a 64-bit Raspberry Pi (the
# gibson-rpi-arm64.tar.gz that scripts/rpi-cross.sh packs, where this is
# install.sh). The Pi's own packages supply the libraries.
#
#   ./install.sh                 install into ~/.local; open it with: gibson --windowed
#   ./install.sh --headless      also start gibson-headless as a user service
#   ./install.sh --uninstall     stop that service and remove the programs
#   PREFIX=/somewhere ./install.sh
#
# Raspberry Pi OS opens Gibson in a window. A Pi that runs GNOME also gets the
# shell extension that can make it the desktop. Settings and pairings stay in
# ~/.config/gibson and ~/.local/share/gibson.

set -euo pipefail

readonly EXT_UUID='gibson@yuripourre.github.com'
readonly UNIT_NAME=gibson-headless.service
readonly PROGRAMS=(gibson gibson-headless gibson-gen gibson-exec gibson-attach gibson-audit)
readonly SCRIPTS=(gen-dispatch gibson-run gibson-update)

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
prefix=${PREFIX:-$HOME/.local}
bin_dir=$prefix/bin
share_dir=$prefix/share/gibson
ext_dir=$HOME/.local/share/gnome-shell/extensions/$EXT_UUID
unit_dir=$HOME/.config/systemd/user
headless=0
uninstall=0

for arg in "$@"; do
    case $arg in
        --headless) headless=1 ;;
        --uninstall) uninstall=1 ;;
        -h | --help)
            sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "install.sh: unknown option $arg" >&2
            exit 2
            ;;
    esac
done

machine=$(uname -m)
packed=$(cat "$here/ARCH" 2>/dev/null || echo unknown)
if [[ $machine != aarch64 || $packed != aarch64 ]]; then
    if [[ $machine == armv7l || $machine == armv6l ]]; then
        echo "install.sh: this copy is for 64-bit Raspberry Pi OS. This Pi is running the 32-bit system ($machine)." >&2
    else
        echo "install.sh: this copy is for a 64-bit Raspberry Pi (aarch64); this machine is $machine." >&2
    fi
    exit 1
fi

if [[ ! -r /etc/os-release ]]; then
    echo "install.sh: no /etc/os-release; this copy is for Raspberry Pi OS, Debian or Ubuntu." >&2
    exit 1
fi
# shellcheck source=/dev/null
. /etc/os-release
case " ${ID:-} ${ID_LIKE:-} " in
    *" debian "* | *" raspbian "* | *" raspios "*) ;;
    *)
        echo "install.sh: this copy is for Raspberry Pi OS, Debian or Ubuntu (this system is ${ID:-unknown})." >&2
        exit 1
        ;;
esac

as_root() {
    if [[ $(id -u) -eq 0 ]]; then
        "$@"
    elif command -v sudo >/dev/null; then
        sudo "$@"
    else
        echo "install.sh: need root to install packages (sudo is not installed)" >&2
        exit 1
    fi
}

stop_service() {
    if [[ -f $unit_dir/$UNIT_NAME ]] && command -v systemctl >/dev/null; then
        systemctl --user disable --now "$UNIT_NAME" || true
        rm -f "$unit_dir/$UNIT_NAME"
        systemctl --user daemon-reload || true
    fi
}

if [[ $uninstall == 1 ]]; then
    stop_service
    for name in "${PROGRAMS[@]}" "${SCRIPTS[@]}"; do
        rm -f "$bin_dir/$name"
    done
    rm -f "$share_dir/setup-generate" "$share_dir/vps-install.sh" "$share_dir/ssh-askpass"
    rm -rf "$ext_dir"
    echo "Removed the programs. Your settings, identity and pairings stay in"
    echo "~/.config/gibson and ~/.local/share/gibson."
    exit 0
fi

[[ -f $here/runtime-packages ]] || {
    echo "install.sh: the archive has no runtime-packages list" >&2
    exit 1
}

echo "Installing the libraries Gibson links against..."
as_root env DEBIAN_FRONTEND=noninteractive apt-get update -q
resolved=()
while IFS= read -r name || [[ -n $name ]]; do
    [[ -z $name || $name == \#* ]] && continue
    if apt-cache show --no-all-versions "$name" >/dev/null 2>&1; then
        resolved+=("$name")
    elif apt-cache show --no-all-versions "${name}t64" >/dev/null 2>&1; then
        resolved+=("${name}t64")
    else
        echo "install.sh: this system has no package $name" >&2
        exit 1
    fi
done <"$here/runtime-packages"
as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y "${resolved[@]}"

install -d "$bin_dir" "$share_dir"
for name in "${PROGRAMS[@]}"; do
    rm -f "$bin_dir/$name"
    cp -p "$here/bin/$name" "$bin_dir/$name"
done
for name in "${SCRIPTS[@]}"; do
    install -m 755 "$here/bin/$name" "$bin_dir/$name"
done
cp -R "$here/share/gibson/." "$share_dir/"
install -d "$ext_dir"
install -m 644 "$here/extension/metadata.json" "$here/extension/extension.js" "$here/extension/settings.js" "$here/extension/prefs.js" "$ext_dir/"

missing=0
for name in "${PROGRAMS[@]}"; do
    if ! ldd "$bin_dir/$name" >/dev/null; then
        echo "install.sh: $name does not load on this computer:" >&2
        ldd "$bin_dir/$name" >&2 || true
        missing=1
        continue
    fi
    if ldd "$bin_dir/$name" | grep -q 'not found'; then
        echo "install.sh: $name is missing libraries:" >&2
        ldd "$bin_dir/$name" | grep 'not found' >&2
        missing=1
    fi
done
if [[ $missing == 1 ]]; then
    exit 1
fi
if ! "$bin_dir/gibson-headless" --help >/dev/null; then
    echo "install.sh: gibson-headless does not start on this computer." >&2
    exit 1
fi

if [[ ${GENERATE:-} != off ]]; then
    python3 "$share_dir/setup-generate" "$bin_dir/gen-dispatch"
fi

if [[ $headless == 1 ]]; then
    install -d "$unit_dir"
    sed "s|@BIN_DIR@|$bin_dir|g" "$share_dir/systemd/gibson-headless.service.in" >"$unit_dir/$UNIT_NAME"
    chmod 644 "$unit_dir/$UNIT_NAME"
    systemctl --user daemon-reload
    systemctl --user enable "$UNIT_NAME"
    systemctl --user restart "$UNIT_NAME"
fi

echo
echo "Installed in $prefix."
case :$PATH: in
    *:"$bin_dir":*) ;;
    *) echo "Add $bin_dir to your PATH to run the programs by name." ;;
esac
if [[ $headless == 1 ]]; then
    echo "gibson-headless runs now as a user service:"
    echo "  journalctl --user -u $UNIT_NAME -f"
    echo "  gibson-headless status | pair <computer>"
    echo "Other computers reach it by logging in with ssh as this user (sshd running, their keys in ~/.ssh/authorized_keys)."
    if command -v loginctl >/dev/null && [[ $(loginctl show-user "$USER" -p Linger --value 2>/dev/null) != yes ]]; then
        if ! sudo -n loginctl enable-linger "$USER" 2>/dev/null; then
            echo "To keep it running with nobody logged in, and start it at boot:"
            echo "  sudo loginctl enable-linger $USER"
        fi
    fi
else
    echo "On the Raspberry Pi desktop:"
    echo "  gibson --windowed"
    echo "A Pi running GNOME can make it the desktop after one login:"
    echo "  gnome-extensions enable $EXT_UUID"
    echo "A Pi with no screen: ./install.sh --headless"
fi
