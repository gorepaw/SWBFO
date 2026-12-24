#!/usr/bin/env bash
# The VPS side of tools/test/vps_test.sh: sent over SSH and run as
# `chrt -i 0 nice -n 19 ionice -c3 bash -s -- <command> ...` (the VPS is also
# the live game server, so everything here stays at the lowest priority: CPU
# only when nothing else wants it, disk only when idle). Works only in
# ~/testrunner; never touches the live service, /opt/swbfo, /var/lib/swbfo,
# the deploy's ~/src, ~/build, ~/deploy or the balance runs in ~/balance.
#
#   have <sha>                     "present", or the commits it has (thin-pack bases)
#   run <sha> <jobs> <mode> [test ...]
#       mode: tests (build all, run the tests), release (build the release
#       server only, into ~/testrunner/release/<sha12>/bin) or both.
#
# Layout: ~/testrunner/src (a git checkout, updated by checkout so only changed
# files get new mtimes: incremental builds), ~/testrunner/build (Release,
# without Godot), ~/testrunner/assets/imported_assets (the server's part of
# imported_assets, tools/test/vps_assets.py), ~/testrunner/logs.
set -u
TR=$HOME/testrunner
cmd=${1:-}
shift || true

case $cmd in
have)
    sha=$1
    mkdir -p "$TR"
    [ -d "$TR/src/.git" ] || git init -q "$TR/src"
    if git -C "$TR/src" cat-file -e "$sha^{commit}" 2> /dev/null; then
        echo present
    else
        git -C "$TR/src" for-each-ref --sort=-committerdate --count=40 --format='%(objectname)' refs/tested
    fi
    exit 0
    ;;
run) ;;
*)
    echo "vps_remote.sh: unknown command '$cmd'"
    exit 2
    ;;
esac

sha=$1 jobs=$2 mode=$3
shift 3
[ "$jobs" -gt 6 ] 2> /dev/null && jobs=6   # the live server keeps 2 of the 8 cores
short=${sha:0:12}
mkdir -p "$TR/logs"
log=$TR/logs

# One run at a time (another agent's run waits here).
exec 9> "$TR/.lock"
if ! flock -n 9; then
    echo "[vps] another run holds ~/testrunner: waiting"
    flock 9
fi

began=$(date '+%Y-%m-%d %H:%M:%S')
t0=$SECONDS
say() { echo "[vps] $*"; }

# Tests that can't run here, with why. Every other test runs with its exported
# data: the server's part of imported_assets (terrain, maps, vehicles, items,
# loadouts, chat, structures, combos) covers all they read (2026-12-24: no test
# printed a "no exported ..." skip on the VPS).
declare -A SKIP=([extract_test]="Windows only: tools/CMakeLists.txt builds the installer extractor on WIN32")

cd "$TR/src" || exit 2
if ! git checkout -q -f --detach "$sha"; then
    say "checkout of $short failed"
    exit 2
fi
git clean -fdq -e /game/imported_assets
if [ -d "$TR/assets/imported_assets" ]; then
    ln -sfn "$TR/assets/imported_assets" game/imported_assets
else
    rm -f game/imported_assets
    say "no ~/testrunner/assets/imported_assets: tests needing exported data skip their parts"
fi
say "checked out $short $(git log -1 --format=%s | cut -c1-90)"

export CC=gcc-14 CXX=g++-14
launcher=()
if command -v ccache > /dev/null; then
    launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
t=$SECONDS
# Configure once: afterwards the build re-runs CMake itself when a CMakeLists
# changes (that's how a new test gets built). Configuring every time would
# rebuild unshield, whose config header third_party/CMakeLists.txt rewrites.
if [ ! -f "$TR/build/CMakeCache.txt" ]; then
    if ! cmake -S "$TR/src" -B "$TR/build" -DCMAKE_BUILD_TYPE=Release -DSWBFO_BUILD_GODOT=OFF "${launcher[@]}" \
        > "$log/configure.log" 2>&1; then
        tail -20 "$log/configure.log"
        rm -f "$TR/build/CMakeCache.txt"
        say "configure failed"
        exit 1
    fi
fi
t_conf=$((SECONDS - t))

targets=()
[ "$mode" = release ] && targets=(--target swbfo_server swbfo_probe swbfo_public_export)
t=$SECONDS
if ! cmake --build "$TR/build" -j "$jobs" "${targets[@]}" > "$log/build.log" 2>&1; then
    { grep -E 'error|Error [0-9]|No rule' "$log/build.log" || tail -20 "$log/build.log"; } | sort -u | head -30
    say "build failed ($((SECONDS - t)) s); full log: ~/testrunner/logs/build.log"
    exit 1
fi
t_build=$((SECONDS - t))
compiled=$(grep -c 'Building C' "$log/build.log")
say "configure ${t_conf} s, build ${t_build} s ($compiled files compiled, -j $jobs)"

if [ "$mode" = release ] || [ "$mode" = both ]; then
    rel=$TR/release/$short
    rm -rf "$rel.new" && mkdir -p "$rel.new/bin"
    cp "$TR/build/server/swbfo_server" "$TR/build/server/swbfo_probe" "$TR/build/server/swbfo_public_export" "$rel.new/bin/"
    echo "$sha" > "$rel.new/COMMIT"
    rm -rf "$rel" && mv "$rel.new" "$rel"
    # Keep the newest 3.
    ls -1dt "$TR"/release/*/ 2> /dev/null | tail -n +4 | xargs -r rm -rf
    say "release server: ~/testrunner/release/$short/bin ($(du -sh "$rel/bin" | cut -f1))"
fi

rc=0
if [ "$mode" != release ]; then
    if [ $# -gt 0 ]; then
        tests="$*"
    else
        tests=$(grep -ohE '\b[a-z0-9_]+_test\b' core/CMakeLists.txt core/tests/CMakeLists.txt \
            tools/CMakeLists.txt server/CMakeLists.txt 2> /dev/null | grep -v '^add_test$' | sort -u)
    fi
    run=""
    for n in $tests; do
        if [ -n "${SKIP[$n]:-}" ]; then
            echo "  skip $n (${SKIP[$n]})"
        else
            run="$run $n"
        fi
    done
    t=$SECONDS
    if [ -f tools/test/run_core_tests.sh ]; then
        say "tests: tools/test/run_core_tests.sh -j $jobs"
        bash tools/test/run_core_tests.sh -j "$jobs" -b "$TR/build" -t 1500 $run
        rc=$?
    else
        # This commit has no parallel runner yet: one at a time, as on Windows.
        logs=$TR/build/test_logs
        rm -rf "$logs" && mkdir -p "$logs"
        count=$(echo $run | wc -w)
        say "tests: $count, one at a time (no tools/test/run_core_tests.sh in $short), logs ~/testrunner/build/test_logs"
        passed=0 failed="" missing=""
        for n in $run; do
            exe=""
            for d in core tools server; do
                [ -x "$TR/build/$d/$n" ] && { exe=$TR/build/$d/$n; break; }
            done
            if [ -z "$exe" ]; then missing="$missing $n"; continue; fi
            s=$SECONDS
            mkdir -p "$logs/tmp/$n"
            TMPDIR=$logs/tmp/$n TMP=$logs/tmp/$n TEMP=$logs/tmp/$n timeout 1500 "$exe" > "$logs/$n.log" 2>&1
            r=$?
            rm -rf "$logs/tmp/$n"
            if [ $r -eq 0 ]; then
                passed=$((passed + 1))
                echo "  ok   $n ($((SECONDS - s)) s)"
            else
                [ $r -eq 124 ] && echo "TIMED OUT after 1500 s" >> "$logs/$n.log"
                failed="$failed $n"
                echo "  FAIL $n (exit $r, $((SECONDS - s)) s)"
            fi
        done
        rmdir "$logs/tmp" 2> /dev/null
        echo
        echo "== passed $passed, failed $(echo $failed | wc -w), not built $(echo $missing | wc -w), in $((SECONDS - t)) s"
        for n in $failed; do
            echo "-- FAILED $n: ~/testrunner/build/test_logs/$n.log"
            grep -E 'FAIL|[Ee]rror|TIMED OUT|[Aa]ssert' "$logs/$n.log" | head -12
        done
        for n in $missing; do echo "-- NOT BUILT $n"; done
        [ -z "$failed" ] && [ -z "$missing" ] || rc=1
    fi
    t_tests=$((SECONDS - t))
    say "tests ${t_tests} s"
fi

# The live server while this ran: still up, and its worst tick.
state=$(systemctl is-active swbfo-galaxy 2> /dev/null)
perf=$(sudo -n journalctl -u swbfo-galaxy --since "$began" --no-pager -o cat 2> /dev/null | grep -E '\] perf: tick' |
    sed -E 's/.*tick ([0-9.]+) ms avg, ([0-9.]+) ms worst.*/\1 \2/' |
    awk '{ n++; a += $1; if ($2 > w) w = $2 } END { if (n) printf "%d perf lines, avg tick %.2f ms, worst %.2f ms", n, a / n, w }')
slow=$(sudo -n journalctl -u swbfo-galaxy --since "$began" --no-pager -o cat 2> /dev/null | grep -c 'slow pass')
say "live swbfo-galaxy: $state; ${perf:-no perf lines}; slow passes: $slow"
kb=$(du -sk "$TR" 2> /dev/null | cut -f1)
say "total $((SECONDS - t0)) s; ~/testrunner uses $((kb / 1024)) MB"
[ "$kb" -gt 10485760 ] && say "WARNING: ~/testrunner is over its 10 GB budget"
exit $rc
