#!/usr/bin/env bash
# Installs everything Gibson needs, then builds and installs it.
#
#   ./install.sh              packages, then `make install` (binaries in ~/.local, GNOME extension)
#   ./install.sh --headless   for a computer with no screen: fewer packages (no GTK), then
#                             `make install-headless` (the gibson-headless user service, kept
#                             running with nobody logged in)
#   ./install.sh --deps-only  packages only (with --headless: the headless ones)
#
# Fedora, and systems whose os-release says they are Fedora-like; with
# --headless also Debian and Ubuntu. On Windows, from an MSYS2 UCRT64 shell,
# the same script installs the pacman packages from the README and then runs
# `make install`.
#
# On Linux it also makes this computer's SSH key when it has none: Gibson logs
# in to the other computers with it. A key that is there already is left alone.
#
# The first install still needs one logout before the extension can start
# Gibson as the desktop. `make install` prints that step. Run this again
# after a pull: if the extension is already enabled it reloads the desktop
# onto the new build.

set -euo pipefail

# (Sent on stdin, as vps-install.sh does for the packages, it has no file: then here.)
readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)
readonly EXT_UUID='gibson@yuripourre.github.com'

# What `make deps-check` and `make install` need. The -devel packages pull in
# the libraries Gibson links; glib-networking is Gio's TLS (sharing); python3
# writes the generate settings; tmux is the browser terminals.
readonly FEDORA_PACKAGES=(
    gtk4-devel
    libepoxy-devel
    pango-devel
    gdk-pixbuf2-devel
    openssl-devel
    pipewire-devel
    glib-networking
    gtest-devel
    cmake
    ninja-build
    gcc-c++
    make
    pkgconf-pkg-config
    python3
    tmux
)

# With --headless: what `make install-headless HEADLESS=ON` needs, no display
# libraries; rsync is how vps-install.sh and `make remote-update` send the source.
readonly FEDORA_HEADLESS_PACKAGES=(
    glib2-devel
    openssl-devel
    glib-networking
    cmake
    ninja-build
    gcc-c++
    make
    pkgconf-pkg-config
    python3
    rsync
)
readonly DEBIAN_HEADLESS_PACKAGES=(
    build-essential
    cmake
    ninja-build
    pkg-config
    libglib2.0-dev
    libssl-dev
    glib-networking
    python3
    rsync
)

# MSYS2 UCRT64, the same set as the README's pacman line, plus Python for
# setup-generate. MINGW_PACKAGE_PREFIX is set by the UCRT64 shell.
readonly MSYS_TOOLS=(make python)

# The keys ssh offers by itself, in the order Gibson looks for them (KeyNames in
# HostActions.cpp); the first is the one made when there is none.
readonly SSH_KEY_NAMES=(id_ed25519 id_ecdsa id_rsa)

say() { printf '==> %s\n' "$*"; }
die() { printf 'install: %s\n' "$*" >&2; exit 1; }

usage() {
    sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'
}

deps_only=0
headless=0
for arg in "$@"; do
    case $arg in
        --deps-only) deps_only=1 ;;
        --headless) headless=1 ;;
        -h | --help) usage; exit 0 ;;
        *) die "unknown argument: $arg (see --help)" ;;
    esac
done

msys=0
case $(uname -s) in
    MINGW* | MSYS* | CYGWIN*) msys=1 ;;
esac

as_root() {
    if [[ $(id -u) -eq 0 ]]; then
        "$@"
    elif command -v sudo >/dev/null; then
        sudo "$@"
    else
        die "need root to install packages (sudo is not installed)"
    fi
}

install_fedora_packages() {
    local wanted=("$@")
    command -v dnf >/dev/null || die "dnf is not installed"
    command -v rpm >/dev/null || die "rpm is not installed"

    local missing=() pkg
    for pkg in "${wanted[@]}"; do
        rpm -q --quiet "$pkg" || missing+=("$pkg")
    done
    if [[ ${#missing[@]} -eq 0 ]]; then
        say "Fedora packages already installed"
        return
    fi
    say "installing ${missing[*]}"
    as_root dnf install -y "${missing[@]}"
}

install_debian_packages() {
    local wanted=("$@")
    command -v apt-get >/dev/null || die "apt-get is not installed"
    local missing=() pkg
    for pkg in "${wanted[@]}"; do
        dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null | grep -q 'install ok installed' || missing+=("$pkg")
    done
    if [[ ${#missing[@]} -eq 0 ]]; then
        say "packages already installed"
        return
    fi
    say "installing ${missing[*]}"
    as_root env DEBIAN_FRONTEND=noninteractive apt-get update -q
    as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y -q "${missing[@]}"
}

install_linux_packages() {
    [[ -f /etc/os-release ]] || die "no /etc/os-release; this script installs packages on Fedora (and, with --headless, Debian and Ubuntu)"
    # shellcheck source=/dev/null
    . /etc/os-release
    local family=" ${ID:-} ${ID_LIKE:-} "
    if [[ $family == *" fedora "* || $family == *" rhel "* ]]; then
        if [[ $headless -eq 1 ]]; then
            install_fedora_packages "${FEDORA_HEADLESS_PACKAGES[@]}"
        elif [[ $family == *" fedora "* ]]; then
            install_fedora_packages "${FEDORA_PACKAGES[@]}"
        else
            die "the desktop is built on Fedora (this system is ${ID:-unknown}); for a computer with no screen: ./install.sh --headless"
        fi
    elif [[ $family == *" debian "* || $family == *" ubuntu "* ]]; then
        [[ $headless -eq 1 ]] || die "on ${ID:-this system} only the headless Gibson is set up here: ./install.sh --headless"
        install_debian_packages "${DEBIAN_HEADLESS_PACKAGES[@]}"
    else
        die "package install is written for Fedora (and, with --headless, Debian and Ubuntu); this system is ${ID:-unknown}. On Fedora: sudo dnf install ${FEDORA_PACKAGES[*]}"
    fi
}

install_msys_packages() {
    command -v pacman >/dev/null || die "pacman is not installed; run this from an MSYS2 UCRT64 shell"
    local prefix=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64}
    local packages=(
        "${prefix}-gtk4"
        "${prefix}-libepoxy"
        "${prefix}-pango"
        "${prefix}-gdk-pixbuf2"
        "${prefix}-openssl"
        "${prefix}-cmake"
        "${prefix}-ninja"
        "${prefix}-gcc"
        "${prefix}-gtest"
        "${MSYS_TOOLS[@]}"
    )
    say "installing ${packages[*]}"
    pacman -S --needed --noconfirm "${packages[@]}"
}

install_packages() {
    if [[ $msys -eq 1 ]]; then
        [[ $headless -eq 0 ]] || die "gibson-headless is for Linux"
        install_msys_packages
    else
        install_linux_packages
    fi
}

# Gibson reaches other computers by logging in with ssh, unattended: so the key
# has no passphrase. Never replaces a key, and never fails the install.
ensure_ssh_key() {
    local folder=$HOME/.ssh name
    for name in "${SSH_KEY_NAMES[@]}"; do
        if [[ -e $folder/$name || -e $folder/$name.pub ]]; then
            say "SSH key already there: $folder/$name"
            return
        fi
    done
    local key=$folder/${SSH_KEY_NAMES[0]}
    if ! command -v ssh-keygen >/dev/null; then
        say "no SSH key, and ssh-keygen is not installed; once it is, run: ssh-keygen -t ed25519"
        return
    fi
    if ! { mkdir -p "$folder" && chmod 700 "$folder" && ssh-keygen -q -t ed25519 -N '' -C gibson -f "$key" </dev/null; }; then
        say "could not make an SSH key; run: ssh-keygen -t ed25519"
        return
    fi
    say "made this computer's SSH key: $key"
}

say_ssh_next_step() {
    say "to reach another computer from Gibson, give it this one's key, once for each:"
    say "  ssh-copy-id user@computer     (and the same from there, for it to reach this one)"
}

install_headless() {
    cd "$ROOT"
    make deps-check HEADLESS=ON
    # Its service runs with nobody logged in, and starts at boot.
    local user=${USER:-$(id -un)}
    if command -v loginctl >/dev/null && [[ $(loginctl show-user "$user" -p Linger --value 2>/dev/null) != yes ]]; then
        say "keeping $user's services running with nobody logged in (loginctl enable-linger)"
        as_root loginctl enable-linger "$user" || say "could not; run: sudo loginctl enable-linger $user"
    fi
    make install-headless HEADLESS=ON
}

install_gibson() {
    cd "$ROOT"
    make deps-check
    if command -v gnome-extensions >/dev/null && gnome-extensions list --enabled 2>/dev/null | grep -qx "$EXT_UUID"; then
        say "extension is enabled; installing and reloading the desktop"
        make reload
    else
        make install
    fi
    say "to open it in a window without logging out: make dev"
}

install_packages
if [[ $deps_only -eq 0 && $msys -eq 0 ]]; then
    ensure_ssh_key
fi
if [[ $deps_only -eq 0 && $headless -eq 1 ]]; then
    install_headless
elif [[ $deps_only -eq 0 ]]; then
    install_gibson
fi
if [[ $deps_only -eq 0 && $msys -eq 0 ]]; then
    say_ssh_next_step
fi
