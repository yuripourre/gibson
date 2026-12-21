#!/usr/bin/env bash
# Builds Gibson for a 64-bit Raspberry Pi on a faster computer and packs it into
#
#   dist/gibson-rpi-arm64.tar.gz
#
# which the Pi installs with scripts/rpi-install.sh (that file is install.sh in
# the archive): the Pi's own packages supply GTK 4 and the other libraries, and
# the programs go into ~/.local. Linked against Debian 13 (trixie). Raspberry Pi
# OS's current 64-bit release is that Debian, and Gibson's window needs GTK 4.10
# or newer, which Debian 12 does not ship.
#
#   SUITE    Debian suite to link against (default trixie)
#   MIRROR   default https://deb.debian.org/debian
#   CACHE    downloaded packages and the sysroot (default ~/.cache/gibson/rpi-<suite>-arm64)
#   BUILD_DIR  default build-rpi-<suite>-arm64
#
# Nothing is installed on this computer: clang and lld cross-compile against a
# sysroot unpacked from Debian's arm64 packages.

set -Eeuo pipefail

readonly DEFAULT_SUITE=trixie
readonly DEFAULT_MIRROR='https://deb.debian.org/debian'
readonly PROGRAMS=(gibson-desktop gibson gibson-gen gibson-exec gibson-attach gibson-audit)
readonly SCRIPTS=(gen-dispatch gibson-run gibson-update)
readonly EXTRA_PACKAGES=(glib-networking librsvg2-common python3 ca-certificates)

suite=${SUITE:-$DEFAULT_SUITE}
mirror=${MIRROR:-$DEFAULT_MIRROR}
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cache=${CACHE:-$HOME/.cache/gibson/rpi-$suite-arm64}
sysroot=$cache/sysroot
build_dir=${BUILD_DIR:-$source_dir/build-rpi-$suite-arm64}

die() {
    echo "rpi-cross: $*" >&2
    exit 1
}

[[ $suite =~ ^[a-z][a-z0-9-]*$ ]] || die "SUITE is a Debian suite name, not $suite"
for tool in clang++ ld.lld pkg-config python3 ar tar readelf file; do
    command -v "$tool" >/dev/null || die "this computer needs $tool"
done

echo "Preparing a $suite arm64 sysroot in $cache..."
python3 - "$mirror" "$suite" "$cache" "$sysroot" <<'PY'
import gzip
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed

mirror, suite, cache, sysroot = sys.argv[1:5]
download_jobs = 8
user_agent = "gibson-rpi-cross"

skip_exact = {
    "make", "dpkg", "cmake", "ninja-build", "git", "build-essential",
    "libc-dev-bin", "pkg-config", "pkgconf", "autoconf", "automake",
    "libtool", "m4", "quilt", "debhelper", "dh-autoreconf", "gettext",
    "intltool-debian", "po-debconf", "gobject-introspection", "gtk-doc-tools",
    "adwaita-icon-theme", "hicolor-icon-theme",
    "gtk-update-icon-cache", "openssl", "ca-certificates", "sensible-utils",
    "debconf", "debianutils", "iso-codes",
}
skip_prefixes = (
    "gcc-", "g++-", "cpp-", "binutils", "gdb", "perl", "python", "ruby",
    "manpages", "gir1.2-", "llvm-",
)


def wanted(name):
    if name in skip_exact or name.endswith("-doc") or name.endswith("-docs"):
        return False
    return not name.startswith(skip_prefixes)


def parse_packages(text):
    found = {}
    current = {}
    last_key = None
    for line in text.splitlines():
        if line == "":
            name = current.get("Package")
            if name and current.get("Filename"):
                found[name] = current
            current = {}
            last_key = None
            continue
        if line.startswith((" ", "\t")) and last_key:
            current[last_key] += " " + line.strip()
            continue
        key, _, value = line.partition(":")
        if not value and key not in line:
            continue
        current[key] = value.strip()
        last_key = key
    name = current.get("Package")
    if name and current.get("Filename"):
        found[name] = current
    return found


def tokens(field):
    names = []
    for part in field.split(","):
        piece = part.strip()
        if not piece:
            continue
        name = piece.split()[0].split(":")[0]
        if name:
            names.append(name)
    return names


def dep_groups(field):
    groups = []
    for part in field.split(","):
        alternatives = []
        for alt in part.split("|"):
            piece = alt.strip()
            if not piece:
                continue
            name = piece.split()[0].split(":")[0]
            if name:
                alternatives.append(name)
        if alternatives:
            groups.append(alternatives)
    return groups


def fetch(url, dest):
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    if os.path.isfile(dest) and os.path.getsize(dest) > 0:
        with open(dest, "rb") as handle:
            if not dest.endswith(".deb") or handle.read(8) == b"!<arch>\n":
                return
    tmp = dest + ".part"
    last_error = None
    for attempt in range(1, 4):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": user_agent})
            with urllib.request.urlopen(request, timeout=180) as response, open(tmp, "wb") as out:
                shutil.copyfileobj(response, out, length=256 * 1024)
            os.replace(tmp, dest)
            return
        except Exception as error:
            last_error = error
            time.sleep(attempt)
    raise SystemExit(f"rpi-cross: download failed: {url}: {last_error}")


def load_index(arch):
    name = f"Packages-{arch}.gz"
    path = os.path.join(cache, name)
    url = f"{mirror}/dists/{suite}/main/binary-{arch}/Packages.gz"
    print(f"reading {suite} {arch} package index", file=sys.stderr)
    fetch(url, path)
    with gzip.open(path, "rt", encoding="utf-8", errors="replace") as handle:
        return parse_packages(handle.read())


packages = {}
packages.update(load_index("all"))
packages.update(load_index("arm64"))

gcc_majors = []
for name in packages:
    match = re.fullmatch(r"libstdc\+\+-(\d+)-dev", name)
    if match:
        gcc_majors.append(int(match.group(1)))
if not gcc_majors:
    raise SystemExit(f"rpi-cross: {suite} has no libstdc++ for arm64")
gcc_major = max(gcc_majors)
seeds = [
    "libc6-dev",
    "linux-libc-dev",
    f"libstdc++-{gcc_major}-dev",
    f"libgcc-{gcc_major}-dev",
    "libatomic1",
    "libglib2.0-dev",
    "libgtk-4-dev",
    "libepoxy-dev",
    "libpango1.0-dev",
    "libgdk-pixbuf-2.0-dev",
    "libssl-dev",
    "libpipewire-0.3-dev",
]
for seed in seeds:
    if seed not in packages:
        raise SystemExit(f"rpi-cross: {suite} has no package {seed}")

provides = {}
for name, meta in packages.items():
    for provided in tokens(meta.get("Provides", "")):
        provides.setdefault(provided, []).append(name)


def resolve(name):
    meta = packages.get(name)
    if meta and meta.get("Filename"):
        return name
    for provider in provides.get(name, []):
        meta = packages.get(provider)
        if meta and meta.get("Filename") and wanted(provider):
            return provider
    return None


def choose(group):
    for alternative in group:
        resolved = resolve(alternative)
        if resolved and wanted(resolved):
            return resolved
    return None


selected = []
seen = set()
queue = list(seeds)
while queue:
    name = queue.pop()
    if name in seen:
        continue
    resolved = resolve(name)
    if resolved is None:
        continue
    if resolved in seen:
        continue
    seen.add(resolved)
    if not wanted(resolved):
        continue
    selected.append(resolved)
    meta = packages[resolved]
    groups = dep_groups(meta.get("Depends", "")) + dep_groups(meta.get("Pre-Depends", ""))
    for group in groups:
        chosen = choose(group)
        if chosen:
            queue.append(chosen)

selected.sort()
identity = "\n".join(f"{name} {packages[name]['Version']}" for name in selected)
digest = hashlib.sha256(identity.encode()).hexdigest()
stamp_path = os.path.join(cache, "sysroot.stamp")
so_path = os.path.join(cache, "so-packages.tsv")
libc_paths = (
    os.path.join(sysroot, "lib/aarch64-linux-gnu/libc.so.6"),
    os.path.join(sysroot, "usr/lib/aarch64-linux-gnu/libc.so.6"),
)


def libc_ready():
    return any(os.path.exists(path) for path in libc_paths)


if os.path.isfile(stamp_path) and open(stamp_path).read().strip() == digest and libc_ready() and os.path.isfile(so_path):
    print(f"sysroot is ready ({len(selected)} packages)", file=sys.stderr)
    raise SystemExit(0)

total_bytes = sum(int(packages[name].get("Size", "0")) for name in selected)
print(f"{len(selected)} packages, {total_bytes / 1e6:.0f} MB", file=sys.stderr)

deb_dir = os.path.join(cache, "debs")
os.makedirs(deb_dir, exist_ok=True)
jobs = []
for name in selected:
    filename = packages[name]["Filename"]
    dest = os.path.join(deb_dir, os.path.basename(filename))
    url = mirror.rstrip("/") + "/" + filename
    jobs.append((name, url, dest))


def download_one(job):
    _name, url, dest = job
    fetch(url, dest)
    return dest


done = 0
with ThreadPoolExecutor(max_workers=download_jobs) as pool:
    futures = [pool.submit(download_one, job) for job in jobs]
    for future in as_completed(futures):
        future.result()
        done += 1
        if done == 1 or done % 25 == 0 or done == len(jobs):
            print(f"  downloaded {done}/{len(jobs)}", file=sys.stderr)

providers = {}


def remember(base, package):
    dev = package.endswith("-dev") or "-dev-" in package
    current = providers.get(base)
    if current is None or (current[1] and not dev):
        providers[base] = (package, dev)


if os.path.isdir(sysroot):
    shutil.rmtree(sysroot)
os.makedirs(sysroot)
print(f"extracting into {sysroot}", file=sys.stderr)
for index, name in enumerate(selected, 1):
    deb = os.path.join(deb_dir, os.path.basename(packages[name]["Filename"]))
    with tempfile.TemporaryDirectory(prefix="gibson-deb-") as temp:
        subprocess.run(["ar", "x", deb], cwd=temp, check=True)
        data_name = next((entry for entry in os.listdir(temp) if entry.startswith("data.tar")), None)
        if data_name is None:
            raise SystemExit(f"rpi-cross: {deb} has no data archive")
        data_path = os.path.join(temp, data_name)
        listing = subprocess.check_output(["tar", "-tf", data_path], text=True, errors="replace")
        for line in listing.splitlines():
            base = os.path.basename(line.strip())
            if ".so" in base:
                remember(base, name)
        subprocess.run(
            ["tar", "-xf", data_path, "-C", sysroot, "--no-same-owner"],
            check=True,
        )
    if index == 1 or index % 25 == 0 or index == len(selected):
        print(f"  extracted {index}/{len(selected)}", file=sys.stderr)

lib_link = os.path.join(sysroot, "lib")
usr_lib = os.path.join(sysroot, "usr", "lib")
if not os.path.lexists(lib_link) and os.path.isdir(usr_lib):
    os.symlink("usr/lib", lib_link)

links = []
for dirpath, dirnames, filenames in os.walk(sysroot, followlinks=False):
    for entry in dirnames + filenames:
        path = os.path.join(dirpath, entry)
        if os.path.islink(path):
            links.append(path)
for path in links:
    target = os.readlink(path)
    if not target.startswith("/") or target.startswith(sysroot):
        continue
    if not target.startswith(("/usr", "/lib")):
        continue
    os.remove(path)
    os.symlink(sysroot + target, path)


if not libc_ready():
    raise SystemExit("rpi-cross: the sysroot has no arm64 libc")

with open(so_path, "w", encoding="utf-8") as handle:
    for base, (package, _dev) in sorted(providers.items()):
        handle.write(f"{base}\t{package}\n")
with open(stamp_path, "w", encoding="utf-8") as handle:
    handle.write(digest + "\n")
print(f"sysroot ready ({len(providers)} shared libraries)", file=sys.stderr)
PY

shopt -s nullglob
gcc_dirs=("$sysroot"/usr/lib/gcc/aarch64-linux-gnu/*/)
shopt -u nullglob
[[ ${#gcc_dirs[@]} -gt 0 ]] || die "sysroot has no libgcc for aarch64"
gcc_lib=$(printf '%s\n' "${gcc_dirs[@]}" | sort -V | tail -n1)
gcc_lib=${gcc_lib%/}
gcc_ver=$(basename "$gcc_lib")
[[ -d $sysroot/usr/include/c++/$gcc_ver ]] || die "sysroot has no libstdc++ headers for gcc $gcc_ver"

c_flags=(
    --target=aarch64-linux-gnu
    --sysroot="$sysroot"
    -pthread
)
cxx_flags=("${c_flags[@]}" -nostdinc++)
for dir in \
    "$sysroot/usr/include/c++/$gcc_ver" \
    "$sysroot/usr/include/aarch64-linux-gnu/c++/$gcc_ver" \
    "$sysroot/usr/include/c++/$gcc_ver/aarch64-linux-gnu"
do
    if [[ -d $dir ]]; then
        cxx_flags+=(-isystem "$dir")
    fi
done
link_flags=(
    --target=aarch64-linux-gnu
    --sysroot="$sysroot"
    -fuse-ld=lld
    -rtlib=libgcc
    -unwindlib=libgcc
    -pthread
    -B"$gcc_lib"
    -L"$gcc_lib"
    -Wl,--dynamic-linker=/lib/ld-linux-aarch64.so.1
)
for dir in "$sysroot/usr/lib/aarch64-linux-gnu" "$sysroot/lib/aarch64-linux-gnu"; do
    if [[ -d $dir ]]; then
        link_flags+=(-L"$dir")
    fi
done

pkg_config_libdir=$sysroot/usr/lib/aarch64-linux-gnu/pkgconfig:$sysroot/usr/lib/pkgconfig:$sysroot/usr/share/pkgconfig
export PKG_CONFIG_SYSROOT_DIR=$sysroot
export PKG_CONFIG_LIBDIR=$pkg_config_libdir
export PKG_CONFIG_PATH=
export PKG_CONFIG_ALLOW_SYSTEM_CFLAGS=1
export PKG_CONFIG_ALLOW_SYSTEM_LIBS=1

join_by_space() {
    local IFS=' '
    printf '%s' "$*"
}

mkdir -p "$build_dir"
cat >"$build_dir/probe.cpp" <<'EOF'
#include <epoxy/gl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>
#include <openssl/crypto.h>
#include <pango/pangocairo.h>
#include <pipewire/pipewire.h>

#include <cstdint>

int main()
{
    pw_init(nullptr, nullptr);
    return static_cast<int>(gtk_get_major_version() + static_cast<unsigned>(epoxy_is_desktop_gl())
        + gdk_pixbuf_major_version + pango_version() + OpenSSL_version_num());
}
EOF

echo "Checking the cross compiler against the Pi libraries..."
probe_pkgs='gtk4 epoxy pangocairo gdk-pixbuf-2.0 libcrypto libpipewire-0.3'
probe_cflags=$(pkg-config --cflags $probe_pkgs) || die "pkg-config could not describe the Pi libraries"
probe_libs=$(pkg-config --libs $probe_pkgs) || die "pkg-config could not describe the Pi libraries"
# shellcheck disable=SC2086
clang++ "${cxx_flags[@]}" $probe_cflags "$build_dir/probe.cpp" "${link_flags[@]}" $probe_libs -o "$build_dir/probe" \
    || die "the cross compiler could not link a GTK program for aarch64"
file -b "$build_dir/probe" | grep -q 'ARM aarch64' || die "the probe is not an arm64 binary"
readelf -l "$build_dir/probe" | grep -q '/lib/ld-linux-aarch64.so.1' || die "the probe has the wrong dynamic linker"
if readelf -d "$build_dir/probe" | grep -E 'RPATH|RUNPATH' | grep -q "$sysroot"; then
    die "the probe records a library path from this computer"
fi

cat >"$build_dir/toolchain.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET aarch64-linux-gnu)
set(CMAKE_CXX_COMPILER_TARGET aarch64-linux-gnu)
set(CMAKE_SYSROOT "${sysroot}")
set(CMAKE_FIND_ROOT_PATH "${sysroot}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_C_FLAGS "$(join_by_space "${c_flags[@]}")")
set(CMAKE_CXX_FLAGS "$(join_by_space "${cxx_flags[@]}")")
set(CMAKE_EXE_LINKER_FLAGS "$(join_by_space "${link_flags[@]}")")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${sysroot}")
set(ENV{PKG_CONFIG_LIBDIR} "${pkg_config_libdir}")
set(ENV{PKG_CONFIG_ALLOW_SYSTEM_CFLAGS} "1")
set(ENV{PKG_CONFIG_ALLOW_SYSTEM_LIBS} "1")
EOF
if command -v llvm-nm >/dev/null; then
    printf '%s\n' 'set(CMAKE_NM llvm-nm CACHE FILEPATH "" FORCE)' >>"$build_dir/toolchain.cmake"
fi

flags_stamp=$(printf '%s\n' "$(join_by_space "${cxx_flags[@]}")" "$(join_by_space "${link_flags[@]}")" | sha256sum | awk '{print $1}')
if [[ -f $build_dir/flags.stamp && $(cat "$build_dir/flags.stamp") != "$flags_stamp" ]]; then
    rm -rf "$build_dir/CMakeCache.txt" "$build_dir/CMakeFiles"
fi
printf '%s\n' "$flags_stamp" >"$build_dir/flags.stamp"

echo "Building Gibson for aarch64 ($suite) in $build_dir..."
cmake -S "$source_dir" -B "$build_dir" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$build_dir/toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DGIBSON_TESTS=OFF \
    -DGIBSON_HEADLESS=OFF
cmake --build "$build_dir"

name=gibson-rpi-arm64
if [[ $suite != "$DEFAULT_SUITE" ]]; then
    name=${name}-$suite
fi
stage=$source_dir/dist/$name
rm -rf "$stage"
mkdir -p "$stage/bin" "$stage/extension" "$stage/share/gibson/icons/devices" "$stage/share/gibson/icons/services/figure" "$stage/share/gibson/icons/workers/figure" "$stage/share/gibson/services" \
    "$stage/share/gibson/audit" "$stage/share/gibson/devices" "$stage/share/gibson/update" \
    "$stage/share/gibson/systemd"

declare -A so_pkg=()
while IFS=$'\t' read -r soname package; do
    [[ -n $soname && -n $package ]] || continue
    so_pkg[$soname]=$package
done <"$cache/so-packages.tsv"

declare -A runtime=()
for program in "${PROGRAMS[@]}"; do
    [[ -f $build_dir/$program ]] || die "the build has no $program"
    cp "$build_dir/$program" "$stage/bin/$program"
    chmod 755 "$stage/bin/$program"
    if command -v llvm-strip >/dev/null; then
        llvm-strip --strip-unneeded "$stage/bin/$program"
    fi
    file -b "$stage/bin/$program" | grep -q 'ARM aarch64' || die "$program is not an arm64 binary"
    readelf -l "$stage/bin/$program" | grep -q '/lib/ld-linux-aarch64.so.1' || die "$program has the wrong dynamic linker"
    if readelf -d "$stage/bin/$program" | grep -F "$sysroot"; then
        die "$program records a path from this computer"
    fi
    while read -r soname; do
        [[ -n $soname ]] || continue
        package=${so_pkg[$soname]:-}
        [[ -n $package ]] || die "no Debian package provides $soname ($program)"
        runtime[$package]=1
    done < <(readelf -d "$stage/bin/$program" | sed -n 's/.*NEEDED.*\[\(.*\)\].*/\1/p')
done

{
    for package in "${!runtime[@]}"; do
        printf '%s\n' "$package"
    done
    printf '%s\n' "${EXTRA_PACKAGES[@]}"
} | sort -u >"$stage/runtime-packages"

for script in "${SCRIPTS[@]}"; do
    install -m 755 "$source_dir/scripts/$script" "$stage/bin/$script"
done
install -m 755 "$source_dir/scripts/setup-generate" "$stage/share/gibson/setup-generate"
install -m 755 "$source_dir/scripts/vps-install.sh" "$stage/share/gibson/vps-install.sh"
install -m 755 "$source_dir/scripts/ssh-askpass" "$stage/share/gibson/ssh-askpass"
install -m 644 "$source_dir"/data/icons/*.svg "$stage/share/gibson/icons/"
install -m 644 "$source_dir"/data/icons/devices/*.glb "$stage/share/gibson/icons/devices/"
install -m 644 "$source_dir"/data/icons/services/*.glb "$stage/share/gibson/icons/services/"
install -m 644 "$source_dir"/data/icons/services/figure/*.ini "$source_dir"/data/icons/services/figure/*.glb "$stage/share/gibson/icons/services/figure/"
install -m 644 "$source_dir"/data/icons/workers/figure/*.ini "$source_dir"/data/icons/workers/figure/*.glb "$stage/share/gibson/icons/workers/figure/"
install -m 644 "$source_dir"/data/services/*.ini "$stage/share/gibson/services/"
install -m 644 "$source_dir"/data/audit/*.json "$source_dir/data/audit/README.md" "$stage/share/gibson/audit/"
install -m 644 "$source_dir"/data/devices/*.json "$source_dir"/data/devices/*.ini "$source_dir/data/devices/README.md" "$stage/share/gibson/devices/"
install -m 755 "$source_dir/scripts/apply-update.sh" "$stage/share/gibson/update/apply-update.sh"
install -m 644 "$source_dir/data/systemd/gibson.service.in" "$stage/share/gibson/systemd/gibson.service.in"
install -m 644 "$source_dir/extension/metadata.json" "$source_dir/extension/extension.js" "$source_dir/extension/jobs.js" "$source_dir/extension/settings.js" "$source_dir/extension/prefs.js" "$stage/extension/"
install -m 755 "$source_dir/scripts/rpi-install.sh" "$stage/install.sh"
printf '%s\n' aarch64 >"$stage/ARCH"
git -C "$source_dir" describe --always --dirty >"$stage/VERSION" 2>/dev/null || true

tar -czf "$source_dir/dist/$name.tar.gz" -C "$source_dir/dist" "$name"
echo
echo "Packed dist/$name.tar.gz ($(du -h "$source_dir/dist/$name.tar.gz" | cut -f1))."
echo "On the Pi: tar -xzf $name.tar.gz && $name/install.sh"
echo "Then: gibson-desktop --windowed"
echo "A Pi with no screen: $name/install.sh --headless"
