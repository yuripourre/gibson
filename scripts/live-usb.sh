#!/bin/bash
# Writes the Gibson live ISO to a stick and adds an ext4 partition labeled
# GIBSON in the free space after the image. That partition is the persistence
# the live system mounts on /home/gibson. The PC's disk is never a target:
# pass the stick, and this refuses the disk that holds /.
#
#   sudo scripts/live-usb.sh --yes /dev/sdX
#   sudo scripts/live-usb.sh --yes --iso dist/gibson-live-x86_64.iso /dev/sdX
#
# --yes is required. Nothing is written without it.

set -euo pipefail

readonly ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
readonly PERSIST_LABEL=GIBSON
readonly WRITE_BLOCK_BYTES=$((4 * 1024 * 1024))
readonly PART_ALIGN_SECTORS=2048
readonly GPT_TAIL_SECTORS=2048
readonly PERSIST_MIN_BYTES=$((256 * 1024 * 1024))
readonly DEFAULT_ISO=$ROOT/dist/gibson-live-x86_64.iso

say() { printf '==> %s\n' "$*"; }
die() { printf 'live-usb: %s\n' "$*" >&2; exit 1; }

usage() {
    sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
}

require_tools() {
    local missing=() tool
    for tool in sfdisk blockdev lsblk findmnt dd mkfs.ext4 partx; do
        command -v "$tool" >/dev/null || missing+=("$tool")
    done
    if [[ ${#missing[@]} -gt 0 ]]; then
        die "missing ${missing[*]} (Fedora: sudo dnf install util-linux e2fsprogs)"
    fi
}

refuse_system_disk() {
    local dev=$1 root_src root_disk
    root_src=$(findmnt -n -o SOURCE /)
    root_disk=$(lsblk -no PKNAME "$root_src" 2>/dev/null | head -n 1 || true)
    if [[ -n $root_disk && $(basename "$dev") == "$root_disk" ]]; then
        die "refusing $dev: it holds /"
    fi
    if [[ $root_src == "$dev" || $root_src == "$dev"* ]]; then
        die "refusing $dev: it holds /"
    fi
    if lsblk -nr -o MOUNTPOINT "$dev" | grep -q '[^[:space:]]'; then
        die "refusing $dev: a filesystem on it is mounted"
    fi
}

last_partition_end() {
    local dev=$1
    sfdisk -d "$dev" | awk '
        {
            start = ""
            size = ""
            for (i = 1; i <= NF; i++) {
                if ($i ~ /^start=/) {
                    split($i, a, "=")
                    start = a[2] + 0
                }
                if ($i ~ /^size=/) {
                    split($i, a, "=")
                    size = a[2] + 0
                }
            }
            if (start != "" && size != "") {
                end = start + size
                if (end > max)
                    max = end
            }
        }
        END { print max + 0 }
    '
}

main() {
    local yes=0 dev= iso=$DEFAULT_ISO
    while [[ $# -gt 0 ]]; do
        case $1 in
            --yes) yes=1 ;;
            --iso)
                [[ $# -ge 2 ]] || die "--iso needs a path"
                iso=$2
                shift
                ;;
            -h | --help) usage; exit 0 ;;
            --) shift; break ;;
            -*) die "unknown argument: $1 (see --help)" ;;
            *)
                [[ -z $dev ]] || die "only one device (got $dev and $1)"
                dev=$1
                ;;
        esac
        shift
    done
    [[ -n $dev ]] || die "need a device (see --help)"
    [[ $yes == 1 ]] || die "refusing to write $dev without --yes"

    require_tools
    if [[ $(id -u) -ne 0 ]]; then
        die "need root (sudo scripts/live-usb.sh --yes $dev)"
    fi
    [[ -f $iso ]] || die "no ISO at $iso (run make live first)"
    dev=$(readlink -f "$dev")
    [[ -b $dev ]] || die "$dev is not a block device"
    local dev_type
    dev_type=$(lsblk -dno TYPE "$dev" 2>/dev/null || true)
    [[ $dev_type == disk ]] || die "$dev is not a whole disk"
    refuse_system_disk "$dev"

    local iso_bytes disk_bytes
    iso_bytes=$(stat -c %s "$iso")
    disk_bytes=$(blockdev --getsize64 "$dev")
    if (( disk_bytes < iso_bytes + PERSIST_MIN_BYTES )); then
        die "$dev is too small for the ISO and a persistence partition"
    fi
    say "writing $iso to $dev ($(lsblk -dno MODEL,SIZE,TRAN "$dev" | tr -s ' '))"
    dd if="$iso" of="$dev" bs="$WRITE_BLOCK_BYTES" conv=fsync status=progress
    partx -u "$dev" || true
    udevadm settle || true

    local label
    label=$(sfdisk -d "$dev" | awk -F': ' '/^label:/{ print $2; exit }')
    [[ -n $label ]] || die "the image on $dev has no partition table to extend"
    if [[ $label == gpt ]]; then
        sfdisk --relocate gpt-bak-std "$dev"
    fi
    local last_end start disk_sectors size
    last_end=$(last_partition_end "$dev")
    [[ $last_end -gt 0 ]] || die "the image on $dev has no partitions to leave intact"
    start=$(( ((last_end + PART_ALIGN_SECTORS - 1) / PART_ALIGN_SECTORS) * PART_ALIGN_SECTORS ))
    disk_sectors=$(blockdev --getsz "$dev")
    if (( start >= disk_sectors - GPT_TAIL_SECTORS )); then
        die "no free space after the image on $dev"
    fi
    size=$(( disk_sectors - start - GPT_TAIL_SECTORS ))
    printf 'start=%s, size=%s, type=linux\n' "$start" "$size" | sfdisk --append "$dev"
    partx -u "$dev" || true
    udevadm settle || true

    local part
    part=$(sfdisk -d "$dev" | awk -F' :' '/^\/dev\// { p = $1 } END { print p }')
    [[ -b $part ]] || die "the persistence partition $part did not appear"
    say "formatting $part as $PERSIST_LABEL"
    mkfs.ext4 -F -L "$PERSIST_LABEL" "$part"
    say "done. Boot $dev and pick Gibson or Gibson console."
}

main "$@"
