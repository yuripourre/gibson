#!/bin/bash
# Two Gibsons and a real sshd on this computer, with real ssh between them: one pairs with the
# other, and both must end up paired and online. Exit 77 (skipped) when sshd cannot be run.
# usage: real-ssh.sh <folder with gibson-headless gibson-attach gibson-gen> <sshd>
set -u
BIN=$1
SSHD=$2
[ -x "$SSHD" ] && command -v ssh ssh-keygen >/dev/null || exit 77
W=$(mktemp -d /tmp/gibson-real-ssh-XXXXXX)
PIDS=()
cleanup() { kill "${PIDS[@]}" 2>/dev/null; wait 2>/dev/null; rm -rf "$W"; }
trap cleanup EXIT
PORT=$((20000 + RANDOM % 20000))
for side in server client; do mkdir -p "$W/$side"/{run,data,config/gibson,cache,share}; chmod 700 "$W/$side/run"; done
ssh-keygen -q -t ed25519 -N '' -f "$W/hostkey" && ssh-keygen -q -t ed25519 -N '' -f "$W/userkey" || exit 77
cp "$W/userkey.pub" "$W/authorized_keys"
cat >"$W/sshd_config" <<CFG
Port $PORT
ListenAddress 0.0.0.0
HostKey $W/hostkey
AuthorizedKeysFile $W/authorized_keys
PidFile $W/sshd.pid
PasswordAuthentication no
UsePAM no
StrictModes no
LogLevel ERROR
ForceCommand env GIBSON_SHARE_SOCKET=$W/server/run/gibson/share.sock $BIN/gibson-attach --stdio
CFG
"$SSHD" -f "$W/sshd_config" -D -e 2>"$W/sshd.log" &
PIDS+=($!)
sleep 1
kill -0 "${PIDS[0]}" 2>/dev/null || { echo "sshd did not start"; cat "$W/sshd.log"; exit 77; }
for side in server client; do
  printf '[gibson]\nshare=%s\nssh-port=%s\n' "$W/$side/share" "$PORT" >"$W/$side/config/gibson/gibson.conf"
done
printf 'hosts=%s@127.0.0.1:%s\n' "$(id -un)" "$PORT" >>"$W/client/config/gibson/gibson.conf"
run() { local side=$1; shift; env HOME="$W/$side" XDG_RUNTIME_DIR="$W/$side/run" XDG_DATA_HOME="$W/$side/data" XDG_CONFIG_HOME="$W/$side/config" XDG_CACHE_HOME="$W/$side/cache" "$@"; }
export GIBSON_SSH="ssh -F /dev/null -i $W/userkey -o IdentitiesOnly=yes -o UserKnownHostsFile=$W/known_hosts -o StrictHostKeyChecking=accept-new"
run server "$BIN/gibson-headless" >"$W/server.log" 2>&1 &
PIDS+=($!)
run client "$BIN/gibson-headless" >"$W/client.log" 2>&1 &
PIDS+=($!)
fail() { echo "FAIL: $1"; for f in server client; do echo "--- $f.log"; cat "$W/$f.log"; done; echo "--- sshd"; cat "$W/sshd.log"; exit 1; }
sleep 3
FP=$(run server "$BIN/gibson-headless" status | sed -n 's/^fingerprint: //p')
[ -n "$FP" ] || fail "no fingerprint"
for _ in $(seq 1 20); do run client "$BIN/gibson-headless" pair "${FP:0:12}" >/dev/null 2>&1 && break; sleep 1; done
for _ in $(seq 1 30); do
  run client "$BIN/gibson-headless" status | grep -q '^paired: .*(online)' &&
    run server "$BIN/gibson-headless" status | grep -q '^paired: .*(online)' && ok=1 && break
  sleep 1
done
[ "${ok:-}" = 1 ] || fail "both computers were not paired and online"
run client "$BIN/gibson-gen" peers | grep -q "$FP.*online.*:$PORT" || fail "gibson-gen peers does not list the server on the ssh port"
echo "paired over real ssh on port $PORT"
