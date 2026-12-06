# Shared by the virtual-machine tests (slow tests: `make test-slow`). Sourced, not run.
#
# Guests are Fedora Cloud images (the release the programs were built on, so their libraries
# match), each a copy-on-write overlay of one cached download, set up by cloud-init and
# reached from here through a forwarded port. The guests share a private LAN made of a qemu
# socket (so broadcasts, which Gibson's beacons are, cross it) and each has qemu's NAT
# network for the outside. Everything lives in one temporary folder, removed at the end.
#
#   GIBSON_VM_CACHE        where the downloaded image is kept (default ~/.cache/gibson-vm)
#   GIBSON_VM_IMAGE_URL    the cloud image to use
#   GIBSON_VM_KEEP=1       leave the folder and the guests' logs for looking at
#   GIBSON_VM_MEMORY_MIB   memory per guest (default 2048)
#
# A test that cannot run here (no qemu, no KVM, no image and no network) exits 77: skipped.

VM_SKIP=77
VM_RELEASE=${GIBSON_VM_RELEASE:-45}
VM_IMAGE_BASE=${GIBSON_VM_IMAGE_BASE:-https://dl.fedoraproject.org/pub/fedora/linux/releases/$VM_RELEASE/Cloud/x86_64/images}
VM_CACHE=${GIBSON_VM_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/gibson-vm}
VM_MEMORY=${GIBSON_VM_MEMORY_MIB:-2048}
VM_BOOT_SECONDS=${GIBSON_VM_BOOT_SECONDS:-420}
VM_WORK=
VM_PIDS=()
VM_PORTS=()

vm_say() { printf '==> %s\n' "$*" >&2; }
vm_skip() { printf 'SKIPPED: %s\n' "$*" >&2; exit "$VM_SKIP"; }
vm_fail() { printf 'FAIL: %s\n' "$*" >&2; vm_logs; exit 1; }

vm_logs() {
    local f port
    # What each guest saw, while it is still up.
    for port in "${VM_PORTS[@]:-}"; do
        [ -n "$port" ] || continue
        printf -- '--- guest on port %s\n' "$port" >&2
        vm_run "$port" 'ip -br addr; echo; systemctl is-active firewalld; ss -lun | head; echo; tail -n 30 ~/gibson.log' >&2 2>&1
    done
    for f in "$VM_WORK"/*.console.log "$VM_WORK"/*.gibson.log; do
        [ -f "$f" ] && { printf -- '--- %s\n' "$(basename "$f")" >&2; tail -n 40 "$f" >&2; }
    done
}

vm_cleanup() {
    local pid
    for pid in "${VM_PIDS[@]:-}"; do [ -n "$pid" ] && kill "$pid" 2>/dev/null; done
    wait 2>/dev/null
    if [ "${GIBSON_VM_KEEP:-}" = 1 ]; then echo "kept $VM_WORK" >&2; else rm -rf "$VM_WORK"; fi
}

# Checks the tools, makes the work folder and keys, and gets the image (cached, and checked
# against Fedora's published checksum).
vm_prepare() {
    command -v qemu-system-x86_64 >/dev/null && command -v qemu-img >/dev/null || vm_skip "no qemu"
    command -v genisoimage >/dev/null || command -v mkisofs >/dev/null || vm_skip "no genisoimage"
    [ -r /dev/kvm ] && [ -w /dev/kvm ] || vm_skip "no access to /dev/kvm"
    command -v ssh >/dev/null && command -v ssh-keygen >/dev/null && command -v scp >/dev/null || vm_skip "no ssh"
    VM_WORK=$(mktemp -d /tmp/gibson-vm-XXXXXX)
    trap vm_cleanup EXIT
    ssh-keygen -q -t ed25519 -N '' -f "$VM_WORK/key" || vm_skip "cannot make a key"
    # The key the guests use between themselves, apart from the one this script uses to reach them,
    # so a test can take it away from one guest without cutting itself off.
    ssh-keygen -q -t ed25519 -N '' -f "$VM_WORK/guestkey" || vm_skip "cannot make a key"
    mkdir -p "$VM_CACHE"
    local name sums
    if [ -n "${GIBSON_VM_IMAGE_URL:-}" ]; then
        name=$(basename "$GIBSON_VM_IMAGE_URL")
        VM_IMAGE=$VM_CACHE/$name
        if [ ! -f "$VM_IMAGE" ]; then
            curl -fL -C - --retry 10 --retry-delay 3 --retry-all-errors -o "$VM_IMAGE.part" "$GIBSON_VM_IMAGE_URL" && mv -f "$VM_IMAGE.part" "$VM_IMAGE"
        fi
        [ -f "$VM_IMAGE" ] || vm_skip "cannot get $GIBSON_VM_IMAGE_URL"
        return
    fi
    sums=$(curl -fsL --max-time 30 "$VM_IMAGE_BASE/" | grep -o 'Fedora-Cloud-[0-9.-]*x86_64-CHECKSUM' | head -n 1)
    if [ -z "$sums" ]; then
        # Offline: whatever image is already cached will do.
        VM_IMAGE=$(ls -t "$VM_CACHE"/Fedora-Cloud-Base-Generic-*.qcow2 2>/dev/null | head -n 1)
        [ -n "$VM_IMAGE" ] || vm_skip "no cloud image cached and no network"
        return
    fi
    curl -fsL --max-time 30 -o "$VM_WORK/CHECKSUM" "$VM_IMAGE_BASE/$sums" || vm_skip "cannot get the checksum"
    name=$(grep -o 'Fedora-Cloud-Base-Generic-[^ )]*\.qcow2' "$VM_WORK/CHECKSUM" | head -n 1)
    [ -n "$name" ] || vm_skip "no generic cloud image in the checksum"
    VM_IMAGE=$VM_CACHE/$name
    local want got
    want=$(sed -n "s/^SHA256 ($name) = //p" "$VM_WORK/CHECKSUM")
    if [ -f "$VM_IMAGE" ]; then got=$(sha256sum "$VM_IMAGE" | cut -d' ' -f1); [ "$got" = "$want" ] || rm -f "$VM_IMAGE"; fi
    if [ ! -f "$VM_IMAGE" ]; then
        vm_say "downloading $name (once; kept in $VM_CACHE)"
        curl -fL -C - --retry 10 --retry-delay 3 --retry-all-errors -o "$VM_IMAGE.part" "$VM_IMAGE_BASE/$name" || vm_skip "cannot download the image"
        got=$(sha256sum "$VM_IMAGE.part" | cut -d' ' -f1)
        [ "$got" = "$want" ] || { rm -f "$VM_IMAGE.part"; vm_fail "the downloaded image does not match its checksum"; }
        mv "$VM_IMAGE.part" "$VM_IMAGE"
    fi
}

# vm_start <n> <ssh-port> <lan-role: listen|connect> <lan-port>
# Guest n (1, 2, ...) gets the LAN address 10.77.0.n and the account `gibson`, which any
# guest can log in to with the test key.
vm_start() {
    local n=$1 port=$2 role=$3 lan=$4
    local dir=$VM_WORK/vm$n
    local mac="52:54:00:77:00:0$n"
    VM_PORTS+=("$port")
    mkdir -p "$dir"
    qemu-img create -q -f qcow2 -F qcow2 -b "$VM_IMAGE" "$dir/disk.qcow2" 8G || vm_fail "cannot make a disk"
    cat >"$dir/meta-data" <<META
instance-id: gibson-vm-$n
local-hostname: gibson-vm$n
META
    local pub guestpub priv
    pub=$(cat "$VM_WORK/key.pub")
    guestpub=$(cat "$VM_WORK/guestkey.pub")
    priv=$(sed 's/^/      /' "$VM_WORK/guestkey")
    cat >"$dir/user-data" <<USER
#cloud-config
users:
  - name: gibson
    shell: /bin/bash
    sudo: ALL=(ALL) NOPASSWD:ALL
    lock_passwd: true
    ssh_authorized_keys:
      - $pub
      - $guestpub
ssh_pwauth: false
write_files:
  - path: /home/gibson/.ssh/id_ed25519
    permissions: '0600'
    owner: gibson:gibson
    defer: true
    content: |
$priv
  - path: /home/gibson/.ssh/config
    permissions: '0600'
    owner: gibson:gibson
    defer: true
    content: |
      Host *
        StrictHostKeyChecking accept-new
runcmd:
  - [ sh, -c, "IF=\$(ip -o link | grep -i $mac | awk -F': ' '{print \$2}'); nmcli con add type ethernet ifname \$IF con-name lan ipv4.method manual ipv4.addresses 10.77.0.$n/24 ipv6.method disabled && nmcli con up lan" ]
  - [ sh, -c, "if systemctl is-active --quiet firewalld; then firewall-cmd --add-port=47615/udp; fi" ]
  - [ loginctl, enable-linger, gibson ]
  - [ touch, /var/lib/gibson-vm-ready ]
USER
    local iso=genisoimage
    command -v genisoimage >/dev/null || iso=mkisofs
    $iso -quiet -output "$dir/seed.iso" -volid cidata -joliet -rock "$dir/user-data" "$dir/meta-data" || vm_fail "cannot make the cloud-init disk"
    local lanopt
    case $role in
        listen) lanopt="listen=127.0.0.1:$lan" ;;
        *) lanopt="connect=127.0.0.1:$lan" ;;
    esac
    qemu-system-x86_64 -enable-kvm -cpu host -smp 2 -m "$VM_MEMORY" -display none -serial "file:$VM_WORK/vm$n.console.log" \
        -drive "file=$dir/disk.qcow2,if=virtio" -drive "file=$dir/seed.iso,if=virtio,media=cdrom,readonly=on" \
        -netdev "user,id=nat,hostfwd=tcp:127.0.0.1:$port-:22" -device virtio-net-pci,netdev=nat \
        -netdev "socket,id=lan,$lanopt" -device "virtio-net-pci,netdev=lan,mac=$mac" \
        -object rng-random,id=rng,filename=/dev/urandom -device virtio-rng-pci,rng=rng &
    VM_PIDS+=($!)
}

# The ssh options for reaching a guest from here.
vm_ssh_options() {
    printf '%s\n' -i "$VM_WORK/key" -o IdentitiesOnly=yes -o BatchMode=yes -o StrictHostKeyChecking=no \
        -o "UserKnownHostsFile=/dev/null" -o LogLevel=ERROR -o ConnectTimeout=5
}

# vm_run <ssh-port> <command...>: runs it in the guest as gibson.
vm_run() {
    local port=$1; shift
    local opts=()
    mapfile -t opts < <(vm_ssh_options)
    ssh "${opts[@]}" -p "$port" gibson@127.0.0.1 "$@"
}

vm_copy() {
    local port=$1; shift
    local opts=()
    mapfile -t opts < <(vm_ssh_options)
    scp -q "${opts[@]}" -P "$port" "$@"
}

# vm_wait_ready <ssh-port>: until the guest has booted and cloud-init has finished its work.
vm_wait_ready() {
    local port=$1 start=$SECONDS
    until vm_run "$port" 'test -e /var/lib/gibson-vm-ready' 2>/dev/null; do
        [ $((SECONDS - start)) -lt "$VM_BOOT_SECONDS" ] || vm_fail "the guest on port $port was not ready after ${VM_BOOT_SECONDS}s"
        sleep 3
    done
}

# vm_wait <seconds> <description> <command...>: tries the command until it succeeds.
vm_wait() {
    local limit=$1 what=$2 start=$SECONDS; shift 2
    until "$@" >/dev/null 2>&1; do
        [ $((SECONDS - start)) -lt "$limit" ] || vm_fail "$what (waited ${limit}s)"
        sleep 2
    done
}
