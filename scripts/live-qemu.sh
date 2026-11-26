#!/bin/bash
# Boots dist/gibson-live-x86_64.iso under qemu: the desktop entry, then the
# console entry twice with one persistence disk labeled GIBSON. The console
# fingerprint must be the same the second time.
#
#   scripts/live-qemu.sh
#   scripts/live-qemu.sh --iso dist/gibson-live-x86_64.iso
#
# Needs qemu-system-x86_64, xorriso, debugfs, and mkfs.ext4. KVM is used when
# this user can open /dev/kvm.

set -euo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
readonly DEFAULT_ISO=$ROOT/dist/gibson-live-x86_64.iso
readonly QEMU_MEMORY_MIB=4096
readonly PERSIST_MIB=512
readonly BOOT_TIMEOUT_SECONDS=600
readonly FINGERPRINT_CHARS=64

say() { printf '==> %s\n' "$*"; }
die() { printf 'live-qemu: %s\n' "$*" >&2; exit 1; }

usage() {
    sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
}

require_tools() {
    local missing=() tool
    for tool in qemu-system-x86_64 xorriso debugfs mkfs.ext4 timeout; do
        command -v "$tool" >/dev/null || missing+=("$tool")
    done
    if [[ ${#missing[@]} -gt 0 ]]; then
        die "missing ${missing[*]}"
    fi
}

debugfs_cat() {
    local persist=$1 path=$2
    debugfs -R "cat $path" "$persist" 2>/dev/null
}

extract_linux_line() {
    local cfg=$1 title=$2
    awk -v title="$title" '
        $0 ~ ("menuentry '\''" title "'\''") { in_entry = 1; next }
        in_entry && /^[[:space:]]*menuentry[[:space:]]/ { exit }
        in_entry && $1 ~ /^(linux|linuxefi)$/ {
            for (i = 3; i <= NF; i++)
                printf "%s%s", (i == 3 ? "" : " "), $i
            print ""
            exit
        }
    ' "$cfg"
}

test_append() {
    local mode=$1
    shift
    local out=() arg
    for arg in "$@"; do
        case $arg in
            quiet | rhgb) continue ;;
            *) out+=("$arg") ;;
        esac
    done
    out+=("gibson.smoke=$mode" "console=ttyS0,115200" "systemd.journald.forward_to_console=1")
    printf '%s' "${out[*]}"
}

boot_once() {
    local name=$1 append=$2
    local log=$work/$name.log
    say "booting $name"
    # A non-zero qemu status still counts when the marker landed (poweroff).
    timeout "$BOOT_TIMEOUT_SECONDS" qemu-system-x86_64 \
        -m "$QEMU_MEMORY_MIB" \
        -smp 2 \
        -no-reboot \
        -display none \
        -vga virtio \
        -serial "file:$log" \
        -monitor none \
        -kernel "$work/vmlinuz" \
        -initrd "$work/initrd.img" \
        -append "$append" \
        -cdrom "$iso" \
        -drive "file=$persist,format=raw,if=virtio" \
        -netdev user,id=net0 -device virtio-net-pci,netdev=net0 \
        ${kvm[@]+"${kvm[@]}"} \
        || true
}

show_log() {
    local name=$1
    say "last lines of $name"
    tail -n 60 "$work/$name.log" >&2 || true
}

main() {
    local iso=$DEFAULT_ISO
    while [[ $# -gt 0 ]]; do
        case $1 in
            --iso)
                [[ $# -ge 2 ]] || die "--iso needs a path"
                iso=$2
                shift
                ;;
            -h | --help) usage; exit 0 ;;
            *) die "unknown argument: $1 (see --help)" ;;
        esac
        shift
    done
    require_tools
    [[ -f $iso ]] || die "no ISO at $iso (run make live first)"

    work=$ROOT/build/live-qemu
    rm -rf "$work"
    mkdir -p "$work"
    persist=$work/persist.img
    truncate -s "${PERSIST_MIB}M" "$persist"
    mkfs.ext4 -F -L GIBSON -q "$persist"

    say "reading the boot menu from the ISO"
    local grub_path cfg
    grub_path=$(xorriso -indev "$iso" -find / -name grub.cfg 2>/dev/null | tr -d "'" | awk '/grub\.cfg$/ { print; exit }')
    [[ -n $grub_path ]] || die "the ISO has no grub.cfg"
    cfg=$work/grub.cfg
    xorriso -osirrox on -indev "$iso" -extract "$grub_path" "$cfg"
    grep -q "menuentry 'Gibson'" "$cfg" || die "the boot menu has no Gibson entry"
    grep -q "menuentry 'Gibson console'" "$cfg" || die "the boot menu has no console entry"

    local kernel initrd
    kernel=$(xorriso -indev "$iso" -find / -name vmlinuz 2>/dev/null | tr -d "'" | awk '/vmlinuz$/ { print; exit }')
    initrd=$(xorriso -indev "$iso" -find / -name 'initrd.img' 2>/dev/null | tr -d "'" | awk '/initrd\.img$/ { print; exit }')
    [[ -n $kernel && -n $initrd ]] || die "the ISO has no kernel or initrd"
    xorriso -osirrox on -indev "$iso" -extract "$kernel" "$work/vmlinuz"
    xorriso -osirrox on -indev "$iso" -extract "$initrd" "$work/initrd.img"

    local desktop_args console_args
    desktop_args=$(extract_linux_line "$cfg" "Gibson")
    console_args=$(extract_linux_line "$cfg" "Gibson console")
    [[ -n $desktop_args && -n $console_args ]] || die "could not read the menu's kernel arguments"
    # shellcheck disable=SC2086
    desktop_args=$(test_append desktop $desktop_args)
    # shellcheck disable=SC2086
    console_args=$(test_append console $console_args)

    kvm=()
    if [[ -r /dev/kvm && -w /dev/kvm ]]; then
        kvm=(-enable-kvm -cpu host)
        say "using KVM"
    else
        say "KVM is not available to this user; the boots will be slow"
    fi

    boot_once desktop "$desktop_args"
    local desktop_marker
    desktop_marker=$(debugfs_cat "$persist" smoke-desktop.txt || true)
    if [[ $desktop_marker != *'gdm-active'* || $desktop_marker != *'display='* ]]; then
        show_log desktop
        die "desktop boot did not reach GDM autologin"
    fi
    say "desktop boot reached GDM autologin"

    boot_once console-1 "$console_args"
    local first second
    first=$(debugfs_cat "$persist" smoke-status.txt || true)
    if [[ $first != *'autologin=yes'* ]]; then
        show_log console-1
        die "console boot did not autologin on tty1"
    fi
    first_fp=$(printf '%s\n' "$first" | sed -n 's/^fingerprint: //p' | head -n 1)
    [[ $first_fp =~ ^[0-9a-f]{$FINGERPRINT_CHARS}$ ]] || {
        show_log console-1
        die "console boot did not print a fingerprint"
    }
    cert1=$(debugfs_cat "$persist" .local/share/gibson/identity/cert.pem | sha256sum | awk '{ print $1 }')
    say "console fingerprint $first_fp"

    boot_once console-2 "$console_args"
    second=$(debugfs_cat "$persist" smoke-status.txt || true)
    second_fp=$(printf '%s\n' "$second" | sed -n 's/^fingerprint: //p' | head -n 1)
    cert2=$(debugfs_cat "$persist" .local/share/gibson/identity/cert.pem | sha256sum | awk '{ print $1 }')
    if [[ $second_fp != "$first_fp" || $cert2 != "$cert1" ]]; then
        show_log console-2
        die "persistence did not keep the fingerprint ($first_fp then $second_fp)"
    fi
    say "persistence kept fingerprint $second_fp"
}

main "$@"
