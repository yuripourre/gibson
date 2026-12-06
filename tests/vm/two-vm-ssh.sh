#!/bin/bash
# Two Fedora guests on a private LAN, each with its own sshd and the Gibson programs this build
# made. What a real pair of computers does, with real sshd, host keys, accounts, user sessions
# and broadcasts:
#   - each hears the other's beacon (the door appears with no setup)
#   - one pairs with the other by logging in; both end up paired and online
#   - a command run over the link runs there, as the account Gibson runs as, with its exit code
#   - a computer whose key was taken away is refused, and the message says why
#   - after a restart the pair finds each other again
#
# usage: two-vm-ssh.sh <folder with gibson-headless gibson-attach gibson-exec gibson-gen>
# Slow (minutes). Skipped (exit 77) where qemu, KVM or the image are not to be had.
set -u
BIN=${1:?folder with the programs}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/lib.sh"

for p in gibson-headless gibson-attach gibson-exec gibson-gen; do [ -x "$BIN/$p" ] || vm_skip "$BIN/$p is not built"; done
vm_prepare
PORT1=$((30000 + RANDOM % 10000)); PORT2=$((PORT1 + 1)); LAN=$((PORT1 + 2))
vm_start 1 "$PORT1" listen "$LAN"
vm_start 2 "$PORT2" connect "$LAN"
vm_say "waiting for the guests to boot"
vm_wait_ready "$PORT1"
vm_wait_ready "$PORT2"

for port in "$PORT1" "$PORT2"; do
    vm_run "$port" 'mkdir -p ~/.local/bin ~/Public' || vm_fail "cannot prepare a guest"
    vm_copy "$port" "$BIN/gibson-headless" "$BIN/gibson-attach" "$BIN/gibson-exec" "$BIN/gibson-gen" gibson@127.0.0.1:.local/bin/ || vm_fail "cannot copy the programs"
    missing=$(vm_run "$port" 'ldd ~/.local/bin/gibson-headless | grep "not found"')
    [ -z "$missing" ] || vm_fail "the guest lacks libraries: $missing"
done
# Remote commands on guest 2, so guest 1 can run one there.
vm_run "$PORT2" 'mkdir -p ~/.config/gibson && printf "[gibson]\nremote-commands=true\n" > ~/.config/gibson/gibson.conf'

G='export PATH=$HOME/.local/bin:$PATH XDG_RUNTIME_DIR=/run/user/$(id -u)'
start_gibson() {
    vm_run "$1" "$G; nohup gibson-headless >\$HOME/gibson.log 2>&1 < /dev/null & sleep 1; true"
}
stop_gibson() { vm_run "$1" 'pkill -x gibson-headless; sleep 1; true'; }
status() { vm_run "$1" "$G; gibson-headless status"; }
paired_online() { status "$1" | grep -q '^paired: .*(online)'; }
start_gibson "$PORT1"
start_gibson "$PORT2"

vm_say "beacons cross the LAN"
vm_wait 90 "guest 1 did not hear guest 2's beacon" vm_run "$PORT1" 'grep -q "heard on the network" ~/gibson.log'
vm_wait 90 "guest 2 did not hear guest 1's beacon" vm_run "$PORT2" 'grep -q "heard on the network" ~/gibson.log'

FP2=$(status "$PORT2" | sed -n 's/^fingerprint: //p')
[ -n "$FP2" ] || vm_fail "guest 2 has no fingerprint"

vm_say "guest 1 pairs with guest 2 by logging in"
vm_wait 60 "pairing did not start" vm_run "$PORT1" "$G; gibson-headless pair ${FP2:0:12}"
vm_wait 60 "guest 1 does not show guest 2 paired and online" paired_online "$PORT1"
vm_wait 60 "guest 2 did not keep guest 1 paired" paired_online "$PORT2"
vm_run "$PORT1" "$G; gibson-gen peers" | grep -q "$FP2.*10\.77\.0\.2" || vm_fail "guest 1 does not list guest 2 at its LAN address"

vm_say "a command runs on the other computer"
OUT=$(vm_run "$PORT1" "$G; gibson-exec --peer ${FP2:0:12} --no-tty -- 'echo ran-as-\$(id -un)-on-\$(hostname -s); exit 3'"; echo "exit=$?")
echo "$OUT" | grep -q "ran-as-gibson-on-gibson-vm2" || vm_fail "the command did not run on guest 2 as gibson: $OUT"
echo "$OUT" | grep -q "exit=3" || vm_fail "the command's exit code did not come back: $OUT"

vm_say "a computer ssh will not let in is refused, and says why"
# Both forget each other (one that stays paired would dial back and be let in again), and guest 2
# stops accepting the key the guests use between themselves. Guest 1 hears it, tries, and is told why not.
stop_gibson "$PORT1"; stop_gibson "$PORT2"
vm_run "$PORT1" 'rm -f ~/.config/gibson/peers.ini'
vm_run "$PORT2" 'rm -f ~/.config/gibson/peers.ini'
GUESTKEY=$(cut -d' ' -f2 "$VM_WORK/guestkey.pub")
vm_run "$PORT2" "cp ~/.ssh/authorized_keys ~/.ssh/authorized_keys.keep && grep -v $GUESTKEY ~/.ssh/authorized_keys.keep > ~/.ssh/authorized_keys"
start_gibson "$PORT2"; start_gibson "$PORT1"
vm_wait 90 "guest 1 did not hear guest 2 again" vm_run "$PORT1" "$G; gibson-headless pair ${FP2:0:12}"
vm_wait 60 "guest 1 did not say why ssh would not let it in" vm_run "$PORT1" 'grep -q "was refused: it has no key" ~/gibson.log'
status "$PORT1" | grep -q '^paired: none' || vm_fail "guest 1 paired with a computer ssh refused"
vm_run "$PORT2" "mv ~/.ssh/authorized_keys.keep ~/.ssh/authorized_keys"
vm_say "with the key back, pairing works"
vm_wait 60 "guest 1 could not pair once the key was back" vm_run "$PORT1" "$G; gibson-headless pair ${FP2:0:12}"
vm_wait 60 "guest 1 does not show guest 2 paired and online again" paired_online "$PORT1"

vm_say "after both restart they find each other again"
stop_gibson "$PORT1"; stop_gibson "$PORT2"
start_gibson "$PORT2"; start_gibson "$PORT1"
vm_wait 120 "the pair did not come back online" paired_online "$PORT1"
echo "two guests paired, ran a command and recovered"
