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
