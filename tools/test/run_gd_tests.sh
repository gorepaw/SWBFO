#!/usr/bin/env bash
# Runs Godot test scripts (game/tests/*.gd) headless, in parallel, WITHOUT the
# build lock, against a snapshot of the game's GDExtension.
#
#   tools/test/run_gd_tests.sh [-j N] [-t SECONDS] [--keep] <test>... [-- <godot args>]
#   e.g. tools/test/run_gd_tests.sh -j 6 ammo_tooltip_test screen_fit_test
#
# A test is named as ammo_tooltip_test, ammo_tooltip_test.gd,
# game/tests/ammo_tooltip_test.gd or res://tests/ammo_tooltip_test.gd.
#   -j N        tests at a time (default 4)
#   -t SECONDS  per-test time limit (default 600); past it the test is killed
#   --keep      keep each test's scratch project (default: removed)
#   --clean     remove every kept run's scratch projects (junctions first), exit
# Exit status: 0 all passed, 1 a test failed, 2 usage/setup error, 3 stopped
# because a test opened a window.
#
# How it works:
# - The extension (game/bin's swbfo dlls, and their .pdb if any) is copied
#   ONCE per run to <run>/bin. No test loads game/bin, so Windows' lock on a
#   loaded dll never blocks a peer's swbfo_godot build, and a build mid-run
#   can't swap the dll under a test. (Build first, under ~/.swbfo/locked.sh;
#   then run this without it.)
# - Each test runs in its own scratch project, <run>/w/<n>/game: junctions to
#   game/'s folders (scenes, ui, tests, imported_assets, ...), copies of its
#   top-level files (project.godot, swbfo.gdextension, ...; not its *.sqlite),
#   bin/ -> the snapshot, and its own .godot with copies of the small caches
#   (extension_list.cfg, global_script_class_cache.cfg, uid_cache.bin) and a
#   junction to game/.godot/imported. No `godot --import` is needed.
# - res:// files a test writes at the top (res://<x>_temp.sqlite) land in its
#   scratch project, so two runs of one test don't share a database.
# - user:// is private per test: APPDATA and LOCALAPPDATA point into
#   <run>/w/<n>, so tests don't share (or read) the player's settings.cfg,
#   user:// test databases or Godot's log rotation.
# - Hosted solo servers bind port 0 (an ephemeral port) already: no clash.
# - Every test is --headless. A watcher kills any Godot of this run that opens
#   a window and stops the run (exit 3).
# - Pass/fail: a test passes if Godot exits 0 and no output line starts with
#   FAIL (tests print FAIL lines and quit(1)). Timeouts and crashes fail.
#   Each test's output is in <run>/logs/<test>.log.
# Environment: SWBFO_GODOT (the console Godot), SWBFO_GDTEST_DIR (where runs
# go; default $TEMP/swbfo_gdtests; runs older than 2 days are pruned).
#
# Teardown never deletes through a junction: each junction is rmdir'ed (no /s)
# first, and a scratch folder is only removed once none is left in it.

# The whole script is one { ... } block: bash parses it before running any of
# it, so editing this file during a run can't break that run.
{
set -u
REPO=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
GAME="$REPO/game"
GODOT=${SWBFO_GODOT:-E:/godot/godot-4.7.2/bin/godot.windows.editor.double.x86_64.console.exe}
BASE=${SWBFO_GDTEST_DIR:-$(cygpath -u "${TEMP:-/tmp}")/swbfo_gdtests}
JOBS=4
LIMIT=600
KEEP=0
CLEAN=0
TESTS=()
EXTRA=()

usage() { sed -n '2,15p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }
while [ $# -gt 0 ]; do
    case "$1" in
        -j) [ $# -ge 2 ] || usage; JOBS=$2; shift 2 ;;
        -j*) JOBS=${1#-j}; shift ;;
        -t) [ $# -ge 2 ] || usage; LIMIT=$2; shift 2 ;;
        --keep) KEEP=1; shift ;;
        --clean) CLEAN=1; shift ;;
        -h|--help) usage ;;
        --) shift; EXTRA=("$@"); break ;;
        -*) echo "unknown option $1" >&2; usage ;;
        *) TESTS+=("$1"); shift ;;
    esac
done
[ ${#TESTS[@]} -gt 0 ] || [ $CLEAN -eq 1 ] || usage
[[ "$JOBS" =~ ^[0-9]+$ ]] && [ "$JOBS" -ge 1 ] || { echo "bad -j $JOBS" >&2; exit 2; }
[[ "$LIMIT" =~ ^[0-9]+$ ]] || { echo "bad -t $LIMIT" >&2; exit 2; }
[ -f "$GODOT" ] || [ -f "$(cygpath -u "$GODOT")" ] || { echo "no Godot at $GODOT (set SWBFO_GODOT)" >&2; exit 2; }

NAMES=()
for t in "${TESTS[@]}"; do
    n=${t##*/}; n=${n%.gd}
    [ -f "$GAME/tests/$n.gd" ] || { echo "no test game/tests/$n.gd" >&2; exit 2; }
    NAMES+=("$n")
done

# ---------- junction-safe teardown ----------
win() { cygpath -w "$1"; }
# .cmd text written with C:/forward/slashes -> backslashes (keeps mklink /J).
to_cmd() { sed -e 's|/|\\|g' -e 's|mklink \\J|mklink /J|'; }

# Removes scratch project folder $1 (<run>/w/<n>): rmdir its junctions (listed
# in $1/junctions), then, if none is left, the rest.
remove_scratch() {
    local d=$1 dw bat j jw left=0
    [ -d "$d" ] || return 0
    if [ -f "$d/junctions" ]; then
        dw=$(cygpath -m "$d")
        bat="$d/unlink.cmd"
        { echo "@echo off"; while IFS= read -r j; do
            [ -n "$j" ] && echo "if exist \"$dw/$j\" rmdir \"$dw/$j\""; done < "$d/junctions"; } | to_cmd > "$bat"
        cmd //c "$(win "$bat")" >/dev/null 2>&1
        while IFS= read -r j; do
            [ -n "$j" ] && { [ -e "$d/$j" ] || [ -L "$d/$j" ]; } && { echo "warning: junction $d/$j is still there; leaving $d" >&2; left=1; }
        done < "$d/junctions"
    fi
    [ $left -eq 0 ] || return 1
    # Belt and braces: anything still link-like below means don't recurse.
    if [ -n "$(find "$d" -maxdepth 3 -type l -print -quit 2>/dev/null)" ]; then
        echo "warning: a link is left in $d; not removing it" >&2; return 1
    fi
    rm -rf "$d"
}

remove_run() {   # $1 = run folder
    local r=$1 w ok=1
    for w in "$r"/w/*/; do
        [ -d "$w" ] || continue
        remove_scratch "${w%/}" || ok=0
    done
    [ $ok -eq 1 ] || return 1
    rm -rf "$r/w" "$r/bin" "$r/tmpl"
}

# Prune old runs (their logs too), junctions first.
mkdir -p "$BASE" || exit 2
if [ $CLEAN -eq 1 ]; then
    rc=0
    for r in "$BASE"/gd-*/; do [ -d "$r" ] && { remove_run "${r%/}" || rc=1; }; done
    exit $rc
fi
for r in $(find "$BASE" -mindepth 1 -maxdepth 1 -type d -name 'gd-*' -mtime +2 2>/dev/null); do
    remove_run "$r" && rm -rf "$r"
done

RUNID="gd-$(date +%Y%m%d-%H%M%S)-$$"
RUN="$BASE/$RUNID"
LOGS="$RUN/logs"
RES="$RUN/results"
mkdir -p "$RUN/bin" "$RUN/tmpl" "$RUN/w" "$LOGS" "$RES" || exit 2
RUNW=$(win "$RUN")
RUNM=$(cygpath -m "$RUN")
GAMEM=$(cygpath -m "$GAME")

# ---------- the extension snapshot ----------
# The dll the editor binary loads (swbfo.gdextension's windows.debug entry,
# built by the Release config) must be there and settled: a build relinking
# it deletes it first, then writes it. Wait for it (up to SWBFO_GDTEST_WAIT
# seconds, default 1200), then copy every swbfo.*.dll / .pdb in game/bin. A
# copy taken while a link writes the file would fail or differ from it: retry
# until a copy matches its source.
NEED=$(sed -n 's/^windows\.debug\.double\.x86_64 *= *"res:\/\/bin\/\(.*\)".*/\1/p' "$GAME/swbfo.gdextension")
NEED=${NEED:-swbfo.windows.template_debug.double.x86_64.dll}
settled() {   # $1 exists and hasn't changed for 5 s
    local m
    [ -f "$1" ] || return 1
    m=$(stat -c %Y "$1" 2>/dev/null) || return 1
    [ $(( $(date +%s) - m )) -ge 5 ]
}
snapshot() {
    local f base tries ok said=0 t0=$SECONDS
    until settled "$GAME/bin/$NEED"; do
        [ $((SECONDS - t0)) -ge "${SWBFO_GDTEST_WAIT:-1200}" ] && { echo "game/bin/$NEED never settled: build swbfo_godot first" >&2; return 1; }
        [ $said -eq 0 ] && echo "waiting for game/bin/$NEED (missing or being written: a build?)" >&2
        said=1; sleep 2
    done
    for f in "$GAME"/bin/swbfo.*.dll "$GAME"/bin/swbfo.*.pdb; do
        [ -f "$f" ] || continue
        base=${f##*/}
        tries=0; ok=0
        while [ $tries -lt 60 ]; do
            if settled "$f" && cp -f "$f" "$RUN/bin/$base.part" 2>/dev/null && cmp -s "$f" "$RUN/bin/$base.part"; then
                mv -f "$RUN/bin/$base.part" "$RUN/bin/$base"; ok=1; break
            fi
            tries=$((tries + 1)); sleep 2
        done
        if [ $ok -eq 0 ]; then
            rm -f "$RUN/bin/$base.part"
            [ "$base" = "$NEED" ] && { echo "could not snapshot $f (a build writing it?)" >&2; return 1; }
        fi
    done
    [ -f "$RUN/bin/$NEED" ] || { echo "no $NEED snapshot (did a build delete it?)" >&2; return 1; }
}
snapshot || exit 2

# Small .godot caches and top-level files, copied once per run.
for f in extension_list.cfg global_script_class_cache.cfg uid_cache.bin scene_groups_cache.cfg; do
    [ -f "$GAME/.godot/$f" ] && cp -f "$GAME/.godot/$f" "$RUN/tmpl/"
done
[ -f "$RUN/tmpl/extension_list.cfg" ] || { echo "game/.godot/extension_list.cfg missing (open the project in the editor once)" >&2; exit 2; }
TOPFILES=()
TOPDIRS=()
for e in "$GAME"/* "$GAME"/.[!.]*; do
    [ -e "$e" ] || continue
    b=${e##*/}
    case "$b" in .godot|bin) continue ;; esac
    if [ -d "$e" ]; then TOPDIRS+=("$b")
    else
        case "$b" in *.sqlite|*.sqlite-*|*.db|*.db-*) continue ;; esac
        TOPFILES+=("$b")
    fi
done

# Builds scratch project <run>/w/$1/game.
# (Windows paths built from RUNM/GAMEM: a cygpath per junction costs seconds.)
make_scratch() {
    local d="$RUN/w/$1" g bat j gw="$RUNM/w/$1/game"
    g="$d/game"
    mkdir -p "$g/.godot" "$d/appdata" "$d/localappdata" "$d/tmp" || return 1
    for f in "${TOPFILES[@]}"; do cp -f "$GAME/$f" "$g/"; done
    cp -f "$RUN"/tmpl/* "$g/.godot/"
    : > "$d/junctions"
    bat="$d/link.cmd"
    {
        echo "@echo off"
        for j in "${TOPDIRS[@]}"; do
            echo "mklink /J \"$gw/$j\" \"$GAMEM/$j\" >nul"
            echo "game/$j" >> "$d/junctions"
        done
        echo "mklink /J \"$gw/bin\" \"$RUNM/bin\" >nul"
        echo "game/bin" >> "$d/junctions"
        if [ -d "$GAME/.godot/imported" ]; then
            echo "mklink /J \"$gw/.godot/imported\" \"$GAMEM/.godot/imported\" >nul"
            echo "game/.godot/imported" >> "$d/junctions"
        fi
    } | to_cmd > "$bat"
    cmd //c "$RUNW\\w\\$1\\link.cmd" >/dev/null 2>&1
    [ -d "$g/tests" ] && [ -d "$g/bin" ] || { echo "junctions failed in $d" >&2; return 1; }
}

# ---------- window watcher ----------
FLAG="$RUN/window_opened"
STOPW="$RUN/watcher.stop"
WPS="$RUN/watch.ps1"
# Kills any Godot of this run (its command line names the run) whose main
# window is visible and has a size on two polls in a row. (Process objects
# can report a stale window handle for an instant, under load or at exit.)
cat > "$WPS" <<'EOF'
param($Stop, $Flag, $RunId)
$ErrorActionPreference = 'SilentlyContinue'
Add-Type -Namespace W -Name U -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool IsWindowVisible(System.IntPtr h);
[DllImport("user32.dll")] public static extern bool GetWindowRect(System.IntPtr h, int[] r);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(System.IntPtr h, System.Text.StringBuilder s, int n);
'@
$seen = @{}
while (-not (Test-Path -LiteralPath $Stop)) {
  $now = @{}
  Get-CimInstance Win32_Process -Filter "Name LIKE 'godot%'" | Where-Object { $_.CommandLine -like "*$RunId*" } | ForEach-Object {
    $p = Get-Process -Id $_.ProcessId
    if (-not $p -or $p.MainWindowHandle -eq 0) { return }
    $h = $p.MainWindowHandle
    $r = New-Object int[] 4
    if (-not ([W.U]::IsWindowVisible($h) -and [W.U]::GetWindowRect($h, $r) -and ($r[2] - $r[0]) -gt 0 -and ($r[3] - $r[1]) -gt 0)) { return }
    $key = [string]$_.ProcessId
    $now[$key] = 1
    if ($seen.ContainsKey($key)) {
      $c = New-Object System.Text.StringBuilder 256
      [void][W.U]::GetClassName($h, $c, 256)
      ("pid {0} opened a window '{1}' (class {2}, {3},{4} to {5},{6}): {7}" -f $_.ProcessId, $p.MainWindowTitle, $c, $r[0], $r[1], $r[2], $r[3], $_.CommandLine) | Out-File -Append -Encoding utf8 -LiteralPath $Flag
      Stop-Process -Id $_.ProcessId -Force
    }
  }
  $seen = $now
  Start-Sleep -Milliseconds 500
}
EOF
powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$(win "$WPS")" "$(win "$STOPW")" "$(win "$FLAG")" "$RUNID" >/dev/null 2>&1 &
WATCHER=$!

# ---------- one test ----------
kill_tree() { [ -n "${1:-}" ] && MSYS_NO_PATHCONV=1 taskkill /T /F /PID "$1" >/dev/null 2>&1; }

run_one() {   # $1 = index, $2 = test name
    local i=$1 n=$2 d="$RUN/w/$1" log="$LOGS/$2.log" gp wp="" start rc status
    start=$(date +%s.%N)
    if ! make_scratch "$i" > "$log" 2>&1; then
        echo "SETUP 1 0 $n" > "$RES/$i"; return
    fi
    (
        dw="$RUNM/w/$i"
        export APPDATA="$dw/appdata" LOCALAPPDATA="$dw/localappdata" TEMP="$dw/tmp" TMP="$dw/tmp"
        exec "$GODOT" --headless --path "$dw/game" --script "res://tests/$n.gd" "${EXTRA[@]}"
    ) >> "$log" 2>&1 < /dev/null &
    gp=$!
    status=""
    local t0=$SECONDS k=0
    while kill -0 "$gp" 2>/dev/null; do
        [ -z "$wp" ] && { read -r wp < "/proc/$gp/winpid"; } 2>/dev/null
        if [ $((SECONDS - t0)) -ge "$LIMIT" ]; then status=TIMEOUT; kill_tree "$wp"; break; fi
        if [ -f "$FLAG" ] || [ -f "$RUN/abort" ]; then status=ABORTED; kill_tree "$wp"; break; fi
        # A test whose extension or scripts don't load never reaches quit().
        if [ $((k % 5)) -eq 4 ] && grep -qE 'Error loading extension|SCRIPT ERROR: Parse Error' "$log"; then
            sleep 1; status=BROKEN; kill_tree "$wp"; break
        fi
        k=$((k + 1))
        if [ $k -lt 25 ]; then sleep 0.2; else sleep 0.5; fi
    done
    wait "$gp"; rc=$?
    if [ -z "$status" ]; then
        if [ $rc -ne 0 ]; then status=FAIL
        elif grep -qE '^[[:space:]]*FAIL' "$log"; then status=FAIL
        else status=PASS
        fi
    fi
    local secs
    secs=$(awk -v a="$start" -v b="$(date +%s.%N)" 'BEGIN { printf "%.1f", b - a }')
    echo "$status $rc $secs $n" > "$RES/$i"
    [ $KEEP -eq 1 ] || remove_scratch "$d"
}

# ---------- the pool ----------
PIDS=()
on_signal() {
    trap - INT TERM HUP
    touch "$RUN/abort" "$STOPW"
    [ ${#PIDS[@]} -gt 0 ] && wait "${PIDS[@]}" 2>/dev/null
    [ $KEEP -eq 1 ] || remove_run "$RUN"
    echo "interrupted; logs in $(win "$LOGS")" >&2
    exit 130
}
trap on_signal INT TERM HUP

T0=$(date +%s.%N)
echo "run $RUNID: ${#NAMES[@]} test(s), -j $JOBS, extension snapshot in $(win "$RUN/bin")"
running=0
i=0
stopped=0
for n in "${NAMES[@]}"; do
    if [ -f "$FLAG" ]; then stopped=1; break; fi
    while :; do
        running=0
        for p in "${PIDS[@]}"; do kill -0 "$p" 2>/dev/null && running=$((running + 1)); done
        [ $running -lt "$JOBS" ] && break
        sleep 0.3
    done
    if [ -f "$FLAG" ]; then stopped=1; break; fi
    i=$((i + 1))
    run_one "$i" "$n" &
    PIDS+=($!)
done
[ ${#PIDS[@]} -gt 0 ] && wait "${PIDS[@]}"
touch "$STOPW"
WALL=$(awk -v a="$T0" -v b="$(date +%s.%N)" 'BEGIN { printf "%.1f", b - a }')
[ -f "$FLAG" ] && stopped=1

# ---------- summary ----------
pass=0; fail=0; sum=0
FAILED=()
for f in "$RES"/*; do
    [ -f "$f" ] || continue
    read -r st rc secs n < "$f"
    sum=$(awk -v a="$sum" -v b="$secs" 'BEGIN { printf "%.1f", a + b }')
    if [ "$st" = PASS ]; then pass=$((pass + 1)); else fail=$((fail + 1)); FAILED+=("$n"); fi
done
echo
for f in $(ls "$RES" | sort -n); do
    read -r st rc secs n < "$RES/$f"
    printf '%-7s %6ss  exit %-4s %s\n' "$st" "$secs" "$rc" "$n"
done
for n in "${FAILED[@]}"; do
    echo
    echo "---- $n (last lines of $(win "$LOGS/$n.log")):"
    grep -vE '^[[:space:]]*$|Leaked|leaked|still in use|^ +at: ' "$LOGS/$n.log" | tail -15
done
echo
if [ $stopped -eq 1 ]; then
    echo "STOPPED: a test opened a window (tests must be --headless):"
    sed "1s/^\xEF\xBB\xBF//" "$FLAG"
fi
notrun=$(( ${#NAMES[@]} - pass - fail ))
echo "== $pass passed, $fail failed$([ $notrun -gt 0 ] && echo ", $notrun not run") (-j $JOBS, ${WALL}s wall, ${sum}s of test time)"
echo "== logs: $(win "$LOGS")"
wait "$WATCHER" 2>/dev/null
[ $KEEP -eq 1 ] || remove_run "$RUN"
[ $stopped -eq 1 ] && exit 3
[ $fail -eq 0 ] && [ $notrun -eq 0 ] && exit 0
exit 1
}
