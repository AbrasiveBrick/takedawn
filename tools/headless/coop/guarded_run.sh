#!/usr/bin/env bash
# guarded_run.sh <name> [S1_ENV switches..]: run_pair.sh with the test rules
# around it: a status line at the start and the end, and an abort (both copies
# killed) as soon as either copy's log names a lobby other than 127.0.0.1 or
# the public server. MODE_KEYS, HOST_SH, GUEST_SH, HARD, STALL, EVENTS,
# RACE_SECS, AFTER_RESULT pass through. The end line: each copy's cars (how
# far each car moved), link-loss lines, and the video paths.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(cd "$HERE/../../.." && pwd)"
NAME=$1; shift
export S1_ENV="$*" RACE_SECS=${RACE_SECS:-200}
S=$W/build/coop-runs/$NAME; mkdir -p "$W/build/coop-runs"
echo "RUN START $NAME switches='$S1_ENV' RACE_SECS=$RACE_SECS EVENTS=${EVENTS:-1} $(date '+%F %T')"
setsid "$HERE/run_pair.sh" "$NAME" "${MODE_KEYS:-}" > "$W/build/coop-runs/$NAME.pair.out" 2>&1 & RP=$!
abort=""
while kill -0 $RP 2>/dev/null; do
    sleep 5
    bad=$(grep -ahE "79\.172\.222\.137|vps4954" "$S"/run?/log.txt 2>/dev/null | head -1)
    [ -z "$bad" ] && bad=$(grep -ahoE "lobby [0-9]+\.[0-9]+\.[0-9]+\.[0-9]+" "$S"/run?/log.txt 2>/dev/null | grep -v "127\.0\.0\.1" | head -1)
    if [ -n "$bad" ]; then
        abort="$bad"; echo "ABORT: a lobby other than 127.0.0.1: $bad"
        kill -TERM -- -$RP 2>/dev/null; sleep 5; kill -9 -- -$RP 2>/dev/null; pkill -f "$S/root"; break
    fi
done
wait $RP 2>/dev/null; rc=$?
tail -n 12 "$W/build/coop-runs/$NAME.pair.out"
python3 "$HERE/cars.py" "$S" || true
# the host leaving: on the guest, a mid-race leave only while its human races
# (never after its own finish), and stay-together dropped only then
G="$S/runG/log.txt"
if [ -f "$G" ]; then
    mid=$(grep -a '^\[XNET\] \[RESULT\] guest: the host left mid-race' "$G" | wc -l)
    aft=$(grep -a '^\[XNET\] \[RESULT\] guest: the host left after our finish' "$G" | wc -l)
    stay=$(grep -a '^\[STAY\] the host left mid-race' "$G" | wc -l)
    bad=$(awk '/^\[XNET\] \[RESULT\] guest: finished/{f=1} /^\[XNET\] \[RESULT\] guest: one result/{f=0} f&&/^\[XNET\] \[RESULT\] guest: the host left mid-race/{n++} END{print n+0}' "$G")
    echo "host left (guest): mid-race $mid, after our finish $aft, stay dropped $stay; mid-race after our own finish $bad$([ "$bad" -gt 0 ] && echo ' <- WRONG')"
fi
echo "RUN END $NAME rc=$rc abort='${abort}' $(date '+%F %T') videos: $HOME/Videos/takedawn-coop-tests/$NAME-host.mp4 $HOME/Videos/takedawn-coop-tests/$NAME-guest.mp4"
