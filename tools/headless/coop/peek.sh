#!/usr/bin/env bash
# peek.sh <save root> <event>[,<event>..]: boot one copy offline on that save
# root (no copy made) to World Tour's region page; TAKEDAWN_COOP_PEEK logs the
# stored medal of each event when the profile is in ("[SR7] peek: event E medal M").
set -u
source "$(dirname "$0")/common.sh"
R=$1; ev=$2
GAME_DIR=$R CAPTURE=1 scene_start $S/runP RECOMP_SAVE_DIR=$R RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 TAKEDAWN_COOP_PEEK=$ev
to_main_menu
wait_flips 60
press a:400 200
burst wt 30 2; wait_flip "$BURST_F0"; wait_flips 80; collect_bursts
STOP_AT_END=1 scene_end "peek done"
