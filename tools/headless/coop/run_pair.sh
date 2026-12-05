#!/usr/bin/env bash
# run_pair.sh <name> [MODE_KEYS]: one two-copy online race (host.sh + guest.sh)
# under a watchdog. Run folder: $SCR/<name> (runH, runG, *.out, watchdog.txt).
#   HARD=1800   seconds before both copies are killed whatever happens
#   STALL=300   seconds without a new progress line in either copy's log
#               (menu, net, quickplay, cars step, autopilot) or driver output
# On a stop: both copies killed, the last progress lines of each copy and the
# drivers' last lines go to watchdog.txt and stdout. Exit 0 = guest finished.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
SCR=${SCR:-$(cd "$HERE/../../.." && pwd)/build/coop-runs}
export S=$SCR/$1; export MODE_KEYS="${2:-}"
HARD=${HARD:-1800}; STALL=${STALL:-300}
rm -rf "$S"; mkdir -p "$S"
KEY='\[MENU\]|\[NET\]|QUICKPLAY|cars step|AUTOPILOT|\[ONLINE\]|\[COOP\]'
progress() { { cat "$S"/*.out; grep -ahE "$KEY" "$S"/run?/log.txt; } 2>/dev/null | wc -l; }
killall_copies() {
    : > "$S/runH/stop" 2>/dev/null; : > "$S/runG/stop" 2>/dev/null
    for f in "$S"/run?/pid; do [ -f "$f" ] && kill "$(cat "$f")" 2>/dev/null; done
    [ -n "${HP:-}" ] && kill "$HP" 2>/dev/null; [ -n "${GP:-}" ] && kill "$GP" 2>/dev/null
}
report() {
    { echo "STOP: $1 after $(( $(date +%s) - T0 )) s"
      for r in runH runG; do echo "-- $r last progress"; grep -ahE "$KEY" "$S/$r/log.txt" 2>/dev/null | tail -n 4 | cut -c1-200; done
      for o in host guest; do echo "-- $o driver"; tail -n 3 "$S/$o.out" 2>/dev/null; done
    } | tee "$S/watchdog.txt"
}
LOBBY_BIN=${LOBBY_BIN:-$(cd "$HERE/../../.." && pwd)/build/lobby/takedawn-lobby}
[ -x "$LOBBY_BIN" ] || { echo "no $LOBBY_BIN: cmake -S tools/lobby -B build/lobby -G Ninja && cmake --build build/lobby"; exit 2; }
# the copies race at a few frames a second: the race is held an hour (the
# server's 12 min ran out in a 1-lap co-op event with its post-race)
TAKEDAWN_LOBBY_RACE_HOLD_SECS=${RACE_HOLD:-3600} "$LOBBY_BIN" --port "${LOBBY_PORT:-31810}" --bind 127.0.0.1 --public 127.0.0.1 > "$S/lobby.log" 2>&1 & LP=$!
sleep 1
kill -0 "$LP" 2>/dev/null || { echo "the local lobby did not start:"; cat "$S/lobby.log"; exit 2; }
trap 'killall_copies; kill $LP 2>/dev/null' EXIT
T0=$(date +%s)
echo "start $1 (mode keys '${MODE_KEYS}') $(date +%H:%M)"
"$HERE/${HOST_SH:-host.sh}" > "$S/host.out" 2>&1 & HP=$!
sleep 60
"$HERE/${GUEST_SH:-guest.sh}" > "$S/guest.out" 2>&1 & GP=$!
# video of both copies (VIDEO=0: none): 30 frames a second of game time, 480p,
# in $VIDEO_DIR/<name>-host.mp4 and -guest.mp4
if [ "${VIDEO:-1}" = 1 ]; then
    mkdir -p "$S/runH" "$S/runG"
    python3 "$HERE/record.py" "$S/runH" "$S/frames-host" "$S/rec.stop" & RH=$!
    python3 "$HERE/record.py" "$S/runG" "$S/frames-guest" "$S/rec.stop" & RG=$!
fi
last=$(progress); lt=$(date +%s); rc=1
while :; do
    sleep 10
    if ! kill -0 "$GP" 2>/dev/null; then
        wait "$GP"; g=$?; [ $g = 0 ] && { rc=0; report "guest done"; } || report "guest failed (rc $g)"; break
    fi
    kill -0 "$HP" 2>/dev/null || { report "host driver ended early"; break; }
    now=$(date +%s); p=$(progress)
    [ "$p" != "$last" ] && { last=$p; lt=$now; }
    [ $(( now - lt )) -gt "$STALL" ] && { report "no progress for $STALL s"; break; }
    [ $(( now - T0 )) -gt "$HARD" ] && { report "hard timeout $HARD s"; break; }
done
killall_copies; sleep 3
if [ "${VIDEO:-1}" = 1 ]; then
    : > "$S/rec.stop"; wait "$RH" "$RG" 2>/dev/null
    VD=${VIDEO_DIR:-$HOME/Videos/takedawn-coop-tests}; mkdir -p "$VD"
    for w in host guest; do
        ls "$S/frames-$w"/*.jpg > /dev/null 2>&1 || continue
        ffmpeg -loglevel error -y -framerate ${VIDEO_FPS_IN:-15} -pattern_type glob -i "$S/frames-$w/*.jpg" \
            -vf "scale=-2:480,fps=30,format=yuv420p" -c:v libx264 -preset medium -crf 30 -movflags +faststart \
            "$VD/$1-$w.mp4" && rm -rf "$S/frames-$w"
    done
    echo "video: $VD/$1-host.mp4, $VD/$1-guest.mp4" | tee -a "$S/watchdog.txt"
fi
for r in runH runG; do echo "$r cars per step: $(grep -a 'cars step' "$S/$r/log.txt" 2>/dev/null | awk -F'|' '{print NF-1}' | sort | uniq -c | tr '\n' ' ')"; done | tee -a "$S/watchdog.txt"
echo "end $1 rc=$rc $(date +%H:%M)"
exit $rc
