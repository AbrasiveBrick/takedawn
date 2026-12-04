# Two-copy online runs (World Tour co-op, spike S1)

Linux, PAL disc. Two headless copies on one machine, LAN, each on a COPY of
the save in `~/.local/share/takedawn pal` (never the real one).

    S1_ENV=TAKEDAWN_S1_AI=4 RACE_SECS=120 tools/headless/coop/run_pair.sh <name> [right]

- `host.sh` makes a CREATE GAME (MODE_KEYS="right": Road Rage), takes a car,
  waits in the lobby and runs presses from `runH/cmds.txt`.
- `guest.sh` joins with **QUICK PLAY**: CREATE GAME games are public, so Quick
  Play finds the host's. Typing the code (td5_codekeys.py) stalls on a loaded
  machine. It starts the host, races RACE_SECS (0: to the autopilot's result).
- `run_pair.sh` is the watchdog: HARD (1800 s) and STALL (300 s without a new
  menu/net/race line) kill both copies and write `watchdog.txt` with where
  each copy stopped, then the cars per `cars step` line of each copy.
- `RECOMP_DEBUG=onlinebot` (td7_bot.sh) does not read PAL screens: it presses
  A on the main menu and starts a solo World Tour race. Not usable on PAL.

## S1 result (2026-12-01)

| run | cars |
|---|---|
| solo World Tour race | 6 (player + 5 AI) |
| online Single Race, 2 copies | 2 (the players) |
| online Road Rage, 2 copies | 2 (the players) |
| online Single Race, TAKEDAWN_S1_AI=4 | 6: the AI drive, the HUD shows POS n/6 and rival markers |

sub_001AAFB0 (PAL; called from sub_00017570 with the setup descriptor in esi:
+0xA8 players, +0xAC AI, +0xB0 network cars, +0x10/+0x20/+0x48 their car
keys, +0x78/+0x80/+0x94 their colours) lists only the local car and the
network cars when there are network cars. The spike (online.c
bo3_s1_racers, wrapped in recomp_manual_pal.c; needs regen.sh) sets the
descriptor's AI count and keys and appends AI cars from world + 0x130790.

The AI cars are not networked: each copy simulates its own. Same start
(within 0.4 units), then apart by 15-35 units after ~15 s and 100-140 units
after ~40 s. Each player races their own copy of the rivals.

## S2: the World Tour event table (Data/PrgData.bin, PAL)

83 records of 0x40 bytes in 8 groups (header at 0x28: offset, count, region
key, flag; groups at 0xd8 x8, 0x418 x10, 0x818 x11, 0xc78 x14, 0x11f8 x14,
0x1798 x16, 0x1e58 x5, 0x2058 x5). A record:

    +00 id   +04 id2   +08 type   +0C stage list (file offset)   +10 stage count
    +18 region key (8)   +20 1   +28 reward key (8, often 0)   +30 points
    +34 a word (8 / 0x18 / 0x2c)   +38 -1   +3C the ids that open it (bytes)

A stage (0x20 bytes, at +0C, +10 of them): track key (8; the same key the
online create request takes, e.g. EA5D4000:C4BD58C9), a text key (8), the
stage number, **the mode**, a flag (direction?), 0.

| type | stage mode (career) | reading |
|---|---|---|
| 1 | 0 | Race |
| 8 | 0 | Face-Off (a reward key: the car won) |
| 2 | 0 | Grand Prix (2-4 stages) |
| 7 | 3 | **Road Rage** (takedown targets in stagehed.bin) |
| 9 | 4 | timed events (time targets in stagehed.bin) |
| 6 | 1 | not Road Rage (an earlier reading of this table was wrong) |

Medal targets: Data/stagehed.bin, records of 0x3E0 bytes from 0x278, the
stage's text key (the stage's words 2-3) at +0x398, then three floats at
+0x3A0: gold, silver, bronze (Road Rage takedowns, e.g. 5 / 3 / 1 up to
24 / 16 / 8; timed events seconds, gold the smallest). The title's end of a
career Road Rage (PAL sub_00024510) compares the count with them.

Crash events are not in this table (the junction list is elsewhere). The
type names are a reading of the counts and modes: still to confirm on the
World Tour event list. Co-op filter: type 1 (mode 0) and type 6 (mode 1),
one stage. No medal limits here.

## Synced rivals: parked (2026-12-01), notes for later

Tanguy wants one real shared race eventually; local rivals ship first.

Design: the AI become host-owned network players. The host runs the real
AI; on the guest the AI slots use the title's network car objects (class
vtable 0x3B1470 PAL, 0x1AB0 bytes each, pool at world + 0x13BDC0: 5 slots,
1 used by the other human; sub_001AAFB0 fills them from the network
players 0x572C98 / count 0x572CB8), fed with the host's AI states so they
interpolate, collide and crash like the other player's car.

Found so far:
- The network car's reset (vtable slot 0, sub_0018C5C0) sets two matrices
  at +0x19C0 and +0x1A50, flags at +0x1A20..+0x1A26, +0x1A90 = 0,
  +0x1AA0 = 1: likely the received pose and the prediction. Its update is
  slot 1 -> sub_0018DA90.
- Every title send goes through sub_001B65A0 (a sendto wrapper, the call at
  0x1B65EA): during a race about 3 sends a second, 48 bytes, from heap
  buffers (0x59EDB8 most often). The car-state builder is above it.
- The side channel (xnet_hle_vote_send) is 24 bytes a packet, 40 a second a
  sender, 32 queued: 4 cars at the title's rate fit in 2 packets each. The
  toolkit (xboxrecomp) has no fork to push to, so stay inside that channel.
- TAKEDAWN_S1_NETDUMP=1 (online.c s1_netdump) counts which words of the
  other player's network car change over 1200 flips: it needs a race longer
  than RACE_SECS=60 to print (a loaded machine runs ~10 flips/s).

Next when this resumes: the receive path that writes +0x19C0 / +0x1A50 (a
watch on those words, then its caller), the 48-byte record's layout, then
the guest feeding 4 network cars from host AI states.

## S3: where a career medal is written (PAL)

- The results code (sub_00062170, at 0x622D8) turns the place into a medal:
  1st -> 3 (gold), 2nd -> 2, 3rd -> 1, else 0; -1 = never played. Profile
  pointer [0x44D2DC] (NTSC 0x44CFBC).
- sub_0001E0E0 (esi profile, ebx medal) looks the current event up by its
  key ([0x463F28] + 0x34, then +8 / +0xC) in the race table (sub_00158170)
  or the crash table (sub_001579C0) and, only when better than the stored
  one, makes it pending: +0x380 the event, +0x384 the medal, +0x385 1 race /
  0 crash. The race table is profile +0x386 (73 events: the ids of
  PrgData.bin), the crash table +0x3CF.
- sub_0001BF80 (eax profile; stay.c's st_points_end calls it after an online
  race) stores the pending medal through sub_0001BD00 and keeps the old one
  at +0x498 / +0x499.

## S4: a medal written after an online race is saved (2026-12-01)

TAKEDAWN_S4_MEDAL=0:2 (online.c bo3_s4_evaluate, wrapping sub_0001BF80):
two copies, a 1-lap online Single Race with 4 local AI (places 4/6 and 6/6),
the medal made pending at the first evaluation after the finish. Both
copies: "S4 medal: event 0 had -1, asked 2, now 2", then the online
autosave ("Profile 1: replaced") and back to the lobby (stay together).
Booting the host's save again offline (peek.sh): "S4 peek: event 0 medal 2".
The region page counts golds only (0/55 still, a silver).

## Road Rage with the career's rules: paused (2026-12-04)

Tanguy wants co-op Road Rage to play like the career's (a 3:00 clock,
takedowns against the event's targets), not the online team chase (online
mode 1). Paused for the synced-rivals work.

- Spike (branch claude/coop-rr-spike, TAKEDAWN_COOP_RRMODE=1): a career Road
  Rage is set up by PAL sub_0005F250: mode object pointer 0x4D4AA8 =
  0x4D4F48 (game 0x4A74C0 + 0x2DA88, vtable 0x3A9A98, mode index 3) and 3 AI
  rivals (0x4D499C). Putting 0x4D4F48 in an online race's stage (+0x1B8)
  gives the career HUD (TAKEDOWNS), but the guest showed "connection with the
  other players interrupted" and the other player's car stayed at the start:
  the online race's own mode object (vtable 0x3A9F50) is what keeps the copies
  linked. Not usable as is.
- Plan B (this branch, claude/coop-roadrage-rules, built, not tested): the
  online Single Race (mode 0) with the rules in coopwt.c (cw_rr_tick): the
  clock from the GO (car +0x10DC race time, 180 s; TAKEDAWN_COOP_RR_SECS for
  tests), the title's takedown count (car +0x113C), the time and takedowns
  over the game (xnet_hle_message, the overlay's banner), the race ended at
  0:00 by the car's event phase 3, 3 rivals, the medal from the takedowns
  against stagehed.bin's targets. Untested: whether phase 3 ends the race
  cleanly for both copies, and whether the online race counts takedowns.

**Superseded (2026-12-04):** Tanguy chose to build co-op on the career's own
race (event setup, mode object, HUD, results) with the online network duties
kept alongside. Plan B above (our own clock on the online race) will not be
continued; co-op Road Rage returns in phase 1 of the synced-rivals plan
(https://claude.ai/artifact/FLbU2bhkMUXo4RxDtcWiSf).
