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

## SR7: the career's mode object online (2026-12-04)

Question: what does the online race's mode object do that keeps two copies
linked, and can a career race (its own mode object, HUD, rules) run online
with those duties kept? **Answer: yes, for both Race and Road Rage**, with the
duties below forwarded to the online object. Switch: `TAKEDAWN_COOP_SR7`
(src/game/coopsr7.c; PAL, off by default, not in release builds).

    S1_ENV=TAKEDAWN_COOP_SR7=log  RACE_SECS=200 tools/headless/coop/run_pair.sh sr7log
    S1_ENV=TAKEDAWN_COOP_SR7=race RACE_SECS=200 tools/headless/coop/run_pair.sh sr7race
    S1_ENV=TAKEDAWN_COOP_SR7=rr   RACE_SECS=200 tools/headless/coop/run_pair.sh sr7rr

How it watches and probes: at the racers' setup (bo3_coop_racers, inside
sub_00017570) the object at stage + 0x1B8 gets a vtable of our own (65
entries at 0xFE7F4000.., resolved by recomp_lookup_manual). Each entry calls
the original method(s) with the same stack arguments and logs every
(slot, caller) once with its result, and counts per 2 s. `log` keeps the
online object (pure watch); `race` / `rr` put the career object (Race
0x4D4E60 vt 0x3AA450, Road Rage 0x4D4F48 vt 0x3A9A98) at stage + 0x1B8 and
keep the online object (0x4D5234 vt 0x3A9F50) beside it, per slot policy
(`TAKEDAWN_COOP_SR7_POL`, `TAKEDAWN_COOP_SR7_NET`, see coopsr7.h). No regen
needed (no new wrapper of a title function).

### The online object, method by method (PAL; vtable diff + log run)

The three vtables share the base class: 65 slots, same stack arguments.
Online-only behaviour, and what the log run saw it do during a race:

| slot | online | career Race / RR | called from, in an online race |
|---|---|---|---|
| +0x04 init | 0x29A20: state +0x60 = 1, 0x4D56B0 = 2, clears +0x44/+0x5C/+0x5D | 0x271C0 / 0x25450 | 0x17841, once, at setup |
| +0x08 update | 0x29A70: every frame `sub_000FD1E0(0x572C90, 0)` (the session tick: peers, sync clock, the callbacks below), then the state machine at +0x60: 1 load sync (0x2A1B0), 2 → 3 host / 4 guest, 3 host sends the start time to each peer (0x2A2D0: peer +0xBE0.., flag +0xBD0), 4 guest waits for it (0x2A590), 5 waits for the shared clock 0x5A3A28 to reach +0x58 then 0x72620 (the countdown), 6 racing, 7/8 finish (0x2A720, 0x2A870: results 0x62170) | 0x248D0 / 0x25460 (their own flow at +0x40) | 0x1AD51, every frame |
| +0x1C go | 0x29BE0: 0x29D20 (0xFD760, 0x1B4560, 0x1B5DC0), state 6 | 0x25D80 | 0x66D4A once at the start (online); 0x24C4B in the career's update (probe) |
| +0x70 session tick | 0x2A190: `sub_000FD1E0(0x572C90, 1)` | 0x20DE0 (nothing) | 0x16AB9, every loading frame (~245) |
| +0x80 / +0xC4 / +0xC8 | session callbacks (0xFD0C0, 0xFE700, 0xFE680 call them through [0x4D5690] + 0x1B8); +0xC8 = the "go on" byte +0x5D (stay.h) | 0x24FB0 (nothing) | **never during the race**: the results only |
| +0x90 class | 0x156A0: 7 | Race 0x24FA0: 0, RR 0x17860: 3 | 0x173F6 (130k), 0x10D57F, 0x11C60F, 0x194400, 0x14CCFE, ... |
| +0x94 class | 0x24FA0: 0 | 0x156C0: 6 | net/net-car code 0x10155A, 0x10177D, 0x10247E (switch on 0..5: 6 falls out), 0x10D13F.., 0x11C61E.., 0x114D88..; also 0x17405 (stage), 0x19440F, 0x57942 |
| +0x28..+0x40, +0x3C | 3, 4, 1, 0x10, 0, 3, -1 | Race 1, 2, 1, .., 0, 3, 1 / RR 7, 1, 3, .., 1, 0, 2 | HUD/flow queries (0x1AC67, 0x18EB59, 0x18C2AA, 0x195xxx..0x19Axxx) |
| +0x0C, +0x48..+0x64, +0xD8..+0xE4 | rumble at the finish, takedown / crash scoring for the online scores | career scoring | car events, a few times a race |

So the link rests on: (1) init; (2) the update every frame (the session tick
and the start handshake); (3) the session tick +0x70 while loading; (4) the
class queries: the network and network-car code (0x101xxx..0x11Cxxx) asks
+0x90 / +0x94 and does nothing for a career class (+0x94 = 6). The earlier RR
spike lost the link because the career object answered all four (no update of
the online object, no session tick, +0x94 = 6 to the net code).

### Probe: career object at stage + 0x1B8, the online object beside it

Default policy (coopsr7.c default_policy): init, update, restart, go: both
(career first, career's result); +0x70, +0x80, +0xC8: online only; +0xCC,
+0xD8, +0xDC: both; class queries +0x24..+0x40, +0x90, +0x94: the online
answer for callers in 0xFC000..0x120000 (the net code), the career's for all
others; everything else career only.

| run | mode | link (3:20 of race) | other car on each copy | HUD |
|---|---|---|---|---|
| sr7log | online (watch only) | up, link 3, 15-18 sends / 2 s | moves (path ~3400 / 4000 u) | online |
| sr7race | career Race 0x4D4E60 | up all along, no loss, no "interrupted" | moves on both (path ~4200 / 3200 u) | race HUD (POS n/2, SCORE, TOUR; looks the same as online) |
| sr7rr | career Road Rage 0x4D4F48 | up all along, no loss | moves on both (path ~3900 / 3400 u) | **career Road Rage**: the ROAD RAGE intro, TAKEDOWNS counter, crash cam |

Runs: build/coop-runs/sr7log, sr7race, sr7rr (logs: run?/log.txt, `[SR7]`);
videos ~/Videos/takedawn-coop-tests/sr7{log,race,rr}-{host,guest}.mp4.

Found on the way / still open:
- **The start is not shared.** The career's update calls go (+0x1C, from
  0x24C4B) on its first frame: the online object jumps 1 -> 6 and skips its
  start handshake (states 2-5), there is no countdown, and each copy starts
  when its own load ends (~3 s apart here, 1.7 s for the online race, both
  sampled every 2 s). Next step: hold the career's go until the online object
  has passed state 5 (or run the online countdown, 0x72620, and give the
  career its go then).
- The end is untested: the race was cut at 200 s. The finish, the results
  and the "go on" message (+0xC8, only after the race) still need a run to
  the end; both updates run the finish today (online states 7/8 also call
  the results, 0x62170).
- The net range for the class queries is a reading of the callers, not of
  every one: 0x173F6 / 0x17405 (stage, career answer) and 0x194400 / 0x57942
  (career answer) were fine in these runs.
- The guest's video covers the race only (record.py starts with the driver's
  first burst).

## SR2 (receive path), static reading (2026-12-04)

How the title carries the other player's car (PAL, from the generated code;
a decoder run against the cars step lines is still to do):

- **Send**: the session's peer loop (0xFCCF0) calls 0x102400(P) for each
  peer P: when P+0x5D4 and not P+0x5D5 and [0x5A3A70] != -1, it takes ONE
  car, the local player's, [0x64B69C + 0x30 * [0x73BE9C]] (its matrix at
  car + 0xB0), and builds the record with 0x103CB0 (eax the matrix, [ebp+8]
  the record). The mode's +0x94 == 3 sends nothing. So the title's car
  packet carries one car: the host's AI need the builder called on each AI
  car and our own carriage (SR1 / SR6), or phantom peers (option C).
- **Receive**: 0x100F10 (ecx = P, eax = the sequence) checks the sequence
  against P+0x5E0 (the frame offset) and keeps the record at P+0x938 (byte 0
  bit 0: a new one); 0x101610 (esi = P) applies it to P+0x6F0, the remote
  car's controller: decoder 0x104310 (eax = controller + 0x19C0, the
  matrix; then + 0x1A00, + 0x1A10, + 0x1A20 the flags, a local, the
  sequence). 16-bit sequence with wrap (0x5555 / 0xAAAA); a gap over 4 sets
  [0x4D5688]. Then the mode's +0x94: class 0 (online) puts the speed (int x
  [0x3B19CC]) at controller + 0x16C4; class 6 (career) does nothing (part of
  why SR7's first swap lost the other car).
- **The record** (48 bytes at P+0x938): +0x00 flags (bit 0 full state);
  +0x10..0x12 the orientation in three bytes (0x103330 makes the matrix;
  0x103000 packs it); +0x13 a byte; +0x14 / 0x16 / 0x18 the position, u16
  each over the world's bounds ([0x753070] .. [0x753080], widened by
  [0x40A530]) times [0x384508]; +0x1A .. 0x1E the velocity and +0x20 .. 0x24
  the angular velocity, 8.7 fixed each (low byte x [0x3B1E60] + high & 0x7F,
  the high bit the sign); +0x26 a u16; +0x2C, +0x2D flag bits (boost, brake,
  lights: the controller's +0x14 .. +0x1A bytes, +0x24, +0x28, +0x2C);
  +0x2E, +0x2F bytes.
- 0x1034B0 (from 0x1042B0) and 0x1039C0 (from 0x101850) are a second
  encoder / decoder pair (another message type, to read); 0x101480 (from
  0x101AF0) is a second receive handler with the same decoder.
