#!/usr/bin/env bash
# peek.sh <save root> <event>: boot one copy offline on that save root (no
# copy made) to World Tour's region page; the S4 build logs the stored medal of
# <event> at each profile evaluation ("S4 peek").
set -u
source "$(dirname "$0")/common.sh"
R=$1; ev=$2
GAME_DIR=$R CAPTURE=1 scene_start $S/runP RECOMP_SAVE_DIR=$R RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 TAKEDAWN_S4_PEEK=$ev
to_main_menu
wait_flips 60
press a:400 200
burst wt 30 2; wait_flip "$BURST_F0"; wait_flips 80; collect_bursts
STOP_AT_END=1 scene_end "peek done"
