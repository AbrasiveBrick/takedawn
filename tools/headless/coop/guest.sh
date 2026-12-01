#!/usr/bin/env bash
set -u
source "$(dirname "$0")/common.sh"
H=$S/runH
fresh_root G
GAME_DIR=$S/rootG CAPTURE=1 scene_start $S/runG RECOMP_SAVE_DIR=$S/rootG RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    TAKEDAWN_ONLINE=lan TAKEDAWN_PORT_OFFSET=30880 TAKEDAWN_NET_ID=10.77.7.2 TAKEDAWN_NET_FORCE_PUBLIC=1 \
    TAKEDAWN_GAMERTAG=GuestS TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 ${S1_ENV:-} "$@"
t=$(date +%s)
until [ -f "$H/hostready" ]; do alive; sleep 1; [ $(( $(date +%s) - t )) -gt 900 ] && die "host not ready"; done
to_online_page
# CREATE GAME games are public (TKPUBLIC): QUICK PLAY finds the host's game,
# no code typing (td5_codekeys.py stalled on a loaded machine)
press a:300 0
wait_game 'QUICKPLAY\] flow state [0-9A-F]+ -> 590' 150
wait_flips 90
press a:400 0                               # this car
wait_game '\[NET\] lobby line' 60
wait_flips 150
: > "$D/guestready"
echo start:400 >> "$H/cmds.txt"; note "host START"
wait_game 'cars step' 400
note "racing"
hb() { echo "burst $1 $2 $3" >> "$H/cmds.txt"; }
burst race 120 12; hb race 120 12
# S1 only needs the car count: RACE_SECS of racing, then stop (a full online
# race ran past 15 min headless). RACE_SECS=0: wait for the autopilot's result.
if [ "${RACE_SECS:-90}" = 0 ]; then wait_count '\[AUTOPILOT\] result' 1 || true; note "result"
  # AFTER_RESULT=1: A on both copies every 15 s (results, Continue To Lobby,
  # the points) until both have saved after the race, at most 5 min
  if [ "${AFTER_RESULT:-0}" = 1 ]; then
    t=$(date +%s)
    until grep -aqE 'the save before|back to the lobby' "$D/log.txt" && grep -aqE 'the save before|back to the lobby' "$H/log.txt"; do
      alive; [ $(( $(date +%s) - t )) -gt 300 ] && { note "no save on both after 300 s"; break; }
      press a:400 0; echo a:400 >> "$H/cmds.txt"; sleep 15
    done
    note "after result: $(grep -ac '\[SAVE\] the save before' "$D/log.txt") / $(grep -ac '\[SAVE\] the save before' "$H/log.txt") saves"
    wait_flips 200
  fi
else t=$(date +%s); while [ $(( $(date +%s) - t )) -lt "${RACE_SECS:-90}" ]; do alive; sleep 2; done; note "raced ${RACE_SECS:-90} s"; fi
wait_flips 200; collect_bursts
: > "$H/stop"
STOP_AT_END=1 scene_end "guest done"
