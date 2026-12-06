#!/usr/bin/env bash
# wt_event.sh <save root> [downs]: one copy offline on that save root (no copy
# made) into World Tour: the region page, the first location's event list,
# DOWNS presses down the list, the event (A), the car (A), the race, RACE_SECS
# of it. Frames of the list in $S/runE/burst-*. Extra switches in WT_ENV.
set -u
source "$(dirname "$0")/common.sh"
R=$1; downs=${2:-0}
GAME_DIR=$R CAPTURE=1 scene_start $S/runE RECOMP_SAVE_DIR=$R RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 ${WT_ENV:-}
to_main_menu
wait_flips 60
press a:400 200; burst wt_region 30 2; wait_flip "$BURST_F0"; wait_flips 100; collect_bursts
press a:400 200; burst wt_list 20 2; wait_flip "$BURST_F0"; wait_flips 60; collect_bursts
for i in $(seq 1 "$downs"); do press down:200 40; done
burst wt_pick 10 2; wait_flip "$BURST_F0"; wait_flips 30; collect_bursts
press a:400 300                             # the event
burst wt_car 30 2; wait_flip "$BURST_F0"; wait_flips 60; collect_bursts
wait_flips 150
press a:400 150                             # the car (again if the page was not ready)
grep -aq 'cars step' "$D/log.txt" || press a:400 150
grep -aq 'cars step' "$D/log.txt" || press a:400 0
wait_game 'cars step' 600
note "racing"
burst race 120 8
t=$(date +%s); while [ $(( $(date +%s) - t )) -lt "${RACE_SECS:-240}" ]; do alive; sleep 2; done
collect_bursts
STOP_AT_END=1 scene_end "wt event done"
