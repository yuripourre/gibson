#!/bin/bash
# Builds dist/gibson-live-x86_64.iso: a Fedora live image whose GRUB menu
# starts either the Gibson desktop or a text console running gibson-headless.
#
#   scripts/live-image.sh            needs root (re-runs itself with sudo)
#   make live                        the same
#   scripts/live-image.sh --check    the GRUB rewrite only, no root and no ISO
#
# Fedora x86_64 host, with the desktop build dependencies. Also lorax
# (livemedia-creator), xorriso, and squashfs-tools. The image is large because
# it contains GNOME. scripts/live-usb.sh writes it to a stick.

set -euo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
readonly GIBSON_USER=gibson
readonly GIBSON_UID=1000
readonly BEACON_PORT=47615
readonly LISTEN_PORT=41795
readonly ROOT_MIB=12288
readonly GRUB_TIMEOUT_SECONDS=10
readonly VOLID=Gibson-Live
readonly ISO_NAME=gibson-live-x86_64.iso
readonly PAYLOAD_FREE_KIB=$((256 * 1024))
readonly EXT_UUID=gibson@yuripourre.github.com

# Status goes to stderr: some steps print a path on stdout for the caller.
say() { printf '==> %s\n' "$*" >&2; }
die() { printf 'live-image: %s\n' "$*" >&2; exit 1; }

# Set while a loop device is mounted, so a failed build can unmount it.
MOUNTED=0
MNT=

usage() {
    sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
}

# Rewrites one grub.cfg: keeps its header and the first linux/initrd pair,
# and offers the desktop (default, after GRUB_TIMEOUT_SECONDS) and the console.
rewrite_grub() {
    local src=$1 dest=$2 prog
    prog=$(mktemp)
    cat >"$prog" <<'AWK'
function keep_header(line) {
    return line !~ /^set[[:space:]]+timeout([[:space:]]|=)/ && line !~ /^set[[:space:]]+default([[:space:]]|=)/
}
function filtered(drop_quiet,    i, n, w, out) {
    n = split(args, w, " ")
    out = ""
    for (i = 1; i <= n; i++) {
        if (w[i] == "")
            continue
        if (w[i] ~ /^gibson\.session=/ || w[i] ~ /^systemd\.unit=/)
            continue
        if (drop_quiet && (w[i] == "quiet" || w[i] == "rhgb"))
            continue
        out = out (out == "" ? "" : " ") w[i]
    }
    return out
}
/^[[:space:]]*menuentry[[:space:]]/ && !seen {
    seen = 1
}
!seen {
    if (keep_header($0))
        header[++nh] = $0
    next
}
!linux_cmd && $1 ~ /^(linux|linuxefi)$/ {
    linux_cmd = $1
    kernel = $2
    args = ""
    for (i = 3; i <= NF; i++)
        args = args (i == 3 ? "" : " ") $i
    next
}
linux_cmd && !init_cmd && $1 ~ /^(initrd|initrdefi)$/ {
    init_cmd = $1
    initrd = $2
    next
}
END {
    if (linux_cmd == "" || kernel == "" || init_cmd == "" || initrd == "")
        exit 2
    for (i = 1; i <= nh; i++)
        print header[i]
    print ""
    print "set timeout=" timeout
    print "set default=0"
    print ""
    desktop = filtered(0)
    desktop = desktop (desktop == "" ? "" : " ") "gibson.session=desktop"
    console = filtered(1)
    console = console (console == "" ? "" : " ") "gibson.session=headless systemd.unit=multi-user.target"
    print "menuentry 'Gibson' --class fedora {"
    print "\t" linux_cmd " " kernel " " desktop
    print "\t" init_cmd " " initrd
    print "}"
    print "menuentry 'Gibson console' --class fedora {"
    print "\t" linux_cmd " " kernel " " console
    print "\t" init_cmd " " initrd
    print "}"
}
AWK
    if ! awk -v timeout="$GRUB_TIMEOUT_SECONDS" -f "$prog" "$src" >"$dest"; then
        rm -f "$prog"
        return 1
    fi
    rm -f "$prog"
}

self_test_grub() {
    local dir fixture out lines
    dir=$(mktemp -d)
    fixture=$dir/grub.cfg
    out=$dir/out.cfg
    cat >"$fixture" <<'EOF'
set timeout=60
set default="1"
search --no-floppy --set=root -l 'Gibson-Live'

menuentry 'Start' --class fedora {
	linuxefi /images/pxeboot/vmlinuz root=live:CDLABEL=Gibson-Live rd.live.image quiet rhgb
	initrdefi /images/pxeboot/initrd.img
}
menuentry 'Test this media' --class fedora {
	linuxefi /images/pxeboot/vmlinuz root=live:CDLABEL=Gibson-Live rd.live.image rd.live.check quiet
	initrdefi /images/pxeboot/initrd.img
}
EOF
    rewrite_grub "$fixture" "$out" || die "GRUB rewrite failed the self-test"
    grep -q "search --no-floppy --set=root -l 'Gibson-Live'" "$out" || die "GRUB rewrite dropped the search line"
    grep -q "^set timeout=${GRUB_TIMEOUT_SECONDS}$" "$out" || die "GRUB rewrite set the wrong timeout"
    grep -q "^set default=0$" "$out" || die "GRUB rewrite set the wrong default"
    mapfile -t lines < <(grep -E '^[[:space:]]*(linux|linuxefi)[[:space:]]' "$out")
    [[ ${#lines[@]} -eq 2 ]] || die "GRUB rewrite wrote ${#lines[@]} linux lines"
    [[ ${lines[0]} == *'gibson.session=desktop'* && ${lines[0]} == *' quiet '* ]] || die "desktop entry lost quiet or its session"
    [[ ${lines[1]} == *'gibson.session=headless'* && ${lines[1]} == *'systemd.unit=multi-user.target'* ]] || die "console entry is missing its session"
    [[ ${lines[1]} != *quiet* && ${lines[1]} != *rhgb* ]] || die "console entry still has quiet or rhgb"
    rm -rf "$dir"
    say "GRUB rewrite self-test passed"
}

render() {
    local src=$1 dest=$2
    sed \
        -e "s|@RELEASE@|$RELEASE|g" \
        -e "s|@ROOT_MIB@|$ROOT_MIB|g" \
        -e "s|@GIBSON_USER@|$GIBSON_USER|g" \
        -e "s|@GIBSON_UID@|$GIBSON_UID|g" \
        -e "s|@BEACON_PORT@|$BEACON_PORT|g" \
        -e "s|@LISTEN_PORT@|$LISTEN_PORT|g" \
        "$src" >"$dest"
}

stage_payload() {
    local payload=$1 bin=${2:-$ROOT/build/live-compile}
    say "staging the live root overlay"
    rm -rf "$payload"
    install -d \
        "$payload/usr/bin" \
        "$payload/usr/libexec" \
        "$payload/usr/lib/systemd/user/default.target.wants" \
        "$payload/usr/share/gibson/icons" \
        "$payload/usr/share/gibson/services" \
        "$payload/usr/share/gibson/checks" \
        "$payload/usr/share/gibson/devices" \
        "$payload/usr/share/gibson/update" \
        "$payload/usr/share/gibson/live" \
        "$payload/usr/share/gnome-shell/extensions/$EXT_UUID" \
        "$payload/etc/systemd/system/getty@tty1.service.d" \
        "$payload/etc/systemd/system/sysinit.target.wants" \
        "$payload/etc/systemd/system/multi-user.target.wants" \
        "$payload/etc/profile.d" \
        "$payload/etc/sudoers.d" \
        "$payload/etc/gdm" \
        "$payload/etc/dconf/db/local.d" \
        "$payload/var/lib/systemd/linger"

    local program
    for program in gibson gibson-headless gibson-attach gibson-gen gibson-audit; do
        [[ -x $bin/$program ]] || die "missing $bin/$program (the desktop build failed)"
        install -m 755 "$bin/$program" "$payload/usr/bin/$program"
    done
    install -m 755 "$ROOT/scripts/gen-dispatch" "$payload/usr/bin/gen-dispatch"
    install -m 755 "$ROOT/scripts/gibson-run" "$payload/usr/bin/gibson-run"
    install -m 755 "$ROOT/scripts/gibson-update" "$payload/usr/bin/gibson-update"
    install -m 755 "$ROOT/scripts/setup-generate" "$payload/usr/share/gibson/setup-generate"
    install -m 755 "$ROOT/scripts/vps-install.sh" "$payload/usr/share/gibson/vps-install.sh"
    install -m 755 "$ROOT/scripts/ssh-askpass" "$payload/usr/share/gibson/ssh-askpass"
    cp -a "$ROOT/data/icons/." "$payload/usr/share/gibson/icons/"
    cp -a "$ROOT/data/services/." "$payload/usr/share/gibson/services/"
    cp -a "$ROOT/data/checks/." "$payload/usr/share/gibson/checks/"
    cp -a "$ROOT/data/devices/." "$payload/usr/share/gibson/devices/"
    install -m 755 "$ROOT/data/update/apply-update.sh" "$payload/usr/share/gibson/update/apply-update.sh"
    install -m 644 "$ROOT/data/live/gibson.conf" "$payload/usr/share/gibson/live/gibson.conf"
    install -m 644 "$ROOT/extension/metadata.json" "$ROOT/extension/extension.js" \
        "$payload/usr/share/gnome-shell/extensions/$EXT_UUID/"

    sed 's|@BIN_DIR@|/usr/bin|g' "$ROOT/data/systemd/gibson-headless.service.in" \
        | awk '{ print } /^\[Unit\]$/ { print "ConditionKernelCommandLine=gibson.session=headless" }' \
        >"$payload/usr/lib/systemd/user/gibson-headless.service"
    ln -s ../gibson-headless.service \
        "$payload/usr/lib/systemd/user/default.target.wants/gibson-headless.service"

    install -m 755 "$ROOT/data/live/gibson-persist.sh" "$payload/usr/libexec/gibson-persist"
    install -m 755 "$ROOT/data/live/gibson-smoke.sh" "$payload/usr/libexec/gibson-smoke"
    render "$ROOT/data/live/gibson-persist.service.in" "$payload/etc/systemd/system/gibson-persist.service"
    install -m 644 "$ROOT/data/live/gibson-smoke.service" "$payload/etc/systemd/system/gibson-smoke.service"
    ln -s ../gibson-persist.service "$payload/etc/systemd/system/sysinit.target.wants/gibson-persist.service"
    ln -s ../gibson-smoke.service "$payload/etc/systemd/system/multi-user.target.wants/gibson-smoke.service"
    render "$ROOT/data/live/getty-autologin.conf.in" \
        "$payload/etc/systemd/system/getty@tty1.service.d/autologin.conf"
    install -m 644 "$ROOT/data/live/gibson-profile.sh" "$payload/etc/profile.d/gibson.sh"
    render "$ROOT/data/live/sudoers-gibson.in" "$payload/etc/sudoers.d/gibson"
    chmod 440 "$payload/etc/sudoers.d/gibson"
    render "$ROOT/data/live/gdm-custom.conf.in" "$payload/etc/gdm/custom.conf"
    install -m 644 "$ROOT/data/live/dconf-00-gibson" "$payload/etc/dconf/db/local.d/00-gibson"
    : >"$payload/var/lib/systemd/linger/$GIBSON_USER"
}

finalize_root() {
    local root=$1
    say "compiling dconf and checking the live root"
    if ! chroot "$root" /usr/bin/dconf update; then
        die "dconf update failed in the live root"
    fi
    [[ -f $root/etc/dconf/db/local ]] || die "dconf did not write /etc/dconf/db/local"
    [[ -x $root/usr/bin/gibson && -x $root/usr/bin/gibson-headless ]] || die "Gibson binaries did not land in the live root"
    [[ -f $root/usr/share/gnome-shell/extensions/$EXT_UUID/extension.js ]] || die "the extension did not land in the live root"
    local free_kib
    free_kib=$(df -P "$root" | awk 'NR == 2 { print $4 }')
    if [[ -n $free_kib && $free_kib -lt $PAYLOAD_FREE_KIB ]]; then
        die "the live root has ${free_kib} KiB free after copying Gibson (need ${PAYLOAD_FREE_KIB})"
    fi
}

inject_payload() {
    local iso=$1 payload=$2 work=$3
    local squash=$work/squashfs.img listing unsquash=$work/unsquash root new_squash=$work/squashfs.new
    local inner="" comp
    MNT=$work/mnt
    say "copying Gibson into the live filesystem"
    mkdir -p "$work" "$MNT"
    rm -f "$squash"
    xorriso -osirrox on -indev "$iso" -extract /LiveOS/squashfs.img "$squash" >&2
    [[ -s $squash ]] || die "the ISO has no /LiveOS/squashfs.img"
    listing=$(unsquashfs -l "$squash" 2>/dev/null | head -n 50 || true)
    comp=$(unsquashfs -s "$squash" | awk -F' ' '/^Compression / { print $2; exit }')
    [[ -n $comp ]] || comp=xz
    rm -rf "$unsquash"
    if grep -q 'rootfs.img' <<<"$listing"; then
        unsquashfs -d "$unsquash" "$squash" >&2
        if [[ -f $unsquash/LiveOS/rootfs.img ]]; then
            inner=$unsquash/LiveOS/rootfs.img
        elif [[ -f $unsquash/LiveOS/ext3fs.img ]]; then
            inner=$unsquash/LiveOS/ext3fs.img
        else
            die "the squashfs names a root image this script cannot find"
        fi
        mount -o loop "$inner" "$MNT"
        MOUNTED=1
        root=$MNT
    else
        unsquashfs -d "$MNT" "$squash" >&2
        root=$MNT
    fi
    cp -a "$payload"/. "$root"/
    finalize_root "$root"
    if [[ -n $inner ]]; then
        umount "$MNT"
        MOUNTED=0
        rm -f "$new_squash"
        (
            cd "$unsquash"
            if [[ $comp == xz ]]; then
                mksquashfs . "$new_squash" -comp xz -Xbcj x86 -noappend
            else
                mksquashfs . "$new_squash" -comp "$comp" -noappend
            fi
        ) >&2
    else
        rm -f "$new_squash"
        (
            cd "$root"
            if [[ $comp == xz ]]; then
                mksquashfs . "$new_squash" -comp xz -Xbcj x86 -noappend
            else
                mksquashfs . "$new_squash" -comp "$comp" -noappend
            fi
        ) >&2
    fi
    [[ -s $new_squash ]] || die "mksquashfs produced nothing"
    printf '%s\n' "$new_squash"
}

rewrite_iso_grub() {
    local iso=$1 work=$2
    local path local_src local_out rewritten=0
    local -a paths=() maps=()
    mapfile -t paths < <(xorriso -indev "$iso" -find / -name grub.cfg 2>/dev/null | tr -d "'" | awk '/grub\.cfg$/ { print }')
    [[ ${#paths[@]} -gt 0 ]] || die "the ISO has no grub.cfg"
    for path in "${paths[@]}"; do
        local_src=$work/grub-src${rewritten}.cfg
        local_out=$work/grub-out${rewritten}.cfg
        xorriso -osirrox on -indev "$iso" -extract "$path" "$local_src" >&2
        if rewrite_grub "$local_src" "$local_out"; then
            maps+=(-map "$local_out" "$path")
            rewritten=$((rewritten + 1))
        else
            say "leaving $path unchanged (no linux line)"
        fi
    done
    [[ $rewritten -gt 0 ]] || die "no grub.cfg carried a linux line to rewrite"
    printf '%s\n' "${maps[@]}"
}

fetch_boot_iso() {
    local dest=$ROOT/build/cache/fedora-$RELEASE-x86_64-boot.iso
    local url=https://dl.fedoraproject.org/pub/fedora/linux/releases/$RELEASE/Everything/x86_64/os/images/boot.iso
    mkdir -p "$ROOT/build/cache"
    if [[ ! -s $dest ]]; then
        say "downloading the Fedora installer image"
        curl -fL --retry 3 -o "$dest.partial" "$url"
        mv "$dest.partial" "$dest"
    fi
    printf '%s\n' "$dest"
}

require_tools() {
    local missing=() tool
    for tool in livemedia-creator xorriso unsquashfs mksquashfs dconf mkfs.ext4 curl; do
        command -v "$tool" >/dev/null || missing+=("$tool")
    done
    if [[ ${#missing[@]} -gt 0 ]]; then
        die "missing ${missing[*]} (Fedora: sudo dnf install lorax xorriso squashfs-tools e2fsprogs dconf)"
    fi
}

build_iso() {
    local work=$ROOT/build/live
    local payload=$work/payload result=$work/result ks=$work/gibson-live.ks
    local built new_squash out=$ROOT/dist/$ISO_NAME boot_iso
    MOUNTED=0
    cleanup_mount() {
        if [[ ${MOUNTED:-0} == 1 && -n ${MNT:-} ]]; then
            umount "$MNT" 2>/dev/null || umount -l "$MNT" 2>/dev/null || true
            MOUNTED=0
        fi
    }
    trap cleanup_mount EXIT

    say "building Gibson (desktop and headless)"
    make -C "$ROOT" BUILD_DIR="$ROOT/build/live-compile" build HEADLESS=OFF

    rm -rf "$work"
    mkdir -p "$work/tmp"
    stage_payload "$payload" "$ROOT/build/live-compile"
    render "$ROOT/data/live/gibson-live.ks.in" "$ks"
    boot_iso=$(fetch_boot_iso)

    say "building the live ISO (this downloads Fedora and takes a while)"
    # livemedia-creator refuses a results directory that already exists, and
    # writes its install log in the working directory.
    (
        cd "$work"
        # Dracut rebuilds the initramfs inside the installed tree and rejects a
        # TMPDIR that exists only on the host. --tmp already keeps lorax files
        # out of the small host /tmp.
        env -u TMPDIR livemedia-creator \
        --ks "$ks" \
        --iso "$boot_iso" \
        --make-iso \
        --iso-only \
        --iso-name "$ISO_NAME" \
        --project "Gibson Live" \
        --volid "$VOLID" \
        --releasever "$RELEASE" \
        --resultdir "$result" \
        --ram 2048 \
        --vcpus 2 \
        --tmp "$work/tmp"
    )

    if [[ -f $result/$ISO_NAME ]]; then
        built=$result/$ISO_NAME
    else
        built=$(find "$result" -name '*.iso' -print -quit)
    fi
    [[ -n ${built:-} && -f $built ]] || die "livemedia-creator produced no ISO"

    new_squash=$(inject_payload "$built" "$payload" "$work")
    local -a grub_maps=()
    mapfile -t grub_maps < <(rewrite_iso_grub "$built" "$work")
    say "writing the boot menu into the ISO"
    mkdir -p "$ROOT/dist"
    rm -f "$out"
    xorriso -indev "$built" -outdev "$out" \
        -boot_image any replay \
        -map "$new_squash" /LiveOS/squashfs.img \
        "${grub_maps[@]}"
    [[ -s $out ]] || die "xorriso produced no ISO"

    local check=$work/grub-check.cfg
    xorriso -osirrox on -indev "$out" -extract /EFI/BOOT/grub.cfg "$check" 2>/dev/null \
        || xorriso -osirrox on -indev "$out" -extract /boot/grub2/grub.cfg "$check"
    grep -q "menuentry 'Gibson'" "$check" || die "the ISO boot menu has no Gibson entry"
    grep -q "menuentry 'Gibson console'" "$check" || die "the ISO boot menu has no console entry"
    say "wrote $out"
    trap - EXIT
    cleanup_mount
    rm -rf "$work"
}

main() {
    case ${1:-} in
        -h | --help) usage; exit 0 ;;
        --check) self_test_grub; exit 0 ;;
        "") ;;
        *) die "unknown argument: $1 (see --help)" ;;
    esac
    if [[ $(id -u) -ne 0 ]]; then
        exec sudo -E "$0" "$@"
    fi
    [[ -r /etc/os-release ]] || die "cannot read /etc/os-release"
    # shellcheck disable=SC1091
    source /etc/os-release
    [[ ${ID:-} == fedora ]] || die "make live builds a Fedora image (this host is ${ID:-unknown})"
    [[ $(uname -m) == x86_64 ]] || die "make live is x86_64 only"
    [[ ${VERSION_ID:-} =~ ^[0-9]+$ ]] || die "cannot read VERSION_ID from os-release"
    RELEASE=$VERSION_ID
    require_tools
    self_test_grub
    build_iso
}

main "$@"
