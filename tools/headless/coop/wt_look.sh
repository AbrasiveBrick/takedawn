#!/usr/bin/env bash
# wt_look.sh: one copy (offline, a copy of the save) into World Tour: frames of
# the region page, the first location's event list, each event as the cursor
# moves (S2: event kinds by name). Frames in $S/runW/burst-*.
set -u
source "$(dirname "$0")/common.sh"
fresh_root W
GAME_DIR=$S/rootW CAPTURE=1 scene_start $S/runW RECOMP_SAVE_DIR=$S/rootW RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 "$@"
to_main_menu
wait_flips 60
press a:400 200; burst wt_region 30 3; wait_flip "$BURST_F0"; wait_flips 100; collect_bursts
for r in 0 1 2 3 4 5; do
  press a:400 200; burst wt_loc$r 20 2; wait_flip "$BURST_F0"; wait_flips 60; collect_bursts
  for e in 0 1 2 3 4 5; do press up:200 40; burst wt_l${r}e$e 10 1; wait_flip "$BURST_F0"; wait_flips 20; collect_bursts; done
  press b:300 120; press right:200 60
done
STOP_AT_END=1 scene_end "wt look done"
