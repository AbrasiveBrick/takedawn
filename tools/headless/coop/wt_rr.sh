#!/usr/bin/env bash
# wt_rr.sh: one copy offline (a copy of the save, every event open in memory)
# plays World Tour's first Road Rage (USA, Mountain Parkway, its 2nd row) with
# the autopilot and TAKEDAWN_RR_PROBE=1 (autopilot.c).
set -u
source "$(dirname "$0")/common.sh"
fresh_root R
GAME_DIR=$S/rootR CAPTURE=1 scene_start $S/runR RECOMP_SAVE_DIR=$S/rootR RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 BO3_UNLOCK_ALL=1 \
    RECOMP_DEBUG=autopilot=1 TAKEDAWN_RR_PROBE=${RR_PROBE:-1} "$@"
to_main_menu
wait_flips 60
press a:400 200; press a:400 200
for k in 1 2 3; do press right:200 60; done
press a:400 150
press up:200 40; press up:200 40
burst event 10 2; wait_flip "$BURST_F0"; wait_flips 30; collect_bursts
press a:400 200                       # the event
burst sel 30 4; wait_flip "$BURST_F0"; wait_flips 150; collect_bursts
t=$(date +%s)
until grep -aq 'AUTOPILOT\] engaged' "$D/log.txt"; do alive; [ $(( $(date +%s) - t )) -gt 400 ] && die "no race"; press a:400 120; done
burst race 600 6
wait_count '\[AUTOPILOT\] result' 1 || true
wait_flips 120; collect_bursts
STOP_AT_END=1 scene_end "rr done"
