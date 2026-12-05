#!/usr/bin/env bash
# Builds Gibson's headless programs for macOS on Linux, with osxcross, and packs
# them with every library they need into
#
#   dist/gibson-headless-macos-<arch>.tar.gz
#
# which a Mac installs with no Homebrew or compiler: unpack it and run
# ./install.sh (scripts/macos-install.sh) to get gibson-headless as a launchd
# agent. (On a Mac with Homebrew, `make install-headless` builds it there instead.)
#
#   ARCH        arm64 (Apple silicon, the default) or x86_64 (Intel)
#   OSXCROSS    osxcross' target folder (default ~/osxcross/target)
#   MACOS_MIN   the oldest macOS it runs on (default 14.0, what the
#               MacPorts libraries it uses are built for)
#   BUILD_DIR   default build-macos-<arch>
#
# GLib, OpenSSL and glib-networking (GIO's TLS) come as MacPorts' binary
# packages through osxcross-macports, the first time. Its package tree holds
# one architecture: building the other one needs that tree removed first
# (rm -rf "$OSXCROSS/macports").

set -Eeuo pipefail

readonly PACKAGES=(glib2 openssl3 glib-networking)
readonly PROGRAMS=(gibson-headless gibson-gen gibson-exec gibson-attach gibson-audit)
readonly SCRIPTS=(gen-dispatch gibson-run gibson-update)
# packages.macports.org itself refuses listings to scripts; this mirror serves them.
readonly DEFAULT_MIRROR='http://www.mirrorservice.org/sites/packages.macports.org'
readonly TLS_MODULE='lib/gio/modules/libgiognutls.so'

arch=${ARCH:-arm64}
osxcross=${OSXCROSS:-$HOME/osxcross/target}
macos_min=${MACOS_MIN:-14.0}
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=${BUILD_DIR:-$source_dir/build-macos-$arch}
macports=$osxcross/macports
pkgs=$macports/pkgs

die() {
    echo "macos-cross: $*" >&2
    exit 1
}

case $arch in
    arm64 | x86_64) ;;
    *) die "ARCH is arm64 or x86_64, not $arch" ;;
esac
[[ -d $osxcross/bin ]] || die "no osxcross at $osxcross (set OSXCROSS; see https://github.com/tpoechtrager/osxcross)"
export PATH=$osxcross/bin:$PATH
export MACOSX_DEPLOYMENT_TARGET=$macos_min

cmake_launcher=$(compgen -G "$osxcross/bin/$arch-apple-darwin*-cmake" | head -n1 || true)
[[ -n $cmake_launcher ]] || die "osxcross has no $arch compiler (build it with ENABLE_ARCHS including $arch)"
host=$(basename "$cmake_launcher")
host=${host%-cmake}
tool() { echo "$osxcross/bin/$host-$1"; }

# --- The libraries, from MacPorts ---------------------------------------------

marker=$macports/gibson-arch
if [[ -f $marker && $(cat "$marker") != "$arch" ]]; then
    die "$macports holds $(cat "$marker") packages; remove it to build for $arch"
fi
if [[ ! -f $pkgs/opt/local/lib/pkgconfig/glib-2.0.pc || ! -f $pkgs/opt/local/$TLS_MODULE || ! -e $pkgs/opt/local/libexec/openssl3/lib/libcrypto.3.dylib ]]; then
    echo "Getting ${PACKAGES[*]} for $arch from MacPorts..."
    mkdir -p "$macports"
    [[ -f $macports/MIRROR ]] || printf '%s' "${MIRROR:-$DEFAULT_MIRROR}" >"$macports/MIRROR"
    osxcross-macports install "-$arch" "${PACKAGES[@]}"
fi
echo "$arch" >"$marker"
# The packages' symlinks point into /opt/local, the Mac's own: point them into the tree.
while IFS= read -r -d '' link; do
    target=$(readlink "$link")
    if [[ $target == /opt/local/* ]]; then
        ln -sfn "$pkgs$target" "$link"
    fi
done < <(find "$pkgs" -type l -print0)

# --- Build ---------------------------------------------------------------------

echo "Building for macOS $macos_min on $arch in $build_dir..."
"$cmake_launcher" -S "$source_dir" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$macos_min" \
    -DCMAKE_EXE_LINKER_FLAGS=-headerpad_max_install_names \
    -DPKG_CONFIG_EXECUTABLE="$(tool pkg-config)" \
    -DGIBSON_HEADLESS=ON -DGIBSON_TESTS=OFF >/dev/null
cmake --build "$build_dir"

# --- Pack ----------------------------------------------------------------------
#
#   bin/            the programs and scripts
#   lib/gibson/     the libraries they load (and GIO's TLS module in gio/modules),
#                   found through @rpath: @executable_path/../lib/gibson
#   share/gibson/   the data make install-files puts there, and the launchd agent

name=gibson-headless-macos-$arch
stage=$source_dir/dist/$name
rm -rf "$stage"
mkdir -p "$stage/bin" "$stage/lib/gibson/gio/modules" "$stage/share/gibson"

otool=$(tool otool)
# Each change undoes the file's signature, which it says every time: install.sh signs them all again on the Mac.
install_name_tool() {
    "$(tool install_name_tool)" "$@" 2> >(grep -v 'will invalidate the code signature' >&2)
}

# The MacPorts libraries a Mach-O file loads, as written in it (/opt/local/...).
macports_deps() {
    "$otool" -L "$1" | tail -n +2 | awk '{print $1}' | grep '^/opt/local/' || true
}

# Where a load path written in a file is in the package tree, through its symlinks.
in_tree() {
    readlink -f "$pkgs$1"
}

declare -A packed=()
queue=()

# Points every MacPorts load path in `file` at @rpath/<name>, gives it `rpath`,
# and queues each library it needs for packing.
relink() {
    local file=$1 rpath=$2 dep base
    while IFS= read -r dep; do
        [[ -n $dep ]] || continue
        base=$(basename "$dep")
        install_name_tool -change "$dep" "@rpath/$base" "$file"
        if [[ -z ${packed[$base]:-} ]]; then
            packed[$base]=1
            queue+=("$dep")
        fi
    done < <(macports_deps "$file")
    install_name_tool -add_rpath "$rpath" "$file" 2>/dev/null || true
}

for program in "${PROGRAMS[@]}"; do
    cp "$build_dir/$program" "$stage/bin/$program"
    relink "$stage/bin/$program" '@executable_path/../lib/gibson'
done
cp "$pkgs/opt/local/$TLS_MODULE" "$stage/lib/gibson/gio/modules/"
relink "$stage/lib/gibson/gio/modules/$(basename "$TLS_MODULE")" '@loader_path/../..'

while ((${#queue[@]} > 0)); do
    dep=${queue[0]}
    queue=("${queue[@]:1}")
    base=$(basename "$dep")
    source=$(in_tree "$dep")
    [[ -f $source ]] || die "MacPorts' tree has no $dep"
    cp "$source" "$stage/lib/gibson/$base"
    chmod 644 "$stage/lib/gibson/$base"
    install_name_tool -id "@rpath/$base" "$stage/lib/gibson/$base"
    relink "$stage/lib/gibson/$base" '@loader_path'
done

for script in "${SCRIPTS[@]}"; do
    install -m 755 "$source_dir/scripts/$script" "$stage/bin/$script"
done
install -m 755 "$source_dir/scripts/setup-generate" "$stage/share/gibson/setup-generate"
install -d "$stage/share/gibson/audit" "$stage/share/gibson/devices" "$stage/share/gibson/icons/devices" "$stage/share/gibson/icons/services/figure" "$stage/share/gibson/icons/workers/figure" "$stage/share/gibson/services" "$stage/share/gibson/update" "$stage/share/gibson/launchd"
install -m 644 "$source_dir"/data/audit/*.json "$source_dir/data/audit/README.md" "$stage/share/gibson/audit/"
install -m 644 "$source_dir"/data/devices/*.json "$source_dir"/data/devices/*.ini "$source_dir/data/devices/README.md" "$stage/share/gibson/devices/"
install -m 644 "$source_dir"/data/icons/*.svg "$stage/share/gibson/icons/"
install -m 644 "$source_dir"/data/icons/devices/*.glb "$stage/share/gibson/icons/devices/"
install -m 644 "$source_dir"/data/icons/services/*.glb "$stage/share/gibson/icons/services/"
install -m 644 "$source_dir"/data/icons/services/figure/*.ini "$source_dir"/data/icons/services/figure/*.glb "$stage/share/gibson/icons/services/figure/"
install -m 644 "$source_dir"/data/icons/workers/figure/*.ini "$source_dir"/data/icons/workers/figure/*.glb "$stage/share/gibson/icons/workers/figure/"
install -m 644 "$source_dir"/data/services/*.ini "$stage/share/gibson/services/"
install -m 755 "$source_dir/scripts/apply-update.sh" "$stage/share/gibson/update/apply-update.sh"
install -m 644 "$source_dir"/data/launchd/*.plist.in "$stage/share/gibson/launchd/"
install -m 755 "$source_dir/scripts/macos-install.sh" "$stage/install.sh"
echo "$arch" >"$stage/ARCH"
git -C "$source_dir" describe --always --dirty 2>/dev/null >"$stage/VERSION" || true

# Nothing may still load from /opt/local: the Mac has no MacPorts.
for file in "$stage"/bin/* "$stage"/lib/gibson/*.dylib "$stage/lib/gibson/gio/modules/"*; do
    if "$otool" -L "$file" 2>/dev/null | tail -n +2 | grep -q '/opt/local/'; then
        die "$file still loads from /opt/local"
    fi
done

tar -czf "$source_dir/dist/$name.tar.gz" -C "$source_dir/dist" "$name"
echo
echo "Packed dist/$name.tar.gz ($(du -h "$source_dir/dist/$name.tar.gz" | cut -f1), ${#packed[@]} libraries)."
echo "On the Mac: tar -xzf $name.tar.gz && $name/install.sh"
