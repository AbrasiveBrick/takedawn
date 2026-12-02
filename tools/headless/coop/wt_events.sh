#!/usr/bin/env bash
# wt_events.sh: one copy offline (a copy of the save, every event open in
# memory: BO3_UNLOCK_ALL=1, never written) through World Tour's first region:
# each location's event list, a frame per event row. Frames: $S/runE/burst-*.
set -u
source "$(dirname "$0")/common.sh"
fresh_root E
GAME_DIR=$S/rootE CAPTURE=1 scene_start $S/runE RECOMP_SAVE_DIR=$S/rootE RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 BO3_UNLOCK_ALL=1 "$@"
to_main_menu
wait_flips 60
press a:400 200                      # World Tour: the region page
press a:400 200                      # USA: the location page
for l in ${LOCS:-0 1 2 3 4 5}; do
  for ((k = 0; k < l; k++)); do press right:200 60; done
  press a:400 150                    # the location's event list
  burst l${l}_top 10 1; wait_flip "$BURST_F0"; wait_flips 20; collect_bursts
  for e in 1 2 3 4 5 6 7; do press down:200 40; burst l${l}_e$e 10 1; wait_flip "$BURST_F0"; wait_flips 20; collect_bursts; done
  press b:300 120
  for ((k = 0; k < l; k++)); do press left:200 60; done
done
STOP_AT_END=1 scene_end "wt events done"
