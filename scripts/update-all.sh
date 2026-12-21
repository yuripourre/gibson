#!/usr/bin/env bash
# Updates Gibson on this computer and on every other computer you run it on, from here, in one go.
# Run it through `make update-all`.
#
#   update-all.sh [options] [[user@]host[:sshport] ...]
#
#   --fleet FILE   the computers to update (default ~/.config/gibson/fleet), one per line:
#                  [user@]host[:sshport]; anything after the first word and # comments are ignored
#   --jobs N       computers updated at the same time (default 4)
#   --build-only   send the source and build it everywhere, but install and restart nothing, so
#                  whatever is running there (jobs included) is left alone; run again without it
#                  to finish
#   --check        only look at each computer and say how it would be updated; changes nothing
#   --dry-run      list what would be sent to each computer, change nothing
#   --no-local     leave this computer out
#   --no-test      do not run the unit tests before sending anything
#   --yes          do not ask before restarting Gibson on the computers
#
# Which computers: the ones named on the command line, in the fleet file, in `hosts=` of
# gibson.conf, and every computer Gibson here has paired with (`gibson-gen peers --json`, with the
# account and ssh port it knows). Computers that are paired but not reachable by ssh are reported,
# not skipped silently. A computer is reached with ssh and your keys only (it never asks a password).
#
# What each one gets, found out by looking (one ssh each), so a desktop, a headless PC at home and
# a rented server need no different handling:
#   - the source is there and it can build  -> scripts/remote-update.sh (rsync, build, keep the
#     previous binary as gibson-desktop.prev, reload: the desktop, the gibson service or the
#     launchd agent, whichever runs there)
#   - a Linux computer that is none of that, and we are root or have password-less sudo
#     -> scripts/vps-install.sh (packages, build, service)
#   - anything else is reported with what is missing.
#
# Restarting Gibson on a computer stops the jobs attached to it; detached jobs survive. That is why
# it asks first, and why --build-only exists. Logs: ~/.local/share/gibson/update-all/<time>/.

set -uo pipefail

readonly DEFAULT_FLEET="${XDG_CONFIG_HOME:-$HOME/.config}/gibson/fleet"
readonly CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}/gibson/gibson.conf"
readonly DEFAULT_JOBS=4
readonly CONNECT_SECONDS=8
readonly BACK_ONLINE_SECONDS=120
readonly ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

fleet="$DEFAULT_FLEET"
jobs=$DEFAULT_JOBS
build_only=0
check_only=0
dry_run=0
do_local=1
do_test=1
assume_yes=0
targets=()

say() { printf '==> %s\n' "$*"; }
die() { printf 'update-all: %s\n' "$*" >&2; exit 2; }

usage() { sed -n '2,/^set -uo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; }

while [[ $# -gt 0 ]]; do
    case "$1" in
        --fleet) [[ $# -ge 2 ]] || die "--fleet needs a file"; fleet=$2; shift 2 ;;
        --jobs) [[ ${2:-} =~ ^[1-9][0-9]*$ ]] || die "--jobs needs a number"; jobs=$2; shift 2 ;;
        --build-only) build_only=1; shift ;;
        --check) check_only=1; shift ;;
        --dry-run) dry_run=1; shift ;;
        --no-local) do_local=0; shift ;;
        --no-test) do_test=0; shift ;;
        --yes|-y) assume_yes=1; shift ;;
        -h|--help) usage; exit 0 ;;
        -*) die "unknown option $1 (--help lists them)" ;;
        *) targets+=("$1"); shift ;;
    esac
done

# --- The computers ----------------------------------------------------------------------------

# [user@]host[:port] -> user, host, port ("" when not given). IPv6 literals are not supported
# (Gibson's beacons are IPv4).
parse_target() {
    local text=$1 user="" host port=""
    [[ $text == *@* ]] && { user=${text%%@*}; text=${text#*@}; }
    host=${text%%:*}
    [[ $text == *:* ]] && port=${text#*:}
    [[ -n $host && $host != -* && $host =~ ^[A-Za-z0-9._-]+$ ]] || return 1
    [[ -z $port || $port =~ ^[0-9]+$ ]] || return 1
    [[ -z $user || $user =~ ^[A-Za-z_][A-Za-z0-9._-]*$ ]] || return 1
    printf '%s\t%s\t%s\n' "$user" "$host" "$port"
}

all=()
add_target() {
    local line
    line=$(parse_target "$1") || { echo "update-all: ignoring \"$1\" (not [user@]host[:port])" >&2; return; }
    all+=("$line")
}

for target in "${targets[@]:-}"; do [[ -n $target ]] && add_target "$target"; done
if [[ -f $fleet ]]; then
    while read -r word _; do
        [[ -z ${word:-} || $word == \#* ]] && continue
        add_target "$word"
    done <"$fleet"
elif [[ $fleet != "$DEFAULT_FLEET" ]]; then
    die "no such fleet file: $fleet"
fi
if [[ -f $CONFIG ]]; then
    hosts_line=$(sed -n 's/^[[:space:]]*hosts[[:space:]]*=[[:space:]]*//p' "$CONFIG" | tail -n 1)
    IFS=',' read -r -a from_config <<<"$hosts_line"
    for entry in "${from_config[@]:-}"; do
        entry=${entry//[[:space:]]/}
        [[ -n $entry ]] && add_target "$entry"
    done
fi
gen=$(command -v gibson-gen || true)
[[ -z $gen && -x "$HOME/.local/bin/gibson-gen" ]] && gen="$HOME/.local/bin/gibson-gen"
if [[ -n $gen ]] && command -v python3 >/dev/null; then
    while IFS=$'\t' read -r user address port; do
        [[ -z $address ]] && continue
        # Gibson's own account name for a paired computer is what ssh logs in as there.
        add_target "${user:+$user@}$address${port:+:$port}"
    done < <("$gen" peers --json 2>/dev/null | python3 -I -c '
import json, sys
try:
    peers = json.load(sys.stdin)
except Exception:
    peers = []
for peer in peers if isinstance(peers, list) else []:
    address = peer.get("address") or ""
    if address:
        print("\t".join([str(peer.get("user") or ""), address, str(peer.get("port") or "")]))
')
fi

# One entry per host (the first one, which has the most specific words), in the order found.
declare -A seen=()
fleet_list=()
for line in "${all[@]:-}"; do
    [[ -z $line ]] && continue
    IFS=$'\t' read -r user host port <<<"$line"
    key="$host"
    [[ -z $key ]] && continue
    if [[ -n ${seen[$key]:-} ]]; then
        # Fill in what the first entry did not say.
        continue
    fi
    seen[$key]=1
    fleet_list+=("$line")
done

if [[ $do_local == 0 && ${#fleet_list[@]} -eq 0 ]]; then
    die "no computers to update: name them, or fill $DEFAULT_FLEET (one [user@]host[:sshport] per line)"
fi

stamp=$(date +%Y%m%d-%H%M%S)
logdir="${XDG_DATA_HOME:-$HOME/.local/share}/gibson/update-all/$stamp"
mkdir -p "$logdir"

# --- Looking at one computer --------------------------------------------------------------------

ssh_base=(ssh -o BatchMode=yes -o "ConnectTimeout=$CONNECT_SECONDS" -o StrictHostKeyChecking=accept-new -o LogLevel=ERROR)

# ssh options (-p PORT) for one entry.
ssh_opts_for() { local port=$1; [[ -n $port ]] && printf -- '-p %s' "$port"; }

# What is on the other computer, as key=value lines. Needs nothing installed there.
probe_script='
dir=$(cat "$HOME/.local/share/gibson/source" 2>/dev/null)
[ -n "$dir" ] || dir="$HOME/git/gibson"
echo "os=$(uname -s)"
echo "dir=$dir"
if [ -f "$dir/Makefile" ] && [ -d "$dir/src" ]; then echo "source=yes"; else echo "source=no"; fi
if [ -f "$dir/Makefile" ]; then
    if out=$(cd "$dir" && make deps-check 2>&1); then echo "deps=yes"; else echo "deps=no"; echo "missing=$(printf %s "$out" | tr "\n" " ")"; fi
fi
if pgrep -xf "$HOME/.local/bin/gibson-desktop" >/dev/null 2>&1; then echo "running=desktop"
elif systemctl --user is-active --quiet gibson.service 2>/dev/null; then echo "running=headless"
elif command -v launchctl >/dev/null 2>&1 && launchctl list 2>/dev/null | grep -q com.supergamebuilder.Gibson; then echo "running=headless"
else echo "running=none"; fi
if [ "$(id -u)" = 0 ]; then echo "root=yes"; elif sudo -n true 2>/dev/null; then echo "root=sudo"; else echo "root=no"; fi
# [g]: so the probe itself does not match its own pattern
echo "attached_jobs=$(pgrep -fc "[g]ibson-gen attach" 2>/dev/null || echo 0)"
'

# probe <user> <host> <port> -> sets P_* variables; returns 1 (and P_error) when ssh does not get in.
probe() {
    local user=$1 host=$2 port=$3 out
    P_error=""; P_os=""; P_dir=""; P_source=""; P_deps=""; P_missing=""; P_running=""; P_root=""; P_jobs=0
    # shellcheck disable=SC2046
    if ! out=$("${ssh_base[@]}" $(ssh_opts_for "$port") "${user:+$user@}$host" "$probe_script" 2>&1); then
        P_error=$(printf '%s' "$out" | tail -n 1)
        case $P_error in
            *"Host key verification failed"*) P_error="its host key is not trusted: run  ssh ${user:+$user@}$host${port:+ -p $port}  once and check it" ;;
            *"Permission denied"*) P_error="ssh refused your key: ssh-copy-id ${port:+-p $port }${user:+$user@}$host" ;;
            "") P_error="ssh could not connect" ;;
        esac
        return 1
    fi
    local line
    while IFS= read -r line; do
        case $line in
            os=*) P_os=${line#os=} ;;
            dir=*) P_dir=${line#dir=} ;;
            source=*) P_source=${line#source=} ;;
            deps=*) P_deps=${line#deps=} ;;
            missing=*) P_missing=${line#missing=} ;;
            running=*) P_running=${line#running=} ;;
            root=*) P_root=${line#root=} ;;
            attached_jobs=*) P_jobs=${line#attached_jobs=} ;;
        esac
    done <<<"$out"
    return 0
}

# decide: sets P_method (update|install|none) and P_why.
decide() {
    if [[ $P_source == yes && $P_deps == yes ]]; then
        P_method=update; P_why="source and build tools are there"
    elif [[ $P_os == Linux && ( $P_root == yes || $P_root == sudo ) ]]; then
        P_method=install; P_why="no source or build tools there: set it up (vps-install.sh)"
    elif [[ $P_source == yes ]]; then
        P_method=none; P_why="cannot build there: ${P_missing:-missing build tools}"
    else
        P_method=none
        P_why="no Gibson source there (${P_dir:-~/git/gibson}) and no root or password-less sudo to set one up"
    fi
}

# --- This computer ------------------------------------------------------------------------------

update_local() {
    say "This computer"
    if [[ $do_test == 1 && $dry_run == 0 && $check_only == 0 ]]; then
        say "Running the unit tests first (nothing is sent if they fail)"
        # `make test` stops at the first failure and builds with the tests on.
        ( cd "$ROOT" && make test ) >"$logdir/local-test.log" 2>&1 || {
            echo "The tests failed; see $logdir/local-test.log" >&2
            tail -n 20 "$logdir/local-test.log" >&2
            return 1
        }
    fi
    if [[ $dry_run == 1 || $check_only == 1 ]]; then
        if [[ $build_only == 1 ]]; then echo "  would run: make build (nothing installed or restarted)"; else echo "  would run: make reload"; fi
        return 0
    fi
    if [[ $build_only == 1 ]]; then
        ( cd "$ROOT" && make build ) >"$logdir/local.log" 2>&1 || { echo "Build failed: $logdir/local.log" >&2; return 1; }
    else
        ( cd "$ROOT" && make reload ) >"$logdir/local.log" 2>&1 || { echo "Install failed: $logdir/local.log" >&2; return 1; }
    fi
    echo "  done"
}

# --- Updating one computer (runs in the background, one at a time per computer) ------------------

update_one() {
    local user=$1 host=$2 port=$3 name="${2}" log status target
    target="${user:+$user@}$host"
    log="$logdir/$name.log"
    status="$logdir/$name.status"
    {
        if ! probe "$user" "$host" "$port"; then
            echo "UNREACHABLE: $P_error"
            echo "unreachable: $P_error" >"$status"
            return
        fi
        decide
        echo "os=$P_os dir=$P_dir running=$P_running root=$P_root attached-jobs=$P_jobs"
        echo "method=$P_method ($P_why)"
        if [[ $check_only == 1 ]]; then
            echo "check: $P_method" >"$status"
            return
        fi
        case $P_method in
            update)
                if env REMOTE="$target" REMOTE_DIR="$P_dir" SSH_OPTS="$(ssh_opts_for "$port")" DRY="$dry_run" NO_RELOAD="$build_only" \
                    "$ROOT/scripts/remote-update.sh"; then
                    echo "$([[ $build_only == 1 ]] && echo built || echo updated): $P_running" >"$status"
                else
                    echo "failed: remote-update.sh exited with an error" >"$status"
                fi ;;
            install)
                if [[ $dry_run == 1 ]]; then
                    echo "would run vps-install.sh on $target"
                    echo "dry: would set up" >"$status"
                elif [[ $build_only == 1 ]]; then
                    echo "skipped: --build-only does not set up computers that have no source yet" >"$status"
                elif env VPS_SSH_OPTS="$(ssh_opts_for "$port")" "$ROOT/scripts/vps-install.sh" "$target${port:+:$port}"; then
                    echo "set up: vps-install.sh" >"$status"
                else
                    echo "failed: vps-install.sh exited with an error" >"$status"
                fi ;;
            *)
                echo "skipped: $P_why" >"$status" ;;
        esac
    } >"$log" 2>&1
}

# --- Run ----------------------------------------------------------------------------------------

say "Logs: $logdir"
if [[ ${#fleet_list[@]} -gt 0 ]]; then
    say "Computers: $(for line in "${fleet_list[@]}"; do IFS=$'\t' read -r u h p <<<"$line"; printf '%s ' "${u:+$u@}$h${p:+:$p}"; done)"
fi

# A look at everything first: what would be restarted, and where jobs are attached.
if [[ $build_only == 0 && $check_only == 0 && $dry_run == 0 && $assume_yes == 0 ]]; then
    say "Looking at each computer"
    restarts=()
    for line in "${fleet_list[@]:-}"; do
        [[ -z $line ]] && continue
        IFS=$'\t' read -r user host port <<<"$line"
        if probe "$user" "$host" "$port"; then
            decide
            restarts+=("${host}: ${P_method}, running=${P_running}, attached jobs=${P_jobs}")
        else
            restarts+=("${host}: not reachable (${P_error})")
        fi
    done
    for r in "${restarts[@]:-}"; do [[ -n $r ]] && echo "  $r"; done
    echo
    echo "Gibson restarts on this computer and on each one above that is updated. Jobs attached to it stop;"
    echo "detached jobs keep running. (--build-only builds everywhere and restarts nothing.)"
    if [[ -t 0 ]]; then
        read -r -p "Go on? [y/N] " answer
        [[ $answer == y || $answer == Y ]] || { echo "Nothing changed."; exit 1; }
    else
        die "not a terminal: pass --yes to go on, or --build-only to restart nothing"
    fi
fi

failed=0
if [[ $do_local == 1 ]]; then
    update_local || { echo "Stopping: this computer's build or tests failed, so nothing was sent." >&2; exit 1; }
fi

running_jobs=0
for line in "${fleet_list[@]:-}"; do
    [[ -z $line ]] && continue
    IFS=$'\t' read -r user host port <<<"$line"
    while (( running_jobs >= jobs )); do wait -n 2>/dev/null; running_jobs=$((running_jobs - 1)); done
    say "${user:+$user@}$host"
    update_one "$user" "$host" "$port" &
    running_jobs=$((running_jobs + 1))
done
wait

# --- What happened -------------------------------------------------------------------------------

echo
say "Summary"
printf '  %-28s %s\n' "computer" "result"
for line in "${fleet_list[@]:-}"; do
    [[ -z $line ]] && continue
    IFS=$'\t' read -r user host port <<<"$line"
    result=$(cat "$logdir/$host.status" 2>/dev/null || echo "no result (see the log)")
    printf '  %-28s %s\n' "$host" "$result"
    case $result in failed*|unreachable*) failed=$((failed + 1)) ;; esac
done

# Back online: the new Gibson here sees each updated computer again (the old beacons are not understood).
if [[ $build_only == 0 && $check_only == 0 && $dry_run == 0 && -n $gen ]] && command -v python3 >/dev/null; then
    updated=()
    for line in "${fleet_list[@]:-}"; do
        [[ -z $line ]] && continue
        IFS=$'\t' read -r user host port <<<"$line"
        grep -q '^\(updated\|set up\)' "$logdir/$host.status" 2>/dev/null && updated+=("$host")
    done
    if [[ ${#updated[@]} -gt 0 ]]; then
        say "Waiting up to ${BACK_ONLINE_SECONDS}s for ${#updated[@]} computer(s) to show online here"
        deadline=$((SECONDS + BACK_ONLINE_SECONDS))
        pending=("${updated[@]}")
        while [[ ${#pending[@]} -gt 0 && $SECONDS -lt $deadline ]]; do
            online=$("$gen" peers --json 2>/dev/null | python3 -I -c '
import json, sys
try:
    peers = json.load(sys.stdin)
except Exception:
    peers = []
for peer in peers if isinstance(peers, list) else []:
    if peer.get("online") and peer.get("address"):
        print(peer["address"])
')
            next=()
            for host in "${pending[@]}"; do
                address=$host
                [[ $host =~ ^[0-9.]+$ ]] || address=$(getent ahostsv4 "$host" 2>/dev/null | awk 'NR==1 {print $1}')
                grep -qxF "${address:-$host}" <<<"$online" || next+=("$host")
            done
            pending=("${next[@]:-}")
            [[ ${#pending[@]} -eq 1 && -z ${pending[0]} ]] && pending=()
            [[ ${#pending[@]} -gt 0 ]] && sleep 5
        done
        if [[ ${#pending[@]} -gt 0 ]]; then
            echo "  not online here yet: ${pending[*]}"
            echo "  Each computer must be able to ssh to the others (sshd running, your keys accepted, host keys known:"
            echo "  run  ssh user@host  once from each). Names, not addresses, may differ from what Gibson heard."
        else
            echo "  all online"
        fi
    fi
fi

echo
echo "Logs: $logdir"
[[ $failed -eq 0 ]] || { echo "$failed computer(s) failed or were unreachable." >&2; exit 1; }
exit 0
