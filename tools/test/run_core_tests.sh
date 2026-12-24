#!/usr/bin/env bash
# Runs every built C++ test (core, tools, server) at once, N at a time, from
# the repo root (the tests read game/ by relative path). ctest isn't used.
#
# Usage: tools/test/run_core_tests.sh [-j N] [-b BUILD_DIR] [-c CONFIG] [-t SECONDS] [test ...]
#   -j  tests at a time (default 12; -j 1 runs them one after another)
#   -b  build folder (default $SWBFO_BUILD_DIR, else build/msvc)
#   -c  configuration of a multi-config build (default Release)
#   -t  a test still running after this long fails (default 1200)
#   test names: run only these (default: every *_test the CMakeLists name)
#
# Each test's output goes to BUILD_DIR/test_logs/<test>.log; the summary
# lists the passed and failed tests and each failure's FAIL lines. Exits 1
# when any test failed or wasn't built.
#
# Each test also runs with TMP/TEMP/TMPDIR set to a folder of its own (the
# core tests make a per-process one under it again, core/tests/test_support.h),
# so the fixed temp file names tests use never meet.
set -u

jobs=12
build=${SWBFO_BUILD_DIR:-build/msvc}
config=Release
limit=1200
while getopts "j:b:c:t:h" opt; do
    case $opt in
        j) jobs=$OPTARG ;;
        b) build=$OPTARG ;;
        c) config=$OPTARG ;;
        t) limit=$OPTARG ;;
        *) sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
    esac
done
shift $((OPTIND - 1))

repo=$(cd "$(dirname "$0")/../.." && pwd)
cd "$repo" || exit 2
[ -d "$build" ] || { echo "no build folder $build (-b)"; exit 2; }
build=$(cd "$build" && pwd)

# The test list, found the way the verify scripts find it.
if [ $# -gt 0 ]; then
    tests="$*"
else
    tests=$(grep -ohE '\b[a-z0-9_]+_test\b' core/CMakeLists.txt core/tests/CMakeLists.txt \
                tools/CMakeLists.txt server/CMakeLists.txt 2>/dev/null | grep -v '^add_test$' | sort -u)
fi

logs="$build/test_logs"
mkdir -p "$logs"
# Slowest first (last run's times), so a long test doesn't start last.
order=$(for t in $tests; do
    s=$(cat "$logs/$t.seconds" 2>/dev/null || echo 9999)
    echo "$s $t"
done | sort -rn | awk '{print $2}')

missing=""
list=""
for t in $order; do
    exe=""
    for d in core tools server tools/swg tools/bf2 tools/extract; do
        for f in "$build/$d/$config/$t.exe" "$build/$d/$config/$t" "$build/$d/$t.exe" "$build/$d/$t"; do
            [ -f "$f" ] && { exe=$f; break 2; }
        done
    done
    if [ -z "$exe" ]; then missing="$missing $t"; continue; fi
    rm -f "$logs/$t.log" "$logs/$t.rc"
    list="$list$t $exe"$'\n'
done

run_one() {
    local t=$1 exe=$2
    local tmp="$logs/tmp/$t"
    rm -rf "$tmp"
    mkdir -p "$tmp"
    local tmpw=$tmp
    command -v cygpath > /dev/null && tmpw=$(cygpath -w "$tmp")
    local began=$SECONDS
    TMP=$tmpw TEMP=$tmpw TMPDIR=$tmp timeout "$limit" "$exe" > "$logs/$t.log" 2>&1
    local rc=$?
    echo $((SECONDS - began)) > "$logs/$t.seconds"
    echo $rc > "$logs/$t.rc"
    if [ $rc -eq 0 ]; then
        rm -rf "$tmp"
        echo "  ok   $t ($((SECONDS - began)) s)"
    else
        [ $rc -eq 124 ] && echo "TIMED OUT after $limit s" >> "$logs/$t.log"
        echo "  FAIL $t (exit $rc, $((SECONDS - began)) s)"
    fi
}
export -f run_one
export logs limit

count=$(printf '%s' "$list" | grep -c .)
echo "== $count tests, $jobs at a time, from $repo (logs: $logs)"
began=$SECONDS
printf '%s' "$list" | xargs -P "$jobs" -L 1 bash -c 'run_one "$0" "$1"'
took=$((SECONDS - began))

passed=0
failed=""
for t in $order; do
    [ -f "$logs/$t.rc" ] || continue
    if [ "$(cat "$logs/$t.rc")" = 0 ]; then passed=$((passed + 1)); else failed="$failed $t"; fi
done
rmdir "$logs/tmp" 2> /dev/null

echo
echo "== passed $passed, failed $(echo $failed | wc -w), not built $(echo $missing | wc -w), in ${took} s"
for t in $failed; do
    echo "-- FAILED $t (exit $(cat "$logs/$t.rc")): $logs/$t.log"
    grep -E 'FAIL|[Ee]rror|TIMED OUT|[Aa]ssert' "$logs/$t.log" | head -12
done
for t in $missing; do echo "-- NOT BUILT $t"; done
[ -z "$failed" ] && [ -z "$missing" ]
