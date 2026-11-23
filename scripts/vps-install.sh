#!/usr/bin/env bash
# Sets up a rented computer (a VPS) as a Gibson worker over SSH, from this
# computer: packages, a user for Gibson, the firewall, this source tree, a
# headless build and its systemd service. Gibson's Add Computer… runs it; so
# does `make vps-install REMOTE=root@203.0.113.7`. Run it again to update.
#
#   vps-install.sh [--progress] [--user NAME] [--source DIR] [--log FILE] [ssh-user@]host[:ssh-port]
#
#   --progress   for Gibson: only "STEP <n>/<total> <text>", then "DONE <fingerprint> <name>"
#                or "FAILED <why>", on stdout (the details go to the log)
#   --user       the account Gibson runs as there (default gibson); made when missing, with
#                the same SSH keys as the one logged in as
#   --source     the Gibson source tree to send (default: the one this script is in, or the
#                one `make install` recorded)
#   --log        where the details go (default ~/.local/share/gibson/vps/<host>.log)
#
# It logs in with an SSH key only (BatchMode: it never asks for a password) as root, or
# as a user with password-less sudo. It opens TCP 41795 there (ufw or firewalld when
# running); a provider's own firewall must allow it too. It installs no GPU driver.
# VPS_SSH_OPTS adds ssh options, such as "-i ~/.ssh/vps_key".
#
# Gibson is compiled on this computer when it can: in a container (podman or
# docker) of the server's own system, on this computer's cores, while the
# server installs its packages; only the programs travel, with the packages of
# the libraries they link to (named by that container's package manager), and
# the server's build tools come after, in the background. That is seconds
# instead of half an hour on a small server's one core. The container's image
# is made once per system, and the build is kept in ~/.cache/gibson/vps-build,
# so the next run only compiles what changed. Without podman or docker, for a
# server of another processor or system, or with VPS_BUILD=there, it is
# compiled on the server.

set -uo pipefail

readonly TOTAL=6
readonly GIBSON_PORT=41795
readonly SWAP_FILE=/swapfile.gibson
# A C++ compile job can take this much memory (kB).
readonly JOB_MEMORY_KB=1500000

progress=0
vps_user=gibson
source_dir=
log=
target=

say_step() {
    if [[ $progress == 1 ]]; then
        printf 'STEP %s/%s %s\n' "$1" "$TOTAL" "$2"
    else
        printf '==> [%s/%s] %s\n' "$1" "$TOTAL" "$2" >&2
    fi
    printf '\n== %s [%s/%s] %s\n' "$(date '+%F %T')" "$1" "$TOTAL" "$2" >>"$log"
}

fail() {
    printf '\nFAILED: %s\n' "$1" >>"$log"
    if [[ $progress == 1 ]]; then
        printf 'FAILED %s\n' "$1"
    else
        printf 'vps-install: %s\n' "$1" >&2
        printf 'The details are in %s; the last of them:\n' "$log" >&2
        tail -n 15 "$log" >&2
    fi
    exit 1
}

usage() {
    sed -n '2,30p' "$0" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case $1 in
        --progress) progress=1 ;;
        --user) vps_user=${2:-}; shift ;;
        --source) source_dir=${2:-}; shift ;;
        --log) log=${2:-}; shift ;;
        -h | --help) usage; exit 0 ;;
        -*) echo "vps-install: unknown option $1 (see --help)" >&2; exit 64 ;;
        *) target=$1 ;;
    esac
    shift
done

if [[ -z $target ]]; then
    usage >&2
    exit 64
fi
if [[ ! $vps_user =~ ^[a-z_][a-z0-9_-]{0,31}$ ]]; then
    echo "vps-install: --user must be a plain user name" >&2
    exit 64
fi

# [user@]host[:port]
login_user=root
host=$target
ssh_port=22
if [[ $host == *@* ]]; then
    login_user=${host%%@*}
    host=${host#*@}
fi
if [[ $host == *:* ]]; then
    ssh_port=${host##*:}
    host=${host%:*}
fi
if [[ ! $host =~ ^[A-Za-z0-9._-]+$ || ! $ssh_port =~ ^[0-9]+$ || ! $login_user =~ ^[A-Za-z0-9._-]+$ ]]; then
    echo "vps-install: not an SSH address: $target" >&2
    exit 64
fi

data_home=${XDG_DATA_HOME:-$HOME/.local/share}
if [[ -z $log ]]; then
    log=$data_home/gibson/vps/$host.log
fi
mkdir -p "$(dirname "$log")"
: >>"$log"

is_source_tree() { [[ -n $1 && -f $1/CMakeLists.txt && -f $1/Makefile && -d $1/src/headless ]]; }
if [[ -z $source_dir ]]; then
    here=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
    if is_source_tree "$here"; then
        source_dir=$here
    elif [[ -f $data_home/gibson/source ]]; then
        source_dir=$(head -n 1 "$data_home/gibson/source")
    fi
fi
is_source_tree "$source_dir" || fail "This Gibson does not know where its source is. Run make install from the source folder once."
command -v ssh >/dev/null || fail "ssh is not installed here."
command -v rsync >/dev/null || fail "rsync is not installed here (sudo dnf install rsync)."

# The host key is checked before anything goes there (StrictHostKeyChecking=yes):
# someone between here and there could otherwise answer as it, run this setup on
# their own machine and hand back their own fingerprint to pair with. Gibson's Add
# Computer… asks first and keeps it in known_hosts; from a terminal it is asked here.
known_name=$host
[[ $ssh_port == 22 ]] || known_name="[$host]:$ssh_port"
if ! ssh-keygen -F "$known_name" >/dev/null 2>&1; then
    [[ $progress != 1 && -t 0 ]] ||
        fail "The SSH host key of $host is not known here yet: run ssh -p $ssh_port $login_user@$host once, check the key, and try again."
    host_keys=$(ssh-keyscan -T 10 -p "$ssh_port" -- "$host" 2>/dev/null) || true
    [[ -n $host_keys ]] || fail "$host does not answer on SSH port $ssh_port."
    echo "This computer has not talked to $host over SSH before. Its host keys:" >&2
    ssh-keygen -lf - <<<"$host_keys" >&2 || fail "Could not read the host keys of $host."
    read -r -p "If your provider shows the host key, check it matches. Trust it? (yes/no) " answer
    [[ $answer == yes ]] || fail "The host key of $host was not trusted."
    mkdir -p -m 700 ~/.ssh
    printf '%s\n' "$host_keys" >>~/.ssh/known_hosts
fi
ssh_opts=(-o BatchMode=yes -o StrictHostKeyChecking=yes -o ConnectTimeout=20 -o ServerAliveInterval=15 -p "$ssh_port")
if [[ -n ${VPS_SSH_OPTS:-} ]]; then
    read -r -a extra_opts <<<"$VPS_SSH_OPTS"
    ssh_opts+=("${extra_opts[@]}")
fi
as_login() { ssh "${ssh_opts[@]}" "$login_user@$host" "$@" >>"$log" 2>&1; }
as_gibson() { ssh "${ssh_opts[@]}" "$vps_user@$host" "$@"; }

# ---- 1. Logging in ----
say_step 1 "Logging in to $host"
if ! as_login true; then
    fail "Cannot log in to $login_user@$host with an SSH key. Add yours first: ssh-copy-id $login_user@$host"
fi
sudo=
if [[ $login_user != root ]]; then
    as_login sudo -n true || fail "$login_user on $host cannot use sudo without a password; log in as root instead."
    sudo="sudo -n"
fi

# ---- Where to build ----
# The base image of a container for the server's system; empty for a system this does not know.
build_base() {
    local id=$1 version=$2
    case $id in
        ubuntu) echo "docker.io/library/ubuntu:$version" ;;
        debian) echo "docker.io/library/debian:${version%%.*}" ;;
        fedora) echo "registry.fedoraproject.org/fedora:$version" ;;
        rocky) echo "docker.io/rockylinux/rockylinux:${version%%.*}" ;;
        almalinux) echo "docker.io/library/almalinux:${version%%.*}" ;;
    esac
}

# Builds the headless programs for the server here; output to its own log.
build_here() {
    local context
    context=$(mktemp -d)
    trap 'rm -rf "$context"' RETURN
    cp "$source_dir/install.sh" "$context/install.sh"
    printf 'FROM %s\nCOPY install.sh /install.sh\nRUN bash /install.sh --headless --deps-only\n' "$base" >"$context/Containerfile"
    echo "== the build image $image (made once)"
    "$engine" build -q -t "$image" -f "$context/Containerfile" "$context" || return 1
    local user=()
    # Docker runs as root unless told; podman's root is this user already.
    [[ $engine == *docker ]] && user=(--user "$(id -u):$(id -g)")
    mkdir -p "$build_cache"
    echo "== building in $build_cache"
    "$engine" run --rm --security-opt label=disable "${user[@]}" -v "$source_dir:/src:ro" -v "$build_cache:/build" "$image" \
        sh -c "$container_build"
}

# In the build container: the programs, then the packages that hold the
# libraries they link to, by that system's own package manager (so the names
# are this release's: libglib2.0-0t64 on Ubuntu 24.04, libglib2.0-0 on 22.04).
# shellcheck disable=SC2016
container_build='
set -e
cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGIBSON_HEADLESS=ON -DGIBSON_TESTS=OFF >/dev/null
cmake --build /build --target gibson-headless gibson-gen gibson-exec gibson-attach
libraries=$(for program in gibson-headless gibson-gen gibson-exec gibson-attach; do ldd "/build/$program"; done |
    awk "/=> \\//{print \$3}" | sort -u)
for library in $libraries; do
    real=$(readlink -f "$library")
    if command -v dpkg-query >/dev/null; then
        # A merged /usr: the file may be registered under either name.
        for path in "$library" "$real" "/usr$library" "${library#/usr}" "${real#/usr}"; do
            dpkg-query -S "$path" 2>/dev/null && break
        done | grep -v "^diversion" | cut -d: -f1 | head -n 1
    else
        rpm -qf --qf "%{NAME}\n" "$real"
    fi
done | sort -u >/build/runtime-packages
echo "runtime packages: $(tr "\n" " " </build/runtime-packages)"
test -s /build/runtime-packages
'

# Installs packages there as root, those not installed yet; apt's lists are
# fetched once (NO_UPDATE=1 after). Names are checked: they come from a list.
install_there() {
    local name
    for name in "$@"; do
        [[ $name =~ ^[a-z0-9][a-z0-9.+_-]*$ ]] || return 1
    done
    # shellcheck disable=SC2016
    as_login $sudo env NO_UPDATE="${NO_UPDATE:-}" bash -s -- "$@" <<'EOF'
set -e
if command -v apt-get >/dev/null; then
    export DEBIAN_FRONTEND=noninteractive
    missing=()
    for package in "$@"; do
        dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || missing+=("$package")
    done
    [ ${#missing[@]} -eq 0 ] && exit 0
    [ -n "$NO_UPDATE" ] || apt-get update -q
    apt-get install -y -q --no-install-recommends "${missing[@]}"
elif command -v dnf >/dev/null; then
    dnf install -y -q "$@"
else
    echo "no apt-get or dnf there"
    exit 1
fi
EOF
}

remote_system=$(ssh "${ssh_opts[@]}" "$login_user@$host" '. /etc/os-release; echo "${ID:-} ${VERSION_ID:-} $(uname -m)"' 2>>"$log")
read -r remote_id remote_version remote_arch <<<"$remote_system"
printf 'the server: %s %s on %s\n' "${remote_id:-?}" "${remote_version:-?}" "${remote_arch:-?}" >>"$log"
here=0
engine=
base=
if [[ ${VPS_BUILD:-auto} != there && $remote_id =~ ^[a-z]+$ && $remote_version =~ ^[0-9.]+$ && $remote_arch == "$(uname -m)" ]]; then
    engine=$(command -v podman || command -v docker || true)
    base=$(build_base "$remote_id" "$remote_version")
    [[ -n $engine && -n $base ]] && here=1
fi
build_log=$log.build
if [[ $here == 1 ]]; then
    image=gibson-build:$remote_id-$remote_version
    build_cache=${XDG_CACHE_HOME:-$HOME/.cache}/gibson/vps-build/$remote_id-$remote_version-$remote_arch
    # While the server installs its packages (steps 2 to 4).
    build_here >"$build_log" 2>&1 &
    build_job=$!
else
    echo "it compiles on the server (no podman or docker here, another processor or system, or VPS_BUILD=there)" >>"$log"
fi

# ---- 2. Packages ----
# What ldd cannot see: GIO's TLS module, loaded while it runs, the programs
# Gibson runs (gen-dispatch, setup-generate), what receives the files, and what
# installs them (make install-headless).
readonly LOADED_PACKAGES=(glib-networking python3 rsync make)
if [[ $here == 1 ]]; then
    # Only what Gibson runs on: the libraries come with the build (step 5), and
    # the build tools after it starts, in the background.
    say_step 2 "Installing what Gibson runs on there"
    install_there "${LOADED_PACKAGES[@]}" ||
        fail "Could not install the packages there: Ubuntu, Debian, Fedora, Rocky and Alma are known (see the log)."
else
    say_step 2 "Installing the build tools there"
    # install.sh's headless set, the same as on a computer set up by hand; it runs as root there.
    as_login $sudo bash -s -- --headless --deps-only <"$source_dir/install.sh" ||
        fail "Could not install the packages there: Ubuntu, Debian, Fedora, Rocky and Alma are known (see the log)."
fi

# ---- 3. The user, lingering, the firewall, swap ----
say_step 3 "Preparing the $vps_user account and opening port $GIBSON_PORT"
as_login $sudo env VPS_USER="$vps_user" LOGIN_USER="$login_user" PORT="$GIBSON_PORT" SWAP_FILE="$SWAP_FILE" bash -s <<'EOF' ||
set -e
if ! id "$VPS_USER" >/dev/null 2>&1; then
    useradd -m -s /bin/bash "$VPS_USER"
fi
home=$(getent passwd "$VPS_USER" | cut -d: -f6)
login_home=$(getent passwd "$LOGIN_USER" | cut -d: -f6)
install -d -m 700 -o "$VPS_USER" -g "$(id -gn "$VPS_USER")" "$home/.ssh"
touch "$home/.ssh/authorized_keys"
if [[ -f $login_home/.ssh/authorized_keys && $login_home != "$home" ]]; then
    while IFS= read -r key; do
        [[ -z $key ]] && continue
        grep -qxF "$key" "$home/.ssh/authorized_keys" || printf '%s\n' "$key" >>"$home/.ssh/authorized_keys"
    done <"$login_home/.ssh/authorized_keys"
fi
chown "$VPS_USER:$(id -gn "$VPS_USER")" "$home/.ssh/authorized_keys"
chmod 600 "$home/.ssh/authorized_keys"
# Its services run with nobody logged in, and start at boot.
loginctl enable-linger "$VPS_USER"
if command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q '^Status: active'; then
    ufw allow "$PORT/tcp"
fi
if command -v firewall-cmd >/dev/null && firewall-cmd --state >/dev/null 2>&1; then
    firewall-cmd --permanent --add-port="$PORT/tcp"
    firewall-cmd --reload
fi
# A small machine runs out of memory compiling: give it swap while it has none.
mem=$(awk '/^MemTotal/ {print $2}' /proc/meminfo)
swap=$(awk '/^SwapTotal/ {print $2}' /proc/meminfo)
if [[ $mem -lt 2000000 && $swap -eq 0 && ! -e $SWAP_FILE ]]; then
    fallocate -l 2G "$SWAP_FILE" 2>/dev/null || dd if=/dev/zero of="$SWAP_FILE" bs=1M count=2048
    chmod 600 "$SWAP_FILE"
    mkswap "$SWAP_FILE"
    swapon "$SWAP_FILE"
    echo "$SWAP_FILE none swap sw 0 0" >>/etc/fstab
    echo "added 2 GB of swap at $SWAP_FILE"
fi
EOF
    fail "Could not prepare the $vps_user account there (see the log)."
as_gibson true >>"$log" 2>&1 || fail "Cannot log in as $vps_user@$host with the same key."

# ---- 4. Source ----
say_step 4 "Sending Gibson's source"
as_gibson mkdir -p git/gibson >>"$log" 2>&1 || fail "Could not make ~/git/gibson there."
rsync -rlpzc --no-times --delete -e "ssh ${ssh_opts[*]}" \
    --exclude=/build/ --exclude='/build-*/' --exclude=/dist/ --exclude=/.cache/ --exclude=/.git/ \
    "$source_dir/" "$vps_user@$host:git/gibson/" >>"$log" 2>&1 || fail "Could not send the source (see the log)."

# ---- 5. Build, config, service ----
install_args="HEADLESS=ON"
if [[ $here == 1 ]]; then
    say_step 5 "Building Gibson on this computer for $remote_id $remote_version, then installing it there"
    built=0
    if wait "$build_job"; then
        built=1
    fi
    cat "$build_log" >>"$log"
    rm -f "$build_log"
    runtime=()
    if [[ $built == 1 ]]; then
        mapfile -t runtime <"$build_cache/runtime-packages"
        echo "the libraries it links to come in: ${runtime[*]}" >>"$log"
        NO_UPDATE=1 install_there "${runtime[@]}" >>"$log" 2>&1 || built=0
    fi
    if [[ $built == 1 ]] && rsync -rlpz -e "ssh ${ssh_opts[*]}" \
        "$build_cache/gibson-headless" "$build_cache/gibson-gen" "$build_cache/gibson-exec" "$build_cache/gibson-attach" \
        "$vps_user@$host:git/gibson/prebuilt/" >>"$log" 2>&1; then
        install_args="HEADLESS=ON PREBUILT=1 BUILD_DIR=prebuilt"
    else
        echo "the build here did not work; compiling on the server instead" >>"$log"
        say_step 5 "Building Gibson there (the first time takes a few minutes)"
    fi
else
    say_step 5 "Building Gibson there (the first time takes a few minutes)"
fi
# shellcheck disable=SC2016
as_gibson bash -s >>"$log" 2>&1 <<EOF || fail "Gibson did not build there (see the log)."
set -e
# The user manager's folder, for systemctl --user, when the login did not set it.
export XDG_RUNTIME_DIR=\${XDG_RUNTIME_DIR:-/run/user/\$(id -u)}
cd ~/git/gibson
avail=\$(awk '/^MemAvailable/ {print \$2}' /proc/meminfo)
swap=\$(awk '/^SwapFree/ {print \$2}' /proc/meminfo)
jobs=\$(( (avail + swap / 2) / $JOB_MEMORY_KB ))
cores=\$(nproc)
[ "\$jobs" -gt "\$cores" ] && jobs=\$cores
[ "\$jobs" -lt 1 ] && jobs=1
export CMAKE_BUILD_PARALLEL_LEVEL=\$jobs
gpus=\$(nvidia-smi -L 2>/dev/null | grep -c '^GPU' || true)
make install-headless $install_args
python3 ~/.local/share/gibson/setup-generate ~/.local/bin/gen-dispatch --server --gpus "\${gpus:-0}"
# What setup-generate changed is read at start.
systemctl --user restart gibson-headless.service
EOF

# Everything it links to is there: a missing library stops here, by its name.
missing_libraries=$(as_gibson 'for program in gibson-headless gibson-gen gibson-attach; do ldd ~/.local/bin/$program; done | grep "not found" | sort -u' 2>>"$log")
[[ -z $missing_libraries ]] || fail "Gibson there is missing libraries: $(echo "$missing_libraries" | awk '{print $1}' | tr '\n' ' ')"

# ---- 6. Who it is ----
say_step 6 "Starting Gibson there"
status=
for _ in $(seq 1 30); do
    if status=$(as_gibson 'XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/$(id -u)} ~/.local/bin/gibson-headless status' 2>>"$log"); then
        break
    fi
    status=
    sleep 1
done
[[ -n $status ]] || fail "Gibson did not start there (journalctl --user -u gibson-headless, as $vps_user)."
printf '%s\n' "$status" >>"$log"
fingerprint=$(printf '%s\n' "$status" | sed -n 's/^fingerprint: //p')
name=$(printf '%s\n' "$status" | sed -n 's/^name: //p')
[[ $fingerprint =~ ^[0-9a-f]{64}$ ]] || fail "Gibson there did not say who it is."

printf '\ndone: %s (%s)\n' "$name" "$fingerprint" >>"$log"
if [[ $here == 1 ]]; then
    # The build tools, for updates sent to it (they compile there) and for jobs that
    # compile: installed by the server itself, in the background, as root, with
    # install.sh's headless list. A job needing gcc in this first minute may have to
    # run again. Its log: /var/log/gibson-build-tools.log there.
    # Root runs a copy in /root sent from here, never ~/git/gibson/install.sh: that
    # tree is the $vps_user account's, which paired computers' jobs run as, so a job
    # could change the script under root's feet.
    # One string: ssh joins its arguments with spaces.
    if as_login $sudo sh -c "'umask 077 && cat >/root/gibson-install.sh'" <"$source_dir/install.sh"; then
        as_login "$sudo sh -c 'setsid nohup bash /root/gibson-install.sh --headless --deps-only >/var/log/gibson-build-tools.log 2>&1 </dev/null &'" ||
            echo "could not start installing the build tools there; updates install them" >>"$log"
    else
        echo "could not send install.sh for the build tools there; updates install them" >>"$log"
    fi
fi
if [[ $progress == 1 ]]; then
    printf 'DONE %s %s\n' "$fingerprint" "$name"
else
    echo "Gibson runs on $host as \"$name\"." >&2
    echo "Now, in Gibson: right-click the floor, Add Computer…, $target (untick setting it up), and it pairs." >&2
fi
