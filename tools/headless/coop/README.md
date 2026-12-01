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

| type | records | stages | stage mode | reading |
|---|---|---|---|---|
| 1 | 18 | 1 | 0 | Race (event 0, Silver Lake's first, is "NOUVELLE COURSE") |
| 6 | 7 | 1 | 1 | Road Rage |
| 8 | 15 | 1 | 0 | Face-Off (a reward key: the car won) |
| 2 | 9 | 2-4 | 0 | Grand Prix |
| 7 | 17 | 1 | 3 | Burning Lap |
| 9 | 18 | 1 | 4 | Eliminator / specials (16 of them in the 6th group) |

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
