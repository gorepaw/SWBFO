#!/usr/bin/env bash
# Builds a commit on the VPS and runs the C++ tests there (Linux, Release,
# without Godot), so a full suite doesn't hold up this machine. Run from Git Bash.
#
# Usage: tools/test/vps_test.sh [options] [commit]     (commit: default HEAD)
#   -j N              build jobs and tests at a time (default 6, at most 6)
#   --release-server  also copy the commit's swbfo_server, swbfo_probe and
#                     swbfo_public_export to ~/testrunner/release/<sha12>/bin
#   --release-only    build only those three (no tests)
#   --no-assets       don't sync imported_assets first
#   -t "a_test b_test"  run only these tests
#
# The VPS is also the LIVE game server: everything there runs SCHED_IDLE at
# nice 19 and ionice idle, at most 6 jobs, in ~/testrunner only (tools/test/vps_remote.sh).
# One run at a time: a second caller waits for the first.
#
# What goes over: the commit as a thin git pack against commits the VPS already
# has (a few KB to a few MB), checked out in ~/testrunner/src so only changed
# files rebuild; and the server's part of imported_assets when it changed here
# (tools/test/vps_assets.py; the first sync is about 2 GB). Builds from the
# commit only, never from uncommitted changes.
#
# Host: SWBFO_SERVER_HOST (default 31.132.63.135), key SWBFO_VPS_KEY (default
# ~/.ssh/swbfo_vps_ed25519), user ops.
set -uo pipefail

jobs=6
mode=tests
assets=1
tests=""
commit=HEAD
while [ $# -gt 0 ]; do
    case $1 in
        -j) jobs=$2; shift ;;
        --release-server) mode=both ;;
        --release-only) mode=release ;;
        --no-assets) assets=0 ;;
        -t) tests=$2; shift ;;
        -h|--help) sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        -*) echo "unknown option $1 (--help)"; exit 2 ;;
        *) commit=$1 ;;
    esac
    shift
done
[ "$jobs" -gt 6 ] 2> /dev/null && jobs=6

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
host=${SWBFO_SERVER_HOST:-31.132.63.135}
key=${SWBFO_VPS_KEY:-$HOME/.ssh/swbfo_vps_ed25519}
target=ops@$host
sshv() { ssh -i "$key" -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30 "$target" "$@"; }
remote() { sshv "chrt -i 0 nice -n 19 ionice -c3 bash -s -- $*" < "$here/vps_remote.sh"; }

sha=$(git -C "$repo" rev-parse --verify "$commit^{commit}") || exit 2
began=$SECONDS
echo "[vps] $sha $(git -C "$repo" log -1 --format=%s "$sha" | cut -c1-90)"

# The commit: a thin pack against what the VPS has.
known=$(remote have "$sha") || { echo "[vps] cannot reach $host"; exit 2; }
if [ "$known" != present ]; then
    bases=""
    for k in $known; do
        git -C "$repo" cat-file -e "$k^{commit}" 2> /dev/null && bases="$bases ^$k"
    done
    t=$SECONDS
    pack=$(mktemp)
    printf '%s\n' "$sha" $bases | git -C "$repo" pack-objects --revs --thin --stdout -q > "$pack"
    bytes=$(wc -c < "$pack")
    sshv "cd ~/testrunner/src && nice -n 19 git index-pack --stdin --fix-thin > /dev/null && git update-ref refs/tested/$sha $sha" < "$pack"
    ok=$?
    rm -f "$pack"
    if [ $ok -ne 0 ]; then
        echo "[vps] sending the commit failed"
        exit 2
    fi
    echo "[vps] sent the commit: $((bytes / 1024)) KB ($(echo $bases | wc -w) base commits) in $((SECONDS - t)) s"
fi

if [ $assets = 1 ] && [ $mode != release ]; then
    winkey=$key
    command -v cygpath > /dev/null && winkey=$(cygpath -w "$key")
    python -I -X utf8 "$here/vps_assets.py" "$repo/game/imported_assets" --host "$host" --key "$winkey" ||
        echo "[vps] assets not synced: tests needing exported data may skip parts or fail"
fi

remote run "$sha" "$jobs" "$mode" $tests
rc=$?
echo "[vps] done in $((SECONDS - began)) s (exit $rc)"
exit $rc
