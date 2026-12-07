#!/usr/bin/env bash
set -u
source "$(dirname "$0")/common.sh"
G_ENV="TAKEDAWN_JOIN_CODE=${COOP_CODE:-TKCWA}"
H=$S/runH
fresh_root G
GAME_DIR=$S/rootG CAPTURE=1 scene_start $S/runG RECOMP_SAVE_DIR=$S/rootG RECOMP_SETTINGS=none TAKEDAWN_QUIT_MENU=1 \
    $NET_ENV TAKEDAWN_PORT_OFFSET=30880 TAKEDAWN_NET_ID=10.77.7.2 TAKEDAWN_NET_FORCE_PUBLIC=1 \
    TAKEDAWN_GAMERTAG=GuestS TAKEDAWN_NET_TRACE=1 RECOMP_DEBUG=autopilot=1 $G_ENV ${S1_ENV:-} ${GUEST_ENV:-} "$@"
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
# the start, as a QUICK PLAY host); no START from here (one in the race pauses it).
# EVENTS=n: n co-op events in a row (stay together brings both back to the
# lobby and the host picks again); the i-th race, result, medal and save.
# each [COOP] line is in log.txt twice (stderr and the [XNET] copy): the [XNET] ones are counted
n_of() { grep -a "$1" "$2" 2>/dev/null | grep -avc '^\[COOP\]' || true; }
for i in $(seq 1 "${EVENTS:-1}"); do
  t=$(date +%s)            # the [COOP] lines are in log.txt only (count() reads events.txt)
  until [ "$(n_of '\[COOP\] racing event' "$D/log.txt")" -ge "$i" ]; do
    alive; [ $(( $(date +%s) - t )) -gt "${SCENE_TIMEOUT:-300}" ] && die "no race $i"; sleep 1; done
  note "racing (event $i of ${EVENTS:-1}): $(grep -a '\[COOP\] racing event' "$D/log.txt" | tail -1 | sed 's/.*racing //')"
  burst race$i 120 12; hb race$i 120 12
  # S1 only needs the car count: RACE_SECS of racing, then stop (a full online
  # race ran past 15 min headless). RACE_SECS=0: wait for the autopilot's result.
  if [ "${RACE_SECS:-90}" = 0 ]; then
    # the autopilot's result, or the host left mid-race (no result comes: the
    # race ends the title's way and the results pages wait for A)
    t=$(date +%s)
    until [ "$(count '\[AUTOPILOT\] result')" -ge "$i" ] || [ "$(n_of '\[STAY\] the host left mid-race' "$D/log.txt")" -ge 1 ]; do
      alive; [ $(( $(date +%s) - t )) -gt "$SCENE_TIMEOUT" ] && { note "no result $i"; break; }; sleep 0.25; done
    note "result $i"
    burst results$i 60 5
    if [ "${AFTER_RESULT:-0}" = 1 ]; then
      # co-op: until both copies have written the team medal and saved after
      # it (the host may finish much later), A on both every 15 s for the
      # results' Continue, at most AFTER_WAIT s
      t=$(date +%s)
      done_one() { [ "$(n_of 'Profile 1: replaced' "$1")" -ge "$i" ] && [ "$(n_of '\[COOP\] medals:' "$1")" -ge "$i" ]; }
      until done_one "$D/log.txt" && done_one "$H/log.txt"; do
        alive; [ $(( $(date +%s) - t )) -gt "${AFTER_WAIT:-1500}" ] && { note "event $i: not both written and saved after ${AFTER_WAIT:-1500} s"; break; }
        # A only on a copy that has its result and is not back in the lobby yet
        # (an A in the lobby opens the player menu and the host's picker waits)
        [ "$(n_of 'back to the lobby' "$D/log.txt")" -lt "$i" ] && press a:400 0
        [ "$(n_of 'AUTOPILOT\] result' "$H/log.txt")" -ge "$i" ] && [ "$(n_of 'back to the lobby' "$H/log.txt")" -lt "$i" ] && echo a:400 >> "$H/cmds.txt"
        sleep 15
      done
      t=$(date +%s)
      until [ "$(n_of 'back to the lobby' "$D/log.txt")" -ge "$i" ] && [ "$(n_of 'back to the lobby' "$H/log.txt")" -ge "$i" ]; do
        alive; [ $(( $(date +%s) - t )) -gt 300 ] && break; sleep 2; done
      wait_flips 300
      burst lobby2_$i 30 3; hb lobby2_$i 30 3
      note "after result $i: guest $(grep -a '\[COOP\] event [0-9]*: medal' "$D/log.txt" | tail -1), host $(grep -a '\[COOP\] event [0-9]*: medal' "$H/log.txt" | tail -1)"
      wait_flips 200
    fi
  else t=$(date +%s); while [ $(( $(date +%s) - t )) -lt "${RACE_SECS:-90}" ]; do alive; sleep 2; done; note "raced ${RACE_SECS:-90} s"; fi
done
wait_flips 200; collect_bursts
: > "$H/stop"
STOP_AT_END=1 scene_end "guest done"
