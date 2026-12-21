#!/usr/bin/env bash
# Builds Gibson for Windows and Linux and pushes them to itch.io
# (https://yuripourre.itch.io/gibson) with butler, one channel each.
#
#   ./deploy.sh                 test, build and push both
#   ./deploy.sh windows         only one channel: windows or linux
#   ./deploy.sh --dry-run       build and package, ask butler what it would push, push nothing
#   ./deploy.sh --no-test       skip `make test`
#
# VERSION (default: git describe) is the version itch shows; ITCH_TARGET
# (default yuripourre/gibson) is the page. butler must be logged in
# (`butler login`). The folders pushed are left in dist/ to look at.
#
# windows  A folder that runs as it is: the four programs, every DLL they load,
#          GTK's runtime data (schemas, image loaders, the TLS module) and
#          Gibson's own. Its itch launch actions make Gibson the desktop
#          (gibson-supervisor --install), stop it, or open it in a window.
#          Cross-compiled here on Fedora:
#            sudo dnf install mingw64-gcc-c++ mingw64-gtk4 mingw64-libepoxy mingw64-pango \
#              mingw64-gdk-pixbuf mingw64-openssl mingw64-glib-networking mingw64-librsvg2
#          or built natively in an MSYS2 UCRT64 shell (with mingw-w64-ucrt-x86_64-glib-networking).
# linux    The programs, the GNOME extension, Gibson's data and install.sh,
#          which puts them in ~/.local as `make install` does. Built on this
#          computer, so for systems with the same libraries (GTK 4, PipeWire).

set -Eeuo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
readonly TARGET=${ITCH_TARGET:-yuripourre/gibson}
readonly BUILD=$ROOT/build-deploy
readonly DIST=$ROOT/dist
readonly EXT_UUID='gibson@supergamebuilder.com'

say() { printf '==> %s\n' "$*" >&2; }
die() { printf 'deploy: %s\n' "$*" >&2; exit 1; }
trap 'die "stopped at line $LINENO: $BASH_COMMAND"' ERR

msys=0
case $(uname -s) in
    MINGW* | MSYS* | CYGWIN*) msys=1 ;;
esac

dry_run=0
run_tests=1
channels=()
for arg in "$@"; do
    case $arg in
        --dry-run) dry_run=1 ;;
        --no-test) run_tests=0 ;;
        windows | linux) channels+=("$arg") ;;
        -h | --help) sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown argument: $arg (see --help)" ;;
    esac
done
if [[ ${#channels[@]} == 0 ]]; then
    # On Windows only Windows can be built.
    if [[ $msys == 1 ]]; then channels=(windows); else channels=(windows linux); fi
fi

cd "$ROOT"
version=${VERSION:-$(git describe --tags --always --dirty 2>/dev/null || date +%Y.%m.%d)}
if [[ -n $(git status --porcelain 2>/dev/null) ]]; then
    say "the tree has uncommitted changes: they are in this build (version $version)"
fi
if [[ $dry_run == 0 ]]; then
    command -v butler >/dev/null || die "butler is not installed: https://itch.io/docs/butler/installing.html"
fi

# ----- Linux -----

build_linux() {
    [[ $msys == 0 ]] || die "the linux channel is built on Linux"
    local build=$BUILD/linux out=$DIST/linux
    say "linux: building"
    cmake -S "$ROOT" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGIBSON_TESTS=OFF >/dev/null
    cmake --build "$build"

    say "linux: packaging"
    rm -rf "$out"
    mkdir -p "$out/bin" "$out/share/gibson/icons/devices" "$out/share/gibson/icons/services/figure" "$out/share/gibson/icons/workers/figure" "$out/share/gibson/services" "$out/share/gibson/update" "$out/extension"
    for program in gibson-desktop gibson gibson-attach gibson-gen; do
        install -m 755 "$build/$program" "$out/bin/$program"
        strip "$out/bin/$program"
    done
    for script in gen-dispatch gibson-run gibson-update; do
        install -m 755 "scripts/$script" "$out/bin/$script"
    done
    install -m 644 data/icons/*.svg "$out/share/gibson/icons/"
    install -m 644 data/icons/devices/*.glb "$out/share/gibson/icons/devices/"
    install -m 644 data/icons/services/*.glb "$out/share/gibson/icons/services/"
    install -m 644 data/icons/services/figure/*.ini data/icons/services/figure/*.glb "$out/share/gibson/icons/services/figure/"
    install -m 644 data/icons/workers/figure/*.ini data/icons/workers/figure/*.glb "$out/share/gibson/icons/workers/figure/"
    install -m 644 data/services/*.ini "$out/share/gibson/services/"
    install -m 755 scripts/apply-update.sh "$out/share/gibson/update/apply-update.sh"
    install -m 644 extension/metadata.json extension/extension.js "$out/extension/"

    cat >"$out/install.sh" <<EOF
#!/usr/bin/env bash
# Puts Gibson in ~/.local, as \`make install\` does, and the GNOME extension
# that makes it the desktop. Run it again to update; ./uninstall.sh undoes it.
set -euo pipefail
here=\$(cd "\$(dirname "\${BASH_SOURCE[0]}")" && pwd)
prefix=\${PREFIX:-\$HOME/.local}
extensions=\$HOME/.local/share/gnome-shell/extensions/$EXT_UUID
mkdir -p "\$prefix/bin" "\$prefix/share/gibson" "\$extensions"
cp -f "\$here"/bin/* "\$prefix/bin/"
cp -rf "\$here"/share/gibson/. "\$prefix/share/gibson/"
cp -f "\$here"/extension/* "\$extensions/"
if pkill -xf "\$prefix/bin/gibson-desktop"; then
    echo "Installed. The extension brings Gibson up on this version in a second."
else
    echo "Installed. Log out and back in once, then run:"
    echo "  gnome-extensions enable $EXT_UUID"
    echo "The extension starts Gibson as the desktop (and restarts it if it exits)."
fi
EOF
    cat >"$out/uninstall.sh" <<EOF
#!/usr/bin/env bash
# Takes Gibson out of ~/.local again (your world and settings stay).
set -euo pipefail
prefix=\${PREFIX:-\$HOME/.local}
gnome-extensions disable $EXT_UUID 2>/dev/null || true
rm -f "\$prefix"/bin/{gibson-desktop,gibson,gibson-attach,gibson-gen,gen-dispatch,gibson-run,gibson-update}
rm -rf "\$prefix/share/gibson/icons" "\$prefix/share/gibson/services" "\$prefix/share/gibson/update/apply-update.sh"
rm -rf "\$HOME/.local/share/gnome-shell/extensions/$EXT_UUID"
echo "Gibson is uninstalled."
EOF
    chmod 755 "$out/install.sh" "$out/uninstall.sh"
    cat >"$out/.itch.toml" <<'EOF'
[[actions]]
name = "Install Gibson as the desktop"
path = "install.sh"

[[actions]]
name = "Open Gibson in a window"
path = "bin/gibson-desktop"
args = ["--windowed"]

[[actions]]
name = "Uninstall Gibson"
path = "uninstall.sh"
EOF
    cat >"$out/README.txt" <<EOF
Gibson $version for Linux (GNOME on Wayland)

Run ./install.sh: it copies Gibson into ~/.local and adds the GNOME Shell
extension that makes it your desktop. Log out and back in once, then
  gnome-extensions enable $EXT_UUID
Run ./install.sh again to update, ./uninstall.sh to remove it.
It needs GTK 4, libepoxy, Pango, gdk-pixbuf, OpenSSL and PipeWire
(Fedora: sudo dnf install gtk4 libepoxy pango gdk-pixbuf2 openssl pipewire-libs).
EOF
}

# ----- Windows -----

build_windows() {
    local build=$BUILD/windows out=$DIST/windows sysroot objdump strip_tool cmake_command
    if [[ $msys == 1 ]]; then
        sysroot=${MINGW_PREFIX:?run this from an MSYS2 UCRT64 shell}
        objdump=objdump
        strip_tool=strip
        cmake_command=(cmake)
    else
        sysroot=/usr/x86_64-w64-mingw32/sys-root/mingw
        objdump=x86_64-w64-mingw32-objdump
        strip_tool=x86_64-w64-mingw32-strip
        cmake_command=(mingw64-cmake)
        command -v mingw64-cmake >/dev/null && [[ -f $sysroot/lib/pkgconfig/gtk4.pc ]] ||
            die "no MinGW GTK 4 here: sudo dnf install mingw64-gcc-c++ mingw64-gtk4 mingw64-libepoxy mingw64-pango mingw64-gdk-pixbuf mingw64-openssl mingw64-glib-networking mingw64-librsvg2"
    fi
    # Gio's TLS: without it no other computer can pair or share with this one.
    compgen -G "$sysroot/lib/gio/modules/*.dll" >/dev/null ||
        die "glib-networking is missing (Gio's TLS, which sharing needs): sudo dnf install mingw64-glib-networking, or in MSYS2: pacman -S \${MINGW_PACKAGE_PREFIX}-glib-networking"
    command -v glib-compile-schemas >/dev/null || die "glib-compile-schemas is missing (glib2-devel)"

    say "windows: building"
    "${cmake_command[@]}" -S "$ROOT" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGIBSON_TESTS=OFF >/dev/null
    cmake --build "$build"

    say "windows: packaging"
    rm -rf "$out"
    mkdir -p "$out/bin" "$out/lib" "$out/share/glib-2.0/schemas" "$out/share/gibson/icons/devices" "$out/share/gibson/icons/services/figure" "$out/share/gibson/icons/workers/figure" "$out/share/gibson/services" "$out/share/gibson/update"
    for program in gibson-desktop gibson-attach gibson-gen gibson-supervisor; do
        install -m 755 "$build/$program.exe" "$out/bin/$program.exe"
        "$strip_tool" "$out/bin/$program.exe"
    done
    # GLib starts child processes through these.
    cp "$sysroot"/bin/gspawn-win64-helper*.exe "$out/bin/"

    # GTK's runtime pieces, at the same places under the folder as under the
    # prefix (GLib, GTK and gdk-pixbuf find them relative to their DLLs).
    cp -r "$sysroot/lib/gdk-pixbuf-2.0" "$out/lib/"
    mkdir -p "$out/lib/gio"
    cp -r "$sysroot/lib/gio/modules" "$out/lib/gio/"
    rm -f "$out"/lib/gio/modules/*.a "$out"/lib/gio/modules/giomodule.cache
    cp "$sysroot"/share/glib-2.0/schemas/*.xml "$out/share/glib-2.0/schemas/"
    rm -f "$out"/share/glib-2.0/schemas/org.gtk.Demo4.gschema.xml
    glib-compile-schemas "$out/share/glib-2.0/schemas"
    if [[ -f $sysroot/share/icons/hicolor/index.theme ]]; then
        mkdir -p "$out/share/icons/hicolor"
        cp "$sysroot/share/icons/hicolor/index.theme" "$out/share/icons/hicolor/"
    fi

    # Every DLL the programs and modules load, found in the prefix; what is
    # not there is Windows' own.
    declare -A dlls=()
    local file
    for file in "$sysroot"/bin/*.dll; do
        dlls[$(basename "${file,,}")]=$file
    done
    local queue=("$out"/bin/*.exe) seen=" " name lower
    while IFS= read -r -d '' file; do queue+=("$file"); done < <(find "$out/lib" -name '*.dll' -print0)
    while [[ ${#queue[@]} -gt 0 ]]; do
        file=${queue[0]}
        queue=("${queue[@]:1}")
        while read -r name; do
            lower=${name,,}
            [[ $seen == *" $lower "* ]] && continue
            seen+="$lower "
            if [[ -n ${dlls[$lower]:-} ]]; then
                cp "${dlls[$lower]}" "$out/bin/"
                queue+=("$out/bin/$(basename "${dlls[$lower]}")")
            fi
        done < <("$objdump" -p "$file" | awk '/DLL Name:/ { print $3 }')
    done

    install -m 644 data/icons/*.svg "$out/share/gibson/icons/"
    install -m 644 data/icons/devices/*.glb "$out/share/gibson/icons/devices/"
    install -m 644 data/icons/services/*.glb "$out/share/gibson/icons/services/"
    install -m 644 data/icons/services/figure/*.ini data/icons/services/figure/*.glb "$out/share/gibson/icons/services/figure/"
    install -m 644 data/icons/workers/figure/*.ini data/icons/workers/figure/*.glb "$out/share/gibson/icons/workers/figure/"
    install -m 644 data/services/*.ini "$out/share/gibson/services/"
    install -m 644 scripts/apply-update.sh "$out/share/gibson/update/apply-update.sh"

    cat >"$out/.itch.toml" <<'EOF'
[[actions]]
name = "Make Gibson the desktop"
path = "bin/gibson-supervisor.exe"
args = ["--install"]

[[actions]]
name = "Open Gibson in a window"
path = "bin/gibson-desktop.exe"
args = ["--windowed"]

[[actions]]
name = "Stop being the desktop"
path = "bin/gibson-supervisor.exe"
args = ["--uninstall"]
EOF
    printf '@start "" "%%~dp0bin\\gibson-supervisor.exe" --install\r\n' >"$out/Make Gibson the desktop.cmd"
    printf '@start "" "%%~dp0bin\\gibson-supervisor.exe" --uninstall\r\n' >"$out/Stop being the desktop.cmd"
    printf '@start "" "%%~dp0bin\\gibson-desktop.exe" --windowed\r\n' >"$out/Open Gibson in a window.cmd"
    sed 's/$/\r/' >"$out/README.txt" <<EOF
Gibson $version for Windows 10 and 11

"Make Gibson the desktop" puts Gibson over the desktop icons on the primary
monitor and starts it at every login. "Stop being the desktop" undoes that.
"Open Gibson in a window" runs it in a normal window instead.

Its output is in %LOCALAPPDATA%\\gibson\\gibson.log, its settings in
%LOCALAPPDATA%\\gibson\\gibson.conf.

Before updating this folder, choose "Stop being the desktop": Windows does
not let a running program be replaced. Make it the desktop again afterwards.

Allow Gibson through Windows Defender Firewall (UDP 47615 and inbound TCP)
so other computers running Gibson can see this one.
EOF
}

# ----- Push -----

push() {
    local channel=$1 folder=$DIST/$1
    local size
    size=$(du -sh "$folder" | cut -f1)
    if [[ $dry_run == 1 ]]; then
        say "$channel: $folder ($size) would go to $TARGET:$channel as $version"
        if command -v butler >/dev/null; then
            butler push --dry-run "$folder" "$TARGET:$channel" --userversion "$version"
        fi
        return
    fi
    say "$channel: pushing $folder ($size) to $TARGET:$channel as $version"
    butler push "$folder" "$TARGET:$channel" --userversion "$version"
}

if [[ $run_tests == 1 && $msys == 0 ]]; then
    say "testing"
    make test
fi
for channel in "${channels[@]}"; do
    "build_$channel"
done
for channel in "${channels[@]}"; do
    push "$channel"
done
if [[ $dry_run == 0 ]]; then
    say "done: https://${TARGET%%/*}.itch.io/${TARGET#*/} (butler status $TARGET)"
fi
