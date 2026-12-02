#!/usr/bin/env bash
set -u
source "$(dirname "$0")/common.sh"
G_ENV="TAKEDAWN_JOIN_CODE=${COOP_CODE:-TKCWA}"
H=$S/runH
fresh_root G
GAME_DIR=$S/rootG CAPTURE=1 scene_start $S/runG RECOMP_SAVE_DIR=$S/rootG RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    $NET_ENV TAKEDAWN_PORT_OFFSET=30880 TAKEDAWN_NET_ID=10.77.7.2 TAKEDAWN_NET_FORCE_PUBLIC=1 \
    TAKEDAWN_GAMERTAG=GuestS TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 $G_ENV ${S1_ENV:-} "$@"
t=$(date +%s)
until [ -f "$H/hostready" ]; do alive; sleep 1; [ $(( $(date +%s) - t )) -gt 900 ] && die "host not ready"; done
to_online_page
# JOIN WITH CODE with the code already typed (TAKEDAWN_JOIN_CODE): A joins
press down:200 20; press down:200 20; press a:300 0
wait_game 'the code entry is up' 60
burst code 10 2; wait_flip "$BURST_F0"; wait_flips 30; collect_bursts
press a:300 0
wait_game 'QUICKPLAY\] flow state [0-9A-F]+ -> 590' 150
wait_flips 90
press a:400 0                               # this car
wait_game '\[NET\] lobby line' 60
burst lobby 30 3; wait_flip "$BURST_F0"; wait_flips 100; collect_bursts
: > "$D/guestready"
hb() { echo "burst $1 $2 $3" >> "$H/cmds.txt"; }
# the host's picker box: frames of the host while it is up
t=$(date +%s)
until grep -aq 'VOTE\] popup open' "$H/log.txt"; do alive; [ $(( $(date +%s) - t )) -gt 300 ] && break; sleep 1; done
hb picker 10 8
# the co-op host starts by itself once the event is picked (the vote, then
# the start, as a QUICK PLAY host); no START from here (one in the race pauses it)
wait_game 'cars step' 600
note "racing"
burst race 120 12; hb race 120 12
# S1 only needs the car count: RACE_SECS of racing, then stop (a full online
# race ran past 15 min headless). RACE_SECS=0: wait for the autopilot's result.
if [ "${RACE_SECS:-90}" = 0 ]; then wait_count '\[AUTOPILOT\] result' 1 || true; note "result"
  burst results 60 5
  # AFTER_RESULT=1: A on both copies every 15 s (results, Continue To Lobby,
  # the points) until both have saved after the race, at most 5 min
  if [ "${AFTER_RESULT:-0}" = 1 ]; then
    # co-op: until both copies have written the team medal and saved after
    # it (the host may finish much later), A on both every 15 s for the
    # results' Continue, at most AFTER_WAIT s
    t=$(date +%s)
    done_one() { awk '/\[COOP\] event [0-9]+: /{m=1} m && /Profile 1: replaced/{s=1} END{exit !(m&&s)}' "$1"; }
    until done_one "$D/log.txt" && done_one "$H/log.txt"; do
      alive; [ $(( $(date +%s) - t )) -gt "${AFTER_WAIT:-1500}" ] && { note "not both written and saved after ${AFTER_WAIT:-1500} s"; break; }
      press a:400 0; grep -aq "AUTOPILOT\] result" "$H/log.txt" && echo a:400 >> "$H/cmds.txt"; sleep 15
    done
    t=$(date +%s)
    until grep -aq 'back to the lobby' "$D/log.txt" && grep -aq 'back to the lobby' "$H/log.txt"; do
      alive; [ $(( $(date +%s) - t )) -gt 300 ] && break; sleep 2; done
    wait_flips 300
    burst lobby2 30 3; hb lobby2 30 3
    note "after result: guest $(grep -a '\[COOP\] event' "$D/log.txt" | tail -1), host $(grep -a '\[COOP\] event' "$H/log.txt" | tail -1)"
    wait_flips 200
  fi
else t=$(date +%s); while [ $(( $(date +%s) - t )) -lt "${RACE_SECS:-90}" ]; do alive; sleep 2; done; note "raced ${RACE_SECS:-90} s"; fi
wait_flips 200; collect_bursts
: > "$H/stop"
STOP_AT_END=1 scene_end "guest done"
