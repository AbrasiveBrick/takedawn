#!/usr/bin/env bash
# host.sh: CREATE GAME (coded), mode presses from MODE_KEYS, car, lobby, then cmds.txt
set -u
source "$(dirname "$0")/common.sh"
fresh_GA=1; fresh_root H
GAME_DIR=$S/rootH CAPTURE=1 scene_start $S/runH RECOMP_SAVE_DIR=$S/rootH RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    TAKEDAWN_ONLINE=lan TAKEDAWN_PORT_OFFSET=30870 TAKEDAWN_NET_ID=10.77.7.1 TAKEDAWN_NET_FORCE_PUBLIC=1 \
    TAKEDAWN_GAMERTAG=HostS TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 ${S1_ENV:-} "$@"
to_online_page
press down:200 20
press a:100 0
wait_game 'name page skipped' 120
wait_flips 120
burst modepage 30 6; wait_flip "$BURST_F0"; wait_flips 200; collect_bursts
for k in ${MODE_KEYS:-}; do press $k:200 30; done
burst modepage2 30 4; wait_flip "$BURST_F0"; wait_flips 140; collect_bursts
press a:300 0                               # Continue
wait_game '\[NET\] game created' 60
wait_flips 240
grep -a 'CREATE GAME chosen' "$D/log.txt" | tail -n 1 | sed 's/.*code \([A-Z0-9]*\).*/\1/' > "$D/code"
note "code $(cat $D/code)"
press a:400 0                               # this car
wait_game '\[NET\] lobby line' 60
wait_flips 120
: > "$D/hostready"
: > "$D/cmds.txt"; n=0
while [ ! -f "$D/stop" ]; do
    alive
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
