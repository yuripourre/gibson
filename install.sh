#!/usr/bin/env bash
# Installs everything Gibson needs, then builds and installs it.
#
#   ./install.sh              packages, then `make install` (binaries in ~/.local, GNOME extension)
#   ./install.sh --deps-only  packages only
#
# Fedora, and systems whose os-release says they are Fedora-like. On Windows,
# from an MSYS2 UCRT64 shell, the same script installs the pacman packages
# from the README and then runs `make install`.
#
# The first install still needs one logout before the extension can start
# Gibson as the desktop. `make install` prints that step. Run this again
# after a pull: if the extension is already enabled it reloads the desktop
# onto the new build.

set -euo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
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

# MSYS2 UCRT64, the same set as the README's pacman line, plus Python for
# setup-generate. MINGW_PACKAGE_PREFIX is set by the UCRT64 shell.
readonly MSYS_TOOLS=(make python)

say() { printf '==> %s\n' "$*"; }
die() { printf 'install: %s\n' "$*" >&2; exit 1; }

usage() {
    sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'
}

deps_only=0
for arg in "$@"; do
    case $arg in
        --deps-only) deps_only=1 ;;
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
    [[ -f /etc/os-release ]] || die "no /etc/os-release; this script installs packages on Fedora"
    # shellcheck source=/dev/null
    . /etc/os-release
    local like=${ID_LIKE:-}
    if [[ ${ID:-} != fedora && $like != *fedora* ]]; then
        die "package install is written for Fedora (this system is ${ID:-unknown}). On Fedora: sudo dnf install ${FEDORA_PACKAGES[*]}"
    fi
    command -v dnf >/dev/null || die "dnf is not installed"
    command -v rpm >/dev/null || die "rpm is not installed"

    local missing=() pkg
    for pkg in "${FEDORA_PACKAGES[@]}"; do
        rpm -q --quiet "$pkg" || missing+=("$pkg")
    done
    if [[ ${#missing[@]} -eq 0 ]]; then
        say "Fedora packages already installed"
        return
    fi
    say "installing ${missing[*]}"
    as_root dnf install -y "${missing[@]}"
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
        install_msys_packages
    else
        install_fedora_packages
    fi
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
if [[ $deps_only -eq 0 ]]; then
    install_gibson
fi
