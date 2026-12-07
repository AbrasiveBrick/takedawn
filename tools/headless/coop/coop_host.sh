#!/usr/bin/env bash
# host.sh: CREATE GAME (coded), mode presses from MODE_KEYS, car, lobby, then cmds.txt
set -u
source "$(dirname "$0")/common.sh"
H_ENV="TAKEDAWN_COOP_CODE=${COOP_CODE:-TKCWA}"
fresh_GA=1; fresh_root H
GAME_DIR=$S/rootH CAPTURE=1 scene_start $S/runH RECOMP_SAVE_DIR=$S/rootH RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    $NET_ENV TAKEDAWN_PORT_OFFSET=30870 TAKEDAWN_NET_ID=10.77.7.1 TAKEDAWN_NET_FORCE_PUBLIC=1 \
    TAKEDAWN_GAMERTAG=HostS TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 $H_ENV ${S1_ENV:-} ${HOST_ENV:-} "$@"
to_online_page
for k in 1 2 3 4; do press down:200 20; done   # WORLD TOUR CO-OP, the 5th line
burst online 10 2; wait_flip "$BURST_F0"; wait_flips 30; collect_bursts
press a:100 0
wait_game 'WORLD TOUR CO-OP chosen' 60
wait_game 'mode page skipped: World Tour co-op' 120
wait_game '\[NET\] game created' 120
wait_flips 240
grep -a 'WORLD TOUR CO-OP chosen' "$D/log.txt" | tail -n 1 | sed 's/.*code \([A-Z0-9]*\).*/\1/' > "$D/code"
note "code $(cat $D/code)"
press a:400 0                               # this car
wait_game '\[NET\] lobby line' 60
burst lobby 30 3; wait_flip "$BURST_F0"; wait_flips 100; collect_bursts
wait_flips 120
: > "$D/hostready"
: > "$D/cmds.txt"; n=0
while [ ! -f "$D/stop" ]; do
    if [ -n "${HOST_EXIT_OK:-}" ] && ! kill -0 "$(cat "$D/pid")" 2>/dev/null; then
        # HOST_EXIT_OK=1 (TAKEDAWN_COOP_TEST_HOSTQUIT=<s>k): the host program
        # ends on purpose; the guest goes on alone until the run stops
        note "the host program ended (on purpose: HOST_EXIT_OK)"
        while [ ! -f "$D/stop" ]; do sleep 1; done
        exit 0
    fi
    [ -n "${HOST_EXIT_OK:-}" ] || alive
    m=$(wc -l < "$D/cmds.txt")
    while [ "$n" -lt "$m" ]; do
        n=$((n + 1)); c=$(sed -n "${n}p" "$D/cmds.txt")
        case "$c" in
        burst\ *) set -- $c; burst "$2" "$3" "$4" ;;
        *) echo "$c" >> "$D/pad.txt"; PADN=$(( PADN + 1 )); note "press $c" ;;
        esac
    done
    collect_bursts
    sleep 0.5
done
collect_bursts
STOP_AT_END=1 scene_end "host done"
