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

## SR4 / SR5 (crash, takedown), static reading (2026-12-05)

PAL, read from the generated code and default.xbe; nothing run yet. W (the
world) = 0x60ED10.

### Who is who

| object | address (PAL) | vtable | notes |
|---|---|---|---|
| player cars (2) | 0x6681A0 + i*0x4AD0 | 0x3B1560 | update 0x117BD0 |
| AI cars (5) | 0x671740 + i*0x1580 | 0x3B14D0 | update 0x104DF0 |
| network cars (5) | 0x6782C0 + i*0x1560 | 0x3B1520 | update 0x10F6A0; car+0x1550 = its network racer |
| traffic (64) | 0x67EDA0 + i*0x2430 | 0x3B1548 | +0x242B owner peer (traffic is owned and streamed, 22-byte records) |
| player racers (2) | 0x73A4E0 + i*0x27E0 | 0x3B14F8 | |
| AI racers (5) | 0x73F4A0 + i*0x2470 | 0x3B1494 | |
| network racers (5) | 0x74AAD0 + i*0x1AB0 | 0x3B1470 | = P+0x6F0 of the peer |

Car: +0x13F4 its racer R, +0x204 its matrix, +0x210 crashed (byte), +0x218
crash type, +0x1524 crash state (0..4), +0x211 "touched a car". Racer R:
+0x19BC racer index (table 0x73A4B8, count 0x73A4AC; cars 0x64B69C + 0x30*i),
+0x1920 kind (0 local human, 1 AI, 2 network), +0x18FA crashing, +0x10D0 the
score object S (S+0xC8 = R, S+0xC the race clock). Constructors: 0x1A9C30 /
0x1A9CF0.

### SR4: crash

- **Crash entry: 0x10DFD0(0x64AFF8, car, viewerIdx)**, esi = crash info,
  edi = collision pair (0 none) -> **0x10E050**: returns if car+0x210; calls
  the mode's **+0x48(car, info)** (online 0x29E40 / Race 0x27310 ->
  Score::OnCrash 0x197A50 on the victim's S); then **car vt+8(idx, info)**
  (Crash: 0x11FFC0, player 0x119190: +0x218 type, +0x210 set); then the crash
  camera / effects (manager 0x64AFF8, slot idx*0x3C + 0x110) when the viewer
  owns the car, else event 0x13 to the viewer's HUD 0x4CFE40 + idx*0xC50.
  Per-frame crash cam: 0x10E880 from the racer update 0x18DA90 (skipped for
  kind 2).
- Callers (who decides a crash): car vs world 0x11B250 (from car vt+0x10
  0x11C1B0 / 0x11C7F0; **never for a kind-2 racer**: a network car does not
  crash from its own physics on this copy); crashed car hits a car 0x113CC0
  (secondary / aftertouch crash); car vs car 0x112550; 0x1131D0, 0x1182F0,
  0x17C470 (track triggers), 0x25320 / 0x26150 (modes); and the network:
- **Online, a crash is state, not a message.** The 48-byte record (SR2)
  carries the sender car's +0x210 in rec+0x2C bit 2 and +0x1524 in bits 0-1
  (builder 0x103CB0 from 0x102400's block: E+0x10 = car+0x1524, E+0x14 =
  +0x210, E+0x15 = +0x1528, E+0x16 = +0x1446). Receive 0x101610 copies them
  to the network racer: +0x1A24 crashed, +0x1A28 state, +0x1A25/+0x1A26.
  The network car's update **0x10F6A0** then, on a new record (+0x1A94):
  remote crashed and our copy not -> **0x10E050 on the network car** (the
  title's own crash, info 0, own index), then follows the stream (0x10F430
  while crashed, 0x10F530 driving); remote no longer crashed and ours is ->
  car vt+0xC (reset) and 0x115070(0x64B620, idx) (respawn, mode +0x4C/+0x50).
- Flags broadcast to every peer (P = peer, list at session 0x572C90 +8,
  count +0x28), sent once in the next record: P+0x4D99 "my car was reset"
  (0x117A50 from the player car's vt+0x20 0x11A0C0; receiver: remote car
  vt+0x20(0)); P+0x4D9A (0x17C3F0) -> receiver **crashes its own car**;
  P+0x4D9B (0x17C430) -> receiver gets boost; P+0x4D9C a byte (0x10C8E0).
  0x4D9A/0x4D9B come from track triggers (0x17C470).

So for a host AI shown on the guest as a network car, the crash needs no
message of ours: the host's AI car has the same +0x210 / +0x1524, the record
built from it (SR6) carries them, and the guest's 0x10F6A0 runs the title's
crash and respawn. To check: an AI respawn does not raise 0x4D99 (AI car
vt+0x20 is 0x120B60, not 0x11A0C0); 0x10F6A0 resets on the falling crashed
flag anyway.

### SR5: takedown

The chain, on each copy, for any two racers:

1. **Contact**: car vs car 0x112030 -> 0x112550 -> the mode's **+0x64(type,
   a, b, f)**: 1 rub (both S: 0x197CE0), 3/5 slam (0x197EE0), 4/6 side/shunt
   (0x198020). Car vs world after a contact (car+0x211) 0x11B250 -> +0x64(2,
   attacker, victim) -> **0x1981A0**: victim R+0x16BC = attacker, +0x16C0 =
   time; attacker R+0x16B0 = victim. Online 0x2A080, Race 0x275F0 (RR wraps
   it) do the same calls.
2. **Victim crashes** -> 0x10E050 -> +0x48 -> 0x197A50 -> **0x197730**: for
   each racer i with a recent contact (victim S+0x528[i] > 0.5 s "Minimum
   Collide Time", or the slam aggressor S+0x5EC / R+0x1684) within 25600
   (squared) units, not finished (+0x134C != 3), not crashing: on the
   attacker's S, +0x4D8[victim] = now, +0x4F0[victim] = 0, +0x4F6 = slam;
   an aftertouch crash (info+0xC, local human, car+0x4AC5) sets +0x4F0 = 1.
3. **Credit**: every racer's S each frame (Race 0x248D0 loops all of
   0x73A4B8 -> 0x1938F0) -> **0x197340**: pending entry older than 1.0 s
   ("Race Car Clear Wait Time" 0x3F7730) or +0x4F0 -> **0x199160
   Score::Takedown(esi attacker S, edi victim R)**: returns 0 if victim
   +0x15D6 (already taken down: no double credit); sets +0x15D6, +0x15DC =
   attacker; attacker S+0x68 count +1, +0x500 time, +0x4D4 victim; award /
   banner 0x1997D0; the mode's **+0x5C(victim, attacker)** (online 0x29F40,
   Race 0x274E0: boost level +0x11CC up to 3; Road Rage 0x25F30 -> 0x261C0:
   attacker +0x113C count, **only for victim kind 1 and attacker kind 0**);
   revenge flags +0x5B9 / +0x1689.
4. **Across copies** (only between a local human, kind 0, and a network
   racer, kind 2): per peer, P+0x4D8D[i] "racer i did it to me" and
   P+0x4D93[i] "I did it to racer i", bit 0 takedown (0x1906D0 / 0x190700
   from 0x197340), 1 and 2 slams (0x190630 / 0x190680), 3 (0x1905D0 /
   0x190600), 4 contact (0x190570 / 0x1905A0 from 0x1981A0). The record
   carries ONE event: rec+0x2D = type<<3 | racer index (3 bits) | 0x40 "I
   did it" (0x104600; only for the destination peer's own racer index);
   cleared after the send (0x102B20). Receive 0x104310 -> **0x102B70**:
   type 0 -> 0x199160 (the same Score::Takedown), 1/2 -> 0x197980, 3 ->
   0x1979D0, 4 -> 0x197A20 (last hit by), attacker/victim from the 0x40 bit,
   the index read in the receiver's own 0x73A4B8.

### What this means for host-owned AI

- Crash: carried by the record (above). No CRASH message of ours.
- Guest takes down an AI: on the guest the proxy (kind 2) gets the guest's
  contact locally (car vs car runs for network cars), its crash comes from the
  host's record (0x10F6A0 -> 0x10E050 -> 0x197730), so 0x197340 credits the
  guest on the guest's copy with the title's code (count, boost, banner). The
  host learns it from the title's event: bit 0 of P+0x4D93[aiIdx], which
  0x104600 only encodes in a record sent to a peer whose racer is aiIdx: one
  phantom peer per AI (option C), or our carriage of that event byte to the
  host's 0x102B70.
- AI takes down the guest: the guest's own crash, credited to the proxy on
  the guest (0x199160), event bit 0 in P+0x4D8D[aiIdx] -> host, same route.
- Host vs AI: all on the host, as single-player.
- Road Rage: the guest's takedowns of a proxy do not count (0x25F30 wants
  victim kind 1); the proxies need to answer kind 1 there, or RR's check
  sees the AI's real kind.
- Racer indexes must be the same on both copies (the record carries an index
  into each copy's own 0x73A4B8).

### How to run the spikes (proposal, for the two-copy thread)

SR4, step 1 (today's build, 2 humans): host car into a wall (or
0x10DFD0(0x64AFF8, 0x6681A0, idx) from a test hook at s seconds). Log on the
guest: 0x101610's +0x1A24 / +0x1A28 per record, 0x10F6A0's calls to
0x10E050 and to vt+0xC, and the network car's +0x210; on the host the time of
the crash. Pass: the guest's network car enters the title's crash (0x10E050)
within 200 ms and resets when the host respawns.
SR4, step 2 (after SR6): the same with an AI: TAKEDAWN_COOP_TEST_CRASH=k@s
calls 0x10DFD0 on AI car k on the host; its record (0x103CB0 on the AI car,
SR6) fed through 0x101610 to the proxy. Same log and pass, plus the proxy's
respawn when the AI's +0x210 drops (check the 0x4D99 question above).

SR5, step 1 (2 humans): log 0x1981A0, 0x197730, 0x199160 (attacker, victim,
return), 0x1906D0 / 0x190700 and 0x102B70's type on both copies while one
human rams the other into a wall. Pass: one takedown on each copy (the
victim's +0x15D6 stops a second credit), indexes equal on both sides.
SR5, step 2 (after SR4 step 2): the guest rams AI k into a wall. Pass: the
guest's copy credits it through 0x199160 (count, boost, banner); the host
gets type 0 through 0x102B70 for AI k (phantom peer or our carriage of rec
+0x2D) and its 0x199160 returns 1 once. Then the reverse (AI k takes the
guest down).

## The career base: start, finish, post-race (2026-12-04)

Built on SR7 (coopsr7.c):

- **Start**: career races are rolling starts (the career object's +0xB8 is
  1: the cars are let go moving, no countdown; its update needs that answer
  to reach its racing state). The career's update is held while the online
  object's update alone runs its start handshake (1 load sync, 3 the host
  sends the start time / 4 the guest gets it, 5 the shared clock 0x5A3A28
  reaching the start time at online + 0x58); then the career's update runs
  and its go (+0x1C, from 0x24C4B) moves both on. A second go is dropped.
  sr7sync1: released 135 ms apart (wall clock), the online race 1.7 s.
- **Finish**: racing (online state 6), the online object's update is only
  its session tick, sub_000FD1E0(0x572C90, 0): the career runs the finish,
  its results (0x62170, the medal pending through 0x1E0E0) and its results
  screen (flow 0x210).
- **Post-race**: when flow 0x210 ends (event 5), the stage's mode is the
  online object again instead of the career's post-race menu (flow 0x240,
  single player's Continue / Retry, handler 0x6BAD0, which takes no input
  online). The online object's update sees every local car finished and
  goes as an online race does: its results page (0x178), states 7 and 8, the
  host's go-on word (+0xC8, +0x5D), the load (0x18), the autosave (0x4D8),
  sign-in, stay together. sr7fin4: both copies to the host's lobby, both
  saves written. A flow-state trace (each state object's one-entry vtable
  swapped for a logging one) shows the events.

## Phase 1: World Tour co-op events on the career base (gate passed 2026-12-05)

- A co-op race (coopwt.c's pick on both copies) runs the event's own career
  mode: Race (type 1) 0x4D4E60, Road Rage (type 7) 0x4D4F48; two humans, no
  AI. The game stays an online Single Race (no online Road Rage).
- The event's career context: [0x463F28] = its record in the career tree
  ([0x4D2308]: regions +4 / +8, locations 0x18 bytes with records at +0x10
  / +0x14, records 0x40 bytes; matched by the stage's text key at record
  +0x34 -> stage + 8, as the World Tour event page 0x66DF0 does; the tree is
  in contiguous memory, 0x801C4800); [0x735834] = the stage's stagehed.bin
  record (the Road Rage targets at +0x3A0), copied into the title's heap;
  both put back at the post-race.
- After a medal opens events, a HELLO with the new bitmap
  (bo3_coop_reopen), so the host's next pick sees both careers as they are.
- Tests: TAKEDAWN_COOP_LAPS=n (the race's laps, 0x4D4E54), TAKEDAWN_COOP_PEEK
  (peek.sh: the stored medals, offline), coop_guest.sh EVENTS=n,
  guarded_run.sh (status lines, abort on a lobby other than 127.0.0.1), the
  test lobby's TAKEDAWN_LOBBY_RACE_HOLD_SECS (the headless races are slow:
  the server's 12 min ran out in p1gate4).

Gate run p1gate5 (`HARD=5400 SCENE_TIMEOUT=1200 EVENTS=3
HOST_SH=coop_host.sh GUEST_SH=coop_guest.sh RACE_SECS=0 AFTER_RESULT=1
guarded_run.sh p1gate5 TAKEDAWN_COOP_LAPS=1`):

| race | event | host / guest | team medal |
|---|---|---|---|
| 1 | 0 Race (record 0x801C48D8) | 1st 128.1 s / 2nd 126.3 s | gold |
| 2 | 2 Road Rage (0x801C4958, targets 5/3/1) | 1st / 2nd, 0 takedowns | none |
| 3 | 2 Road Rage | 1st / 2nd, 0 takedowns | none |

Stay together between each (a 4th race had started when the driver
stopped); the link up all along, both cars moving on both copies. peek.sh on
both saves: event 0 medal 3, event 2 medal 0 (played), both -1 before.
Road Rage gives no takedowns without rivals: its medals wait for the AI
(phase 2 on). Open: the Road Rage ended at the lap's end (the career's
Road Rage end rules with laps to check).

## Spike runs SR1, SR3, SR4/SR5 step 1, SR6 step 1 (2026-12-05/06)

Short two-copy runs, a plain online race (`guarded_run.sh <name> <switches>`,
RACE_SECS 200-240).

- **SR1 (sr1b, TAKEDAWN_COOP_SR1=1, coopsr1.c): passes on LAN.** The race
  link from the title's own sendto (socket 256 to the partner's virtual
  address :1000, a 48-byte datagram); the race socket is non-blocking
  (FIONBIO 1). 172-byte TKAI datagrams at 20 Hz: host sent 1046, guest 1015;
  each received 100% of the other's (1052 / 1009), 0 lost, 0 out of order, 0
  duplicated, every one taken out in the recvfrom hook (0 reached the title);
  link up, cars moving, one-way ~130 ms (headless flips). Not done: the relay
  pass (no switch forces the relay; TAKEDAWN_NET_RELAY only turns it off: a
  toolkit change).
- **SR4 step 1 (sr1b, TAKEDAWN_COOP_TRACE=1, cooptrace.c): the reading
  holds.** The guest's car crashed into the world (0x10E050 from 0x10E022,
  frames 10914, 11553); on the host its record's crash flag came in (the
  network racer's +0x1A24 = 1) and the title ran 0x10E050 on its network car
  from 0x10F7D0 (inside 0x10F6A0), frames 11488, 12084; the crash states (1,
  2, 4) follow the same way. A crash is state in the record.
- **SR5 step 1 (sr1b): partial.** 0x197730 (the pending takedown check) runs
  on each crash on both copies; no car-car contact happened (0x1981A0 0,
  Score::Takedown 0x199160 0): a forced ram is still to do. 0x102B70 (the
  record's event bytes) ~860 calls each.
- **SR3 (sr3a, TAKEDAWN_COOP_SR3=1, coopsr3.c): passes (two checks open).**
  One more network driver (racer 2, driver 0x74C580, vehicle 0x679820), its
  receive record a copy of the other player's P (0x59E6C0) in the title's
  heap at 0x572C98[2] without raising 0x572CB8 (0x110780 gave it its vehicle
  through it: no write at 0x6F4), +0x1A98 = the real P. Each record the title
  took for the real player (0x100F10) copied to the twin (x + 60 quantized
  steps) and taken by the same function: 636 / 681 records, as many as the
  real one's. The title counts 3 racers (POS n/3); the twin follows the real
  remote car 1.7-1.8 units off in x (the 60 steps), y and z the same; paths
  2985 against 2919 (host), 3546 against 3545 (guest). Open: its physics
  when near (the near flag was 0 at the samples) and its freeze when the
  real player goes silent.
- **SR6 step 1 (sr6a, TAKEDAWN_COOP_SR6=1 TAKEDAWN_COOP_AI=4, coopsr6.c):
  passes.** The builder 0x103CB0 on each AI car (matrix = AI driver + 0x10,
  its vehicle's +0xB0 / +0xD0, the 3 control bytes packed as 0x1185D7 does,
  the state block), decoded back by 0x104310: over 116 (host) / 112 (guest)
  samples of 4 rivals, position error median 0.023, at most 0.040 units (the
  u16 quantization); AI driver + 0x10 is the car's matrix exactly (0.000);
  velocity within 0.01; the 3 control bytes round-trip; the crash flag rides
  (+0x2C).

## Road Rage rivals: how the career brings them in (static reading, 2026-12-06)

Symptom (phase 2 runs): in a co-op career Road Rage every rival stays parked
(+0x19A8 0, far below the road) for the whole race. Read from the PAL
text.asm and default.xbe .rdata; not run yet.

**The mode base class has 68 slots (0x00..0x10C), not 65.**

| slot | Road Rage 0x3A9A98 | Race 0x3AA450 | online 0x3A9F50 | its only caller |
|---|---|---|---|---|
| +0x104 | 0x15680 (al = 1, ret 8) | 0x15680 | 0x1AA10 | 0x279D8 in +0xE0 (0x27990) |
| +0x108 | 0x15690 (state +0x40 == 2) | 0x15690 | 0x1AA30 | 0x278D5 in +0x0C (0x278D0) |
| +0x10C | **0x25910, the rival spawner** | 0 (never called) | 0x1AD30 | 0x25716 in the RR update (0x25460) |

coopsr7.c gave the career object a 65-entry vtable (title_alloc(65 * 4)), so
the career's own self-calls through [this] + 0x104 / 0x108 / 0x10C read past
it, and the recomp skips a target that is not code (recomp_manual.c
recomp_icall_not_code_log: "[ICALL] target 0x... is not code"). The spawner
never runs: that is the parked rivals. +0x0C and +0xE0 lost their +0x108 /
+0x104 answers in Race too. Fix (this branch, untested): BO3_SR7_SLOTS 68,
the three slots career only (policy c), stack bytes 8, 0, 0.

**Start.** The RR's +0x6C (0x25FB0, after the base 0x242F0) parks every AI:
for each racer +0x16C8 = 1, then for AI (+0x1920 == 1) +0x19A8 = 0 and the
racer's vtable +0x20(0), +0x16C8 = 0 (alive count [0x73A4B4] back down).

**The RR update (0x25460)**, state +0x40: 1 starting (rolling start: go
+0x1C, then state 2 when the clock [0x60ED30] passes [0x73B830]); 2 racing:
while some human is not done (human +0x148D.. != 3), 0x23EF0 then
**[this] + 0x10C every frame**; all done: state 3, results 0x62170.

**The spawner 0x25910** (this = the RR object), for each AI i (array
0x73F4A0, stride 0x2470, count [0x73A4D4]):
- skipped while the AI is crashing (+0x18FA);
- its human: 0x73A4E0 + 0x27E0 * [[AI + 0x2440] + 0x1554] (racer 0 if
  [0x73A4D0] is 0); on a point-to-point ([0x73A4A8]) nothing near the end
  (human +0x18D0 >= [0x73A498] - 30);
- **not in the race** (+0x19A8 0) and +0x16C8 0: once [0x60ED30] > 5.0 * i
  (one human; 5.0 * (i / 2) when [0x73A4D0] != 1) it is placed 30 track nodes
  ahead of its human (0x171790 with human +0x18D0 + 30, then 0x242B0), +0x16C8
  = 1 ([0x73A4B4]++), +0x16C4 = 1.0, its car's vtable +0x0C, +0x19A8 = 1 and
  the racer's vtable +0x20(1);
- **in the race**: with 4 s between moves (mode + 0x50[idx], idx AI
  +0x19BC), placed 30 nodes ahead (more than 140 behind, car +0x1558 == 3)
  or 30 nodes back (car +0x1558 == 2, beyond -160) of its human.
- A takedown (+0x5C 0x25F30 -> 0x261C0) or crash (+0x4C 0x25C60) of an AI
  takes +0x16C8 to 0, so the spawner brings it back the same way.

For synced rivals: the host's spawner is the title's own way in, and runs
again with the 68-slot table. On the guest, if the proxies sit in the AI
array at 0x73F4A0, its own spawner would move them too: keep +0x10C for the
host (the guest's career object answers it with nothing) or keep the proxies
out of that array. Worth checking: what [0x73A4D0] (humans) is in co-op on
each copy (it sets the 5 s or 5 s per pair spacing) and which human each AI
targets ([AI + 0x2440] + 0x1554).

## Phase 3: takedowns judged by the victim's owner (plan and code, 2026-12-06)

Static reading (PAL text.asm + default.xbe) and code on branch
claude/project-thread-9gkpqi, not run yet. Switch: TAKEDAWN_COOP_SYNC=1 as
phase 2 (nothing changes without it, nor in a plain online race).

### How the title does it (two humans)

- Crash ownership is already the title's: the collision table 0x39B170
  (`[class a * 7 + class b]`, class from 0x10FF20: 0 a local car, 1 a
  network car) has row 1 all zero, so a network car never crashes from a
  contact on this copy; its crash comes from its owner's record (SR4).
- Each copy runs the whole judge for every racer: at a crash, 0x197A50 ->
  **0x197730** (clears the victim's S+0x506 "taken down" = R+0x15D6, then
  puts a pending entry on each attacker's S+0x4D8[victim] from: its contact
  timer S+0x528 / slam aggressor R+0x1684, the victim's "last hit by"
  R+0x16BC within 0x3F7734 s, or the crasher's aftertouch, local human only,
  which sets S+0x4F0[victim] = 1 for an immediate credit); every frame
  **0x197340** credits a pending entry after 1.0 s (0x3F7730) or at once
  for aftertouch through **0x199160** (call 0x1973C1, return 0x1973C6).
- 0x199160 Score::Takedown(esi attacker S, edi victim R): no if R+0x15D6;
  sets +0x15D6, +0x15DC = attacker, S+0x68 count, S+0x500 time, S+0x4D4;
  award / banner 0x1997D0(S+0x124); the stage mode's +0x5C(victim, attacker)
  (Race 0x274E0 boost; Road Rage 0x25F30); revenge +0x5B9 / +0x1689; an AI
  victim's +0x240C.
- After a credit 0x197340 raises the title's flag for the other copy only
  between a local human and a network racer: victim kind 0, attacker kind 2
  -> 0x1906D0 (P+0x4D8D[attacker] bit 0); victim kind 2, attacker kind 0 ->
  0x190700 (P+0x4D93[victim] bit 0). Hits do the same: slam 0x197EE0
  (0x198CA0 award, which also sets the victim's last-hit-by; bits 1/2 by
  bl), shunt 0x198020 (0x198AA0; bit 3), contact 0x1981A0 (bit 4). The
  record carries one flag, only for the receiver's own racer (0x104600);
  the receiver applies it in **0x102B70(P, state)**, jump table 0x102E98:
  type 0 0x199160, 1 0x197980 (al 0), 2 0x197980 (al 1), 3 0x1979D0, 4
  0x197A20; +0x24 set: P's racer (P+0x6F0) did it to racer +0x28, else racer
  +0x28 did it to P's racer.
- So two humans are judged twice, once per copy, and the first credit wins
  (+0x15D6). With 4 AI and two partial views of the contacts, the copies can
  credit different attackers for the same crash.

### The rule

The owner of the victim judges, with the title's own judge; the other copy
applies the verdict with the title's own 0x102B70. Owners: host racer 0 and
AI 2..5, guest racer 1 (racer indexes are the same on both copies). On each
copy a racer the other copy owns is kind 2 (the guest's proxies and the host
car on the guest; the guest car on the host), so the rule is "a local credit
(from 0x197340) on a kind-2 victim is skipped": 0x199160 returns 0, as for a
racer already taken down, and 0x197340 clears the pending entry. Exception,
as the title has it: the crasher's aftertouch (S+0x4F0[victim] with a local
human attacker) is judged by the crasher's copy, which alone sees it; its
verdict goes to the victim's owner.

The owner's verdict goes to the other copy for every pair, the two humans
included (see "td4" below: the title's record flag alone can be lost). Its contacts too: each copy
reports the hits its own car made on a car the other copy owns, so the
owner's judge has both views, as the title does for two humans.

| pair (attacker on victim) | judged on | carried by |
|---|---|---|
| host on guest, guest on host | the victim's copy | verdict to the other copy, and the title's record (rec+0x2D) as before; 0x199160 credits whichever lands first |
| guest on AI k | host (AI k crashes there) | verdict host -> guest |
| AI k on guest | guest | verdict guest -> host |
| host on AI k, AI on host, AI j on AI k | host | verdict host -> guest |
| guest's aftertouch on AI k | guest | verdict guest -> host |
| hits: guest on AI k, AI k on guest (guest's view) | - | the title's flags on the host P, read by the guest |
| hits: AI k on guest (host's view) | - | wrappers on 0x197EE0 / 0x198020 / 0x1981A0, host -> guest |

Applying an event (type, attacker a, victim v) on the receiving copy:
P = the P of v when this copy does not own v (verdicts; +0x24 = 0, racer =
a), else the P of a (+0x24 = 1, racer = v). P of the host car on the guest is
the host's P, of AI k the proxy's own copy of it (pp, pp+0x6F0 = the proxy's
network driver), of the guest car on the host the guest's P. 0x102B70 then
runs 0x199160 (count, boost through the stage mode's +0x5C, banner, revenge)
or the slam / shunt / contact functions, as for a human.

### Transport: events on the race link, acked

Not the VK_COOP side channel: it carries one message at a time at 5 Hz, and
a takedown must land in the next frames. Events ride TKAI datagrams (version
2, kind 3) on the race link (SR1), both ways: 8 the sender's cumulative ack,
12 the race id (PICK's: an old race's datagram is dropped), then 8 bytes an
event (id, type, attacker, victim). Every 50 ms each copy sends its unacked
events (up to 16) with its ack, and an ack-only datagram for a second after
it took one. The receiver applies only the next id: each event exactly once,
in order. An event unacked for 3 s is logged; a full queue (32) is logged
and the event dropped. Repeated hits are kept to one per 250 ms per pair.

### Code (coopsync.c, recomp_manual_pal.c)

- bo3_sync_takedown wraps 0x199160 (the trace still counts it): the skip,
  the aftertouch exception, ev_push of a verdict.
- bo3_sync_slam / bo3_sync_shunt / bo3_sync_contact wrap 0x197EE0 /
  0x198020 / 0x1981A0: on the host, a hit counted (al 1) by an AI (kind 1)
  on the guest (kind 2) -> ev_push. **0x197EE0 and 0x198020 are new
  wrappers: regen.sh before the build.**
- guest_hits (was guest_events): the title's bits 1-4 about racers 2..5 on
  the host P; bit 0 is cleared (the verdicts carry takedowns now).
- ev_flip / ev_apply: the queue, acks, and 0x102B70 with the right P; each
  verdict is logged "applied" or "NOT applied" (the victim's +0x15D6 already
  set by another attacker: the copies disagree).
- bo3_coopwt_race(): the PICK's race id.
- Log: `[SYNC] host|guest: takedown racer a on racer v judged here` /
  `judged by the owner of racer v, not here` / `event n out` / `takedown
  applied` / `NOT applied`, and the 5 s line (events out, acked, in,
  takedowns judged, left to the owner, verdicts applied / refused).

### Test switch and runs

TAKEDAWN_COOP_TEST_TD=s (not in release builds), on either copy, once a
race, from s seconds of racing: the first car within 120 units gets the
title's last-hit-by (0x197A20) and the title's crash (0x10DFD0, no info).
On the host: the nearest AI, hit by the guest's car. On the guest: its own
car, hit by the nearest proxy. `=sh` (the guest only): its own car hit by the host's
car, when within 120 units (run 4).

1. Forced, guest on AI: host TAKEDAWN_COOP_TEST_TD=20. Pass: host "judged
   here" racer 1 on k about 1 s after the crash; guest "takedown applied"
   (the guest's score S+0x68 up by 1, the banner in the video, boost); no "judged here" for that crash on the guest (its own
   judge "not here"); acked within 200 ms.
2. Forced, AI on guest: guest TAKEDAWN_COOP_TEST_TD=20. Pass: guest judges
   k on 1, host applies (the AI's S+0x68 +1); the host's own judge "not here".
3. Natural (plan "Phase 3, natural"): 3 races, autopilot near the pack, both
   copies: every takedown judged once and applied once; "NOT applied" 0;
   each racer's takedown count (S+0x68) equal on both copies at the finish.
4. Two humans, regression: a ram between the humans still credits once on
   each copy (the record's flag), now judged on the victim's copy only.

### Results (2026-12-06, build/coop-runs/td*, videos ~/Videos/takedawn-coop-tests/)

1. td1: pass. 2. td2: pass (also two natural AI-on-AI takedowns judged on
   the host, applied on the guest).
3. td3b (3 races): pass; 3 natural takedowns, each judged once on the owner
   and applied once; NOT applied 0, refused 0; each racer's S+0x68 equal on
   both copies (the 5 s `[SYNC]` line, "takedowns of r:n"). td3 before it
   stopped after race 1: the test lobby told the guest "full" for its own
   race (fixed in aries_server.c: a racer of it is told "racing").
4. td4, td4b, td4c (`TAKEDAWN_COOP_TEST_TD=3h` on the guest: the host's car
   on the guest's): td4b / td4c pass (the guest judges, the title's flag
   0x1906D0, the host applies it once from the record, 0x199160 from
   0x102E8F); **td4 failed**: the guest judged, the host never credited
   (1 of 3). Cause, from the code (fix below):

   - The title's hit flags (P+0x4D8D / P+0x4D93) ride **one** record:
     0x102B20 clears them right after each send (0x102799), and 0x104600
     packs one flag per record.
   - On the receiver, 0x100F10 applies a new record through 0x101610 ->
     0x102B70 only while the network car is not crashed. While it is crashed
     (car +0x210) and the record says so (+0x2C bit 2), the record goes to the
     **crash replay ring** instead (0x1011E0: P+0x176C, 16 x 0x240, write
     index P+0x3B6C), and the per-peer tail 0x101FF0 replays it later:
     0x101260 picks the ring record whose sequence (+0x26) is **exactly** the
     replay's (0x101450 - P+0x5E0 - [0x3EC0E8]) and drops every older one
     unapplied; 0x101AF0 -> 0x101480 -> 0x102B70 applies it only while the
     car is still crashed (+0x210, racer +0x1A24).
   - The guest's verdict comes 1 s after its crash (0x197340's wait), with
     the guest's car still crashed: the flag's record always takes the ring.
     td4b's host shows it (0x102B70 71 -> 94 calls while 0x101610 stayed at
     65: the extra ones are 0x101480's). When the replay's sequence steps
     past that record (a frame that advances it by 2, a record that arrives
     after its slot), or the crash ends first, the flag is gone. In the title
     both copies judge two humans, so a lost flag rarely shows; with the
     owner-only rule it is the host's only credit.
   - Fix (coopsync.c): the owner's verdict between the two humans also goes
     on the acked events, like every other pair; the title's record flag
     stays. 0x199160 credits whichever lands first and refuses the other
     (the victim's +0x15D6); the event's side logs `already credited by the
     title's record` when the flag won. Rerun run 4 (td4 x3): the host
     credits every time, by the record or the event.

### Open (to dig, not to settle)

- Aftertouch by the guest on an AI: the host judged nothing (it cannot see
  aftertouch on a network car), so it applies the guest's verdict; if the
  host's own judge credited another attacker first, "NOT applied" says so.
  The title has no undo; measure how often in run 3.
- Road Rage, the guest's takedowns: fixed below ("Road Rage: the guest's
  takedowns"), not run yet.
- 0x197560 (from 0x1938F0, the score's frame): crashes an AI (kind 1) as a
  score event's result (S+0x5E0, a chain S+0x5D5 / +0x5D7). On the guest
  it never fires on a proxy (kind 2); to identify which feature it is and
  route it to the host.
- A verdict that lands after the proxy's next crash began (0x197730 clears
  +0x15D6 at each crash) is credited to the new crash; needs a crash longer
  than the 1 s wait + one-way delay, so rare; the log shows it.
### Road Rage: the guest's takedowns (static reading + code, 2026-12-06, not run)

PAL text.asm + default.xbe (.rdata: RR vtable 0x3A9A98 +0x5C = 0x25F30,
+0x4C = 0x25C60; 0x3B19AC = 1.0, 0x3B1A70 = 0.3).

**Why they did not count.** RR's +0x5C, **0x25F30(victim, attacker)**, runs
Race's 0x274E0 (boost), sets the mode's +0x68[player] flag for a local
human with R+0x11F1, then calls **0x261C0** (eax victim, ecx mode, attacker
pushed) only when victim kind == 1 and attacker kind == 0 (or a human victim
with +0x16C4 < 0.3). 0x261C0 has two halves:

- the victim's: +0x16C8 (in race) down, at 0 the alive count 0x73A4B4 down;
  +0x16C4 -= 1.0. The AI racer update (0x170B78) then takes an AI with
  +0x16C8 == 0 out of the race (0x171760: +0x19A8 = 0) once its crash is
  over, and the spawner 0x25910 brings it back 30 nodes ahead of its human
  (it needs +0x19A8 == 0 and +0x16C8 == 0).
- the attacker's: **+0x113C** + 1 (the TAKEDOWNS the HUD shows, and the count
  coopwt.c reads for the Road Rage medal), then for the local human that did
  it (humans 0x73A4E0 + i * 0x27E0, i < [0x73A4D0]): points (+0x111C,
  +0x117C, table 0x3F7860), the bronze / silver / gold step +0x1144 against
  its target table +0x1150 (0x3C87D4, from stagehed +0x3A0 at the RR start
  when one human) and its banner 0x19A1B0.

The guest on a rival: on the host the guest is kind 2, on the guest the
proxy is kind 2, so neither copy ran 0x261C0. 0x199160 itself counted S+0x68
on both (phase 3), which is why "takedowns of r:n" agreed while the Road
Rage counter stayed at 0. The host's AI also kept +0x16C8 = 1, so a rival
the guest took down recovered in place instead of leaving and coming back
ahead, as it does after the host's takedown.

**Fix (coopsync.c bo3_sync_rr_takedown, wrapper on 0x25F30, needs regen):**
the title's 0x25F30 runs as is, then, as the title does for a split-screen
human:
- host, an AI taken down by the guest (racer 1, kind 2): **0x261C0 as is**:
  the AI's half on the AI the host owns, +0x113C on the guest's racer there;
  the HUD loop finds no local human for it and does nothing.
- guest, a proxy (racer 2..5) taken down by its own human: **0x261C0** with
  the proxy's +0x16C8 at 0 for the call (so only the attacker's half runs),
  then the proxy's +0x16C8, +0x16C4 and 0x73A4B4 put back: the host runs the
  victim's half on the AI itself for this same takedown.

Each runs once per takedown per copy: the judge's 0x199160 on one copy, the
verdict's 0x102B70 -> 0x199160 on the other (aftertouch: the other way
round). Log: `[SYNC] host|guest: road rage takedown racer a on racer v
counted (...)`, and "road rage counted n" on the 5 s line.

**Run (cachyos3, a co-op Road Rage, TAKEDAWN_COOP_SYNC=1):**
1. Forced: host TAKEDAWN_COOP_TEST_TD=20. Pass: host "judged here" 1 on k,
   then "host: road rage takedown racer 1 on racer k counted" with racer k
   in race 0; guest "takedown applied" then "guest: road rage takedown ...
   counted" with racer 1 count 1; the guest's TAKEDOWNS counter 1 and the
   takedown points in its video; on the host, racer k leaves the race after
   its crash and comes back ahead (+0x19A8 0 then 1).
2. Natural: one full Road Rage, autopilot: each guest takedown of a rival
   counted once on each copy ("road rage counted" equal to the guest's
   takedowns of rivals); the guest's medal from its own +0x113C (coopwt.c)
   matches its counter.
3. Regression: the host's own takedowns count as before; no "counted" line
   for a takedown on a human.

**Two humans:** below.

### Road Rage: a takedown of the other human (static reading + code, 2026-12-06, not run)

Tanguy (2026-12-06): taking down your partner counts in co-op Road Rage. The
title decides it in 0x25F30's other branch, and the code follows it:

- **The victim is kind 0 there, on its own copy** (on the attacker's copy it
  is kind 2, and the branch does nothing). The branch: victim kind 0 and its
  **damage meter +0x16C4 < 0.3** -> 0x261C0(victim, attacker). The attacker's
  kind is not checked.
- **The meter:** +0x16C4 is the Road Rage damage meter (the RR start 0x25FB0:
  humans 1.0 - [0x463E48] * [0x3A81F8], AI 1.0; worn by 0x23D30 at hits and
  crashes). +0x16C8 is "in the race" (1).
- **What the title does to a human victim:** a takedown only counts when it
  wrecks the victim. 0x261C0 takes +0x16C8 to 0 (alive count down), the meter
  to 0, and with the mode's +0x4C raises 0x18E350(4 or 5) and sets [0x60ED34]
  = 5: the victim's Road Rage ends, as a wreck from a crash on an empty meter
  does (0x25C60: meter == 0 -> 0x261C0 with no attacker). With the meter at
  0.3 or more, the takedown is credited by 0x199160 (S+0x68, boost, banner)
  and the victim crashes and resets as usual, but Road Rage counts nothing.
- **Co-op before this:** the victim's copy already ran that branch (wreck,
  +0x113C on the attacker's network racer there). The attacker's copy never
  counted for its own human: no +0x113C, no points or medal step.

**Code (bo3_sync_rr_takedown, rr_partner_apply):** on the victim's copy the
wrapper makes the same test before 0x25F30 runs (victim kind 0, attacker the
other human, kind 2, meter < 0.3). If it passes, the title's branch runs, then
a new acked event, **EV_RR_PARTNER** (type 5, the same queue as the
verdicts), goes to the attacker's copy. There, 0x261C0's attacker half runs
for its human (+0x113C, points, steps, banners). The network racer's
+0x16C8 / +0x16C4 and 0x73A4B4 are put back, because the wreck belongs to the
victim's copy. This works whichever copy judged the takedown: 0x25F30 runs
on the victim's copy for its own credit, or for the attacker's aftertouch
verdict. Logs: `road rage takedown racer a on racer v (the other human)
counted here` on the victim's copy, `road rage partner takedown ... counted
(the victim's copy's ...)` on the attacker's, and "partner n" on the 5 s
line.

**Test switch:** `TAKEDAWN_COOP_TEST_TD=<s>h` now works on either copy:
that copy's own car is hit by the other human's car, then crashes. Adding
`w` (`<s>hw`) first wears that copy's own meter to 0.2, so the takedown is one
that counts (and wrecks it).

**Runs (cachyos3, a co-op Road Rage event, TAKEDAWN_COOP_SYNC=1):**
1. Host on guest: guest `TAKEDAWN_COOP_TEST_TD=20hw`.
   Pass:
   - guest: "judged here" 0 on 1, then "(the other human) counted here", and
     its Road Rage ends (wrecked) as in single-player;
   - host: "road rage partner takedown racer 0 on racer 1 counted" once, its
     TAKEDOWNS counter +1 and the points in its video;
   - the host races on.
2. Guest on host: host `TAKEDAWN_COOP_TEST_TD=20hw`, the same with the roles
   swapped.
3. No count: guest `TAKEDAWN_COOP_TEST_TD=20h` (full meter).
   Pass:
   - the takedown is credited on both copies (S+0x68) with no "counted" line
     and no wreck;
   - the guest crashes and resets as a human would.

Not raised for the guest on the host yet: the mode's +0x68[player] flag (0x25F30
for a local human with R+0x11F1). At that human's next crash, 0x25C60 sets
every AI's +0x23F8 = 2.

## Phase 4: one result, the career's results and medals (code 2026-12-06, not run yet)

Static reading (PAL, generated code, text.asm and default.xbe's vtables) and
code on branch claude/project-thread-404qpz (coopresult.c, coop.c's
coop_board and CM_RESULT, hooks in coopsr7.c / coopwt.c / coopsync.c /
online.c). Behind TAKEDAWN_COOP_SYNC=1, a co-op career **Race** only (Road
Rage's medal is its takedown count: no places). Log lines `[RESULT]`, and
`[COOP] host: RESULT`.

### What the title does

| what | where (PAL) | notes |
|---|---|---|
| a racer finishes | **0x18E350** (eax racer R, 1 stack arg: the end) | mode +0x7C(R, end); Score::Finish 0x1989A0 (S+8 = end, S+0x27C = 3); S (R+0x10D0) frozen into **RS = R+0x16D0** (0x32 dwords); end 1 (normal): RS+0 = ++[0x73A49C], the place = the order racers finish **on this copy** |
| RS | R+0x16D0 | +0 place (int16), +8 end (1 normal; 2, 3 out / wrecked: no medal; 4..6 Road Rage / others), +0xC **race time** (S+0xC, the race clock, frozen) |
| lap count -> finish | 0x194900 | never for a kind-2 (network) racer: the other copy's cars finish only by message |
| career Race update | 0x248D0 (vt 0x3AA450 +0x08) | racing (+0x40 == 2): when every local player has R+0x134C == 3 -> +0x40 = 3, game type +0x1C, **results 0x62170(0x463F98)**, flow to the results screen (key 0x518C496C:0x94413EA3); always ends with every racer's 0x1938F0 (0x24CBB) |
| results / medal | 0x62170 | mode +0x30 (Race 0x1E8A80 = 1, Road Rage 0x17860 = 3, online 1) picks the filler (jump table 0x6260C): case 1, career, event type [[0x4D5538]+0x30] 1 -> **0x615D0**: RS0 end 2/3 none, else **[0x73BBB0] (RS0+0) 1 gold, 2 silver, 3 bronze** -> +0xC4; then 0x1E0E0 (pending) and 0x1BF80 (stored) |
| online: my finish out | **0x2A870** (online state 7) | 0x102EE0 (eax rec, ecx RS) packs RS into a 48-byte result; copied to every peer's message slot P+0xB88, type 0xC (P+0xB7B), sent reliably |
| online: a peer's finish in | **0xFDF00** | its id (rec+4.. msg+4) into the session's results table 0x5A3490 (0x50 each, count 0x5A3710; **a second one from the same id is dropped**); P = 0x1B8170(id); **0x102F60** (eax P+0x6F0's S, ecx rec) unpacks; **0x18E350**(P+0x6F0, end = rec+4): the network racer finishes with the owner's time |
| online: place from times | 0x76470 / 0x2B610 | 0x2B610 ranks the table's times (+0x1C) with ours (RS0+0xC) via qsort 0x2437D0 (cmp 0x2B4C0); 0x76470 writes the place to [0x73B5B0] (S+0) and [0x73BBB0] (RS+0), then 0x62170 |
| host changed | 0xFD0C0 -> mode +0x80 (online 0x29C00) | [0x572D10] the host id, [0x572D08] ours; SR7's policy sends +0x80 to the online object |

So in the career base each copy places its racers in the order their
finishes reach it, and the other human's 0xC goes out only at the post-race
(the online object's state 7): in p1gate5 each copy said its own human was 1st.

### The design (coded)

1. **Human finishes**: at the local human's finish (R0+0x134C == 3) each copy
   calls the title's **0x2A870**: its result goes to the partner now, whose
   0xFDF00 finishes our network racer with our time. The post-race's second
   send is dropped by 0xFDF00 (same id).
2. **Host's rivals finish**: the host builds each rival's result with
   **0x102EE0** on its RS and sends it (TKAI v2 kind 4, `idx, 48 bytes`, 10 Hz
   until acked); the guest finishes its proxy as 0xFDF00 does, **0x102F60 +
   0x18E350(proxy, end)** (the proxy's P is a copy of the host's: no id of its
   own, so not through 0xFDF00).
3. **Referee on the host** (coop.h `coop_board`, unit-tested): owner-stamped
   times (RS+0xC). Racer X is final when every other racer has finished, or its
   owner's clock has passed X's time (the host: its unfinished racers' S+0xC;
   the guest: TKAI kind 5 at 10 Hz, its human's S+0xC), or its owner left.
   Place = 1 + finished racers ahead (normal end first, then time, then index).
4. **RESULT** (coop.c, side channel, own resend slot beside PICK/RIVAL/MEDAL,
   acked by sequence): `race, seq, final bits, places[6]`; a final place never
   changes on the guest.
5. **Places written** on both copies to S+0 and RS+0 of every finished racer
   with a final place, as 0x76470 does.
6. **The career waits** (coopsr7.c slot +0x08): career Race racing, local
   human finished, place not final -> instead of 0x248D0: every racer's
   0x1938F0 and the session tick (what 0x248D0 runs at its end), so the AI and
   the score objects go on. Then 0x248D0 runs: **0x62170 makes the medal from
   the shared place**, its results screen lists the racers with the shared
   places.
7. coopwt's MEDAL exchange uses the shared place (no medal before it), then the
   better-of-two (Tanguy) as before.
8. **Host leaves mid-race** (guest): the host's P gone, or [0x572D10] became our
   id, before our place is final -> no RESULT, the career's results never run
   (no 0x62170 from the career, no medal), coopwt sends no MEDAL and writes
   nothing, and the race is ended the online race's own way (section "The
   host leaves mid-race" below). Guest leaves (host):
   its racer never finishes, the host's places settle, the host's race goes on.

### Checks for the first run (`TAKEDAWN_COOP_SYNC=1`, 1 lap)

- `[RESULT] ... our result sent by 0x2A870 (1)` on both; on the other copy the
  partner's racer finishes (0xFDF00): `[RESULT] host: racer 1 finished: time ...`.
- The host's 4 rivals: `host: racer k finished` then `guest: the host's racer k finished`.
- `[RESULT] the career's results wait`, then `the place is in after n held frames`; then
  `[SR7] flow state 210` (the results screen) and the medal lines.
- `racer i: place p (this copy had q)` on both, p the same for every i.
- 0x2A870's tail: when [0x464334] is set it evaluates the profile and calls
  0x62620 early: check it is 0 in a co-op race.
- 0x5A3490 at the race start: if the lobby's entries stay (0x6B2E0 fills them
  for the stay-together standings), 0xFDF00 drops even the first 0xC and the
  partner's racer never finishes: log 0x5A3710 at the start.
- The results screen: every racer listed, places as in the log, on both.

### Open

- Ending the guest's race when the host leaves: coded 2026-12-06, not run
  yet (section "The host leaves mid-race").
- Unit tests for the TKAI kinds 4 / 5 codec (glue today).

### Removing the local rivals when phase 4 passes (one step, plan; done in phase 5, below)

- coopwt.c `bo3_coopwt_ai`: drop the v1 return (`CW_AI` rivals each copy runs
  for itself) and `CW_AI`; with the career base, the host's rivals only.
- coopsync.c `bo3_sync_on`: on whenever co-op is (keep the switch only as
  `TAKEDAWN_COOP_SYNC=0` in development builds, out of release builds).
- online.c `bo3_coop_racers`: the AI append keeps only the host path (the
  event's cars, `bo3_coopwt_rivals`); player 1's car / colour fallback goes;
  `TAKEDAWN_COOP_AI` stays a test switch.
- coopsr7.c: the career base is the only co-op path (no `bo3_coopwt_career` = 0
  case for a co-op game).
- coop.h `COOP_VERSION` 2; a v1 partner's HELLO -> `CE_OLD`, shown to both as
  "update Takedawn" (statustext), no race with mixed versions; tests/coop
  `test_old_client` for 1 vs 2.
- coopwt.h / coop.h comments, CHANGELOG, this README's v1 notes marked history.


## Phase 5: local rivals removed, versions, link cut (code 2026-12-07, not run yet)

Branch claude/project-thread-k6e6ma (draft PR into PR 4's branch). Code
reading only: nothing here has run yet. Tanguy (2026-12-04): synced rivals
replace the local rivals in one step, no runtime fallback, v1 partners are
told to update.

**What changed**

- `COOP_VERSION` 2 (coop.h). A partner whose HELLO has another version (v1:
  local rivals), or no HELLO in 5 s (a Takedawn from before co-op), is
  `CP_OLD` as before, but the co-op game no longer falls back to a plain
  race: the host's start is held for good (`bo3_coopwt_holds_start`), its
  picker never opens (`bo3_coopwt_host_frame` returns 0), and the lobby's top
  line on a v2 copy says `CO-OP: UPDATE BOTH GAMES TO THE SAME TAKEDAWN`
  (statustext `BO3_TXT_COOP_UPDATE`, lobbystatus `coop_old`, first in the
  line's order; the code stays in front). A v1 copy can't show anything: a v1
  host with a v2 guest still runs its plain race (no rivals, no medal on
  either), the v2 guest's line says update. tests/coop `test_old_client` and
  tests/lobbystatus cover it.
- Synced rivals are how co-op races: `bo3_sync_on` is on in every PAL build;
  `TAKEDAWN_COOP_SYNC=0` (development builds only, both copies) races the two
  humans with no rivals. `TAKEDAWN_COOP_SYNC=1` in old run lines is harmless.
- `bo3_coopwt_ai`: the host's rivals only (`s_peer.nriv`, career race, sync
  on); 0 on the guest and outside a co-op career race. `CW_AI` is gone.
- online.c `bo3_coop_racers`: the host's AI are the event's own cars only
  (`bo3_coopwt_rivals`); player 1's car / colour fallback is gone. If the
  host somehow has fewer car keys than rivals, no rival is raced (logged
  `[COOP] racers: n rivals asked, m cars known: none raced`), never a stand-in.
  The host's pick drops a rival with a zero car key before RIVAL goes out
  (`host: k of the event's n rivals have no car: left out`), so both copies
  have the same list. `TAKEDAWN_COOP_AI=n` stays a test switch (not in
  release builds) for online races that are not co-op; in a co-op race it is
  ignored.
- The events each copy offers (HELLO's bitmap) are those open on its career
  **and** in its own event table as a Race / a Road Rage with targets
  (`cw_open_bits`): a copy without Data/PrgData.bin offers none, so the host
  never picks an event its partner would race without the career's rules.
- coopsr7.c: a co-op game's race without a co-op event logs `[SR7] a co-op
  game's race without a co-op event (older partner n): the plain online
  race` (it should never happen now: the start is held).
- coopsr1.c: the race link (`bo3_sr1_title_sendto`) is learned in a co-op
  career race (or with the SR1 spike), not in every online race.
- Docs: docs/online.md "World Tour co-op", CHANGELOG.

**The link cut (test, plan's "Phase 5, leaving")**: `TAKEDAWN_COOP_TEST_CUT=s:d`
(not in release builds; `s:d,s2:d2` up to 4 windows) drops every UDP datagram
of the title's (online.c's sendto / recvfrom hooks) and ours (`bo3_link_send`:
TKAI records and events) on that copy, both ways, from s seconds after its
human starts racing for d seconds. The lobby's TCP and the toolkit's own side
channel (the vote's, VK_COOP: PICK, RIVAL, MEDAL, RESULT) are not cut: the
test is about the title's link state and silent flag. Log lines
`[CUT] test: the race link cut / back`.

**Runs for the live thread** (cachyos3; no `S1_ENV=TAKEDAWN_COOP_SYNC=1` needed
any more; needs a rebuild, no regen: no new wrappers)

1. `p5a`, a normal co-op Race, 1 lap: the same as p4b. Checks: `[SYNC] host: 4
   rivals of ours`, the guest's proxies, `[COOP] racers: 1 network, 4 AI, 6 in
   all` on the host, no `[SYNC] off`; places and medals as phase 4.
2. `p5b`, mixed versions: the guest built from main (or PR 4's branch before
   this one: both send `COOP_VERSION 1`), the host from this branch. Checks: host `[COOP] the partner is an older Takedawn
   (another co-op version): no race`, its lobby line (screenshot) `CODE ... -
   CO-OP: UPDATE BOTH GAMES TO THE SAME TAKEDAWN`, no race starts within 2
   minutes (the run ends by its timeout: expected). Then the other way round
   (v1 host, v2 guest): the v1 host's plain race may start; the v2 guest's
   line says update, its log has no `[SR7] co-op event`.
3. `p5c`, link cut 2 s: `HOST_ENV=TAKEDAWN_COOP_TEST_CUT=30:2`. Checks on the
   guest: the host's P silent flag (+0x4D8C) set and cleared (`[SR7] 2s:`
   peers lines), the proxies freeze and come back with the host's car (they
   follow the host's P: `+0x1A98`), no rival lost; the race goes on and
   finishes with one result.
4. `p5d`, link cut 20 s: `HOST_ENV=TAKEDAWN_COOP_TEST_CUT=30:20`. Checks: what
   the title does with a 20 s silence (link state +0x4F0, the title's own
   drop: does the session make the guest the host?). If the title drops the
   host, the guest's race must end as in "The host leaves mid-race"
   (`[RESULT] guest: the host left mid-race`, no medal); if it holds, the
   proxies stay frozen with the host's car and come back. Either is the
   title's; say which.
5. `p5e`, bad network: `TAKEDAWN_NET_SIM=delay=150,jitter=50,loss=2` on both,
   a 1-lap Race with `TAKEDAWN_COOP_RXSTATS=1`. Pass: proxies on the road,
   rival error within twice the remote human's.

**Open**

- The relay pass of SR1 (TKAI through the server's UDP relay) still needs a
  way to force the relay in a test (a toolkit switch, xboxrecomp).
- A v1 host with a v2 guest can still race a plain online race (the v1 copy
  can't be held from here).

## The host leaves mid-race (guest; code 2026-12-06, not run yet)

Tanguy (2026-12-04): the guest's race is shut down, no medal written, by the
title's own code (no timers of ours). Static reading (PAL text.asm):

| what | where (PAL) | notes |
|---|---|---|
| online update | 0x29A70 | state 6 (racing): **0x2A720** (the race frame, Start opens the online pause menu 0x559704); it returns 1 when every local racer has finished -> state 7 (0x2B180: results 0x62170, flow 0xB02101E9:0x943D84EE). Otherwise **0x2B400** |
| the host's "go on" | **0x2B220** = online +0xC8 (ecx this; arg, flags; ret 8) | flags 2: +0x44 = -1, +0x5D = 1; the session calls it when the host's word comes (stay.c sets the same two bytes when its host quit on the results) |
| a racer still racing when it comes | **0x2B400** (eax the online object) | +0x5D set: if our human has no end yet (RS0+8, [0x73BBB8] == 0) **0x18E350(P1, 2)** (end 2: out; 0x615D0 gives no medal for 2 / 3) and 0x62170(0x463F98); 0x63820 if [0x557D90]; [0x567B42] = 1; if [0x4D56D8] == 5: next module [0x4D5694] = 0x4D4328, [0x4D56D4] = 6 (the race module is left); flow event 0x37AAA797:0x94413FA7; returns 1 |
| pause menu Quit (for the test) | **0x67650** ecx 0xB (after the Yes, 0x86B60 sets [0x557D88] = 0xB) | 0x61FF0(0x463F98), [0x567B42] = 0, flow 0x37AAA797:0x94413FA7, the same module switch. Code 9 is Retire (0x18E350(P1, 3), results flow) |

So the online race does have an ending for "the race is over for you before
you finished": the host's go-on word through +0xC8 and state 6's 0x2B400.
In the career base the online object's update only ticks the session while
racing (coopsr7.c), so its state 6 never runs that step.

The code: coopresult.c's abandon line (the host's P gone, or the session
made us the host, before our place was final) -> `bo3_res_abandoned()`; on
the next career update coopsr7.c (`host_gone_end`, online state 6, once a
race) makes the title's own calls: **0x2B220(0, 2)** on the online object, as
the host's word does, then **0x2B400** as state 6 would. Our human's
unfinished race ends out (end 2, no medal), the race module is left, the flow
goes to the online lobby path (stay together decides what follows). If our
human had finished (held for the shared place), 0x2B400 only leaves. The
career's update stays held (bo3_res_hold: abandon), so the career's results
and medal never run; coopresult does not send our end-2 result (0x2A870) to
anyone. Log lines: `[SR7] the host left mid-race: ...`, `[SR7] the host left:
0x2B400 -> 1; ...`.

Test switch (host copy, not in release builds): `TAKEDAWN_COOP_TEST_HOSTQUIT=s`
the host takes the pause menu's Quit s seconds into the race (0x67650 code
0xB); `=sk` its program ends there instead (the link just stops). E.g.

    HOST_ENV=TAKEDAWN_COOP_TEST_HOSTQUIT=40 S1_ENV=TAKEDAWN_COOP_SYNC=1 tools/headless/coop/run_pair.sh hq1
    HOST_ENV=TAKEDAWN_COOP_TEST_HOSTQUIT=40k S1_ENV=TAKEDAWN_COOP_SYNC=1 tools/headless/coop/run_pair.sh hq2

Checks for the first run (guest log):
- `[RESULT] guest: the host left mid-race (...)`: how long after the host's
  quit line (the title's own link loss; the time is the title's).
- `[SR7] the host left: 0x2B400 -> 1`, our human phase 3 end 2 (or its
  earlier end if it had finished), module next 004d4328 step 6. If [0x4D56D8]
  was not 5 the module is not switched: say so, and what the flow did.
- No `[RESULT] ... our result sent by 0x2A870`, no `flow state 210` (the
  career's results screen), `[COOPWT] the host left mid-race: no medal`.
- The save: peek.sh shows no medal for the event (the same as before the race).
- After: where the guest lands (stay together: THE HOST LEFT line, the online
  page or its own lobby), no hang, no crash; video of the guest.
- The host's copy in the `=s` run: it leaves the race to the lobby path.

## Phase 6: pause and retry, shared (static reading + code, 2026-12-06, not run yet)

Tanguy: as close to the single-player career as possible, with the title's
own pause and Retry; the host picks, the guest follows. Code: src/game/coopause.c
(career base, `TAKEDAWN_COOP_SYNC=1`; the events ride phase 3's acked
race-link events, types 8-13). No regen (no new wrapper of a title function).

### How the career pauses (PAL text.asm, default.xbe)

| what | where | notes |
|---|---|---|
| Start asks a pause | career Race update 0x248D0 at **0x24B7B** (RR 0x25460 at 0x2571C) | racing, [0x4D569C] = -1, [0x753043] = 0: for each pad slot in use (0x4CFE10, 2 x 0x24), Start (0x17AF0) -> **[0x4D56A0] = the slot** |
| the pause itself | game frame 0x16FB0 at 0x1704B (game 0x4A74C0 + 0x2E1E0 / + 0x2E1DC / + 0x2E1E4) | ask taken: **[0x4D569C] = pad** (paused by), sound paused (0x1B5AA0(1)), [+0x706C + 0xB7C] = 1; no sim steps while paused (0x16B90); a paused frame runs 0x17120: the session's pumps 0xFCA70 (the per-peer tail 0x101FF0 among them) and 0xFCCF0, and the flow |
| end of pause | the same, 0x170BA | **[0x4D56A4]** (asked) == [0x4D569C]: unpaused; another pad's ask is dropped |
| to the pause menu | state 0x30's 0x675D0 event 4 / state 0xA8's 0x67910: paused and no end asked -> flow 0xEE66CE78:0x94413EE6 | menu 0x559704 (0x861C0) |
| the menu's choice | flow state's event 5, a2 = the code | **state 0x90** (vt 0x3AC4C0: 0x6B760, base 0x67960): 6 Resume (flow 0x6B01A028), **7 / 8 Retry**, 0xB Quit (0x61FF0, lobby module 0x4D4328), 0x4C / 0x4D sub-menus; then [0x4D56A4] = [0x4D569C]. State 0x30 (vt 0x3AC44C: 0x675D0, base 0x67820; online's 0x2A720 opens the same menu): +0x58 0 -> 0x67650(code): 6 Resume (online's: [0x41218D] = 0), 9 Retire, 0xB Quit, 0x40 0x27120 for a mode whose +0x90 is 6 (none of Race / RR / online) |
| Retry | 0x6B7EB: stage + 0x1BC's vtable +0x18 | the stage's event sequence (0x5FCD0 sets 0x4D5590, vt 0x3A95F0, for any game record start, online's too): **0x2DBC0** back to its first stage, 0x2DC70: stage keys, flow 0x37AAA797:0x94413FA7, **module step [0x4D56D4] = 8** (this race again). The post-race Retry (0x6BAD0 at 0x6BB8E) is the same call. 0x4D5530 (vt 0x3A9E1C, +0x18 0x2D640) is the other sequence (code 8's 0x2D6C0 when its +0x30 is 2) |

Flow states are one-entry handlers of a two-entry vtable (the second is the
base class's handler: 0x675D0 jumps to [vt + 4]). SR7's flow trace gave each
traced state a one-entry table: fixed (two entries, the second the class's).

### The design (coded)

- **Pause**: the host's Start pauses the host the title's way; the host
  tells the guest (EV_PAUSE), whose copy then asks its own pause (its pad,
  [0x4D56A0]) and gets the career's pause and menu. The guest's Start is
  taken back at the flip (before the next frame takes it) and asked of the
  host (EV_ASK_PAUSE): the host pauses as if its own pad asked, then as
  above. Every pause and end of pause starts on the host, so both race
  clocks stop and start one trip apart in the same direction.
- **Resume**: the host's runs as the title's; the host tells the guest
  (EV_RESUME) when the title asks the end of its pause; the guest's menu
  answers Resume through the menu state's own handler (as the menu does).
  The guest's Resume is held (its menu stays) and asked of the host
  (EV_ASK_RESUME); the host's menu answers Resume, then as above.
- **Retry**: the host's only. Its choice is held until the guest acks
  EV_RETRY (2 s at most), then the host's handler runs it; the guest's menu
  answers the same code when it gets it (not paused there: its pause first;
  not in its pause menu 3 s on: state 0x90's handler anyway, the retry's code
  is the stage's sequence, not the menu's). The guest's Retry is not taken.
  A retry counts on both (bo3_pause_attempt): the race-link events' race id
  is (race & 0xFF) | attempt << 8, so the last attempt's late events are old.
- **Quit**: the host's waits for the ack of EV_QUIT the same way, then
  leaves; the guest's pause ends (Resume) so the host-left ending (PR 11)
  runs. A pause the host can no longer end (bo3_res_abandoned) ends on the
  guest the same way. The guest's Quit is its own (it leaves).
- Retire (state 0x30's 9) and the sub-menus are each copy's own.

Log lines: `[PAUSE]`; the flow trace now also logs states 0x90 and 0xA8.

### Test switch and first-run checks

`TAKEDAWN_COOP_TEST_PAUSE=<s>[g][r][x]` (both copies, not in release builds):
s seconds into the race the host's human (g: the guest's) presses Start;
4 s later that human's menu answers Resume (r: the host's answers Retry; x:
the guest's answers Retry 2 s in, not taken, and the host's Resume 4 s in).
Up to twice a process (a Retry races again).

    S1_ENV="TAKEDAWN_COOP_SYNC=1 TAKEDAWN_COOP_TEST_PAUSE=30"  tools/headless/coop/run_pair.sh pz1
    S1_ENV="TAKEDAWN_COOP_SYNC=1 TAKEDAWN_COOP_TEST_PAUSE=30g" tools/headless/coop/run_pair.sh pz2
    S1_ENV="TAKEDAWN_COOP_SYNC=1 TAKEDAWN_COOP_TEST_PAUSE=30r" tools/headless/coop/run_pair.sh pz3
    S1_ENV="TAKEDAWN_COOP_SYNC=1 TAKEDAWN_COOP_TEST_PAUSE=30x" tools/headless/coop/run_pair.sh pz4

Checks (both logs, videos):
1. Which state is the career's pause menu: `[PAUSE] ... flow state 90
   entered` (or 30 / A8), `[SR7] flow state 90 event ...`. The test's choice
   needs it current (`not in a pause menu` otherwise: say which state was).
2. pz1: `paused by -1 -> 0` on both, within one trip; the pause menu on both
   videos, the race frozen on both; `end of pause` and `-1` on both; race
   times on both (coopsync's 5 s line, coopresult's clocks) still agree.
3. While paused: does the other car / do the rivals jump on resume? (the
   records' times vs the session's shared clock 0x5A3A28 while paused); the
   link stays up (SR7 2 s lines: link, silent).
4. pz2: `our Start: a pause asked of the host`, the host's `the guest's
   Start: our pause asked`, then as pz1; the guest's Resume held and asked.
5. pz3: `Retry: event n to the guest`, `answers 7 (the guest has it)`, the
   guest's `answers 7 (the host's word)`, module step 8 on both, both load
   the race again, the online start handshake runs again (SR7 start line),
   `[SYNC] ... the pause and the retry shared (attempt 1)`, rivals again on
   the guest, the race to its end, one result, medals agree.
6. pz4: the guest's `Retry is the host's to pick: not taken`, its menu stays.
7. The menu's own event-5 arguments (`menu choice ... (a1 a3)`): ours are
   0x559704, 0 until a real choice is seen (0x6B760 / 0x675D0 read a2 only).

## Phase 6: pacing (the leading human) and the contact hand-off (code 2026-12-07, not run)

Static reading (PAL text.asm) and code on branch claude/project-thread-njamah,
nothing run. Both only with `TAKEDAWN_COOP_SYNC=1`; both **need a regen**
(new marks in config/pal/patches_coop.json, a new wrapper on 0x112550).

### Pacing: how the title does it

Per frame, each AI car's **0x1066A0** (esi the car, from its update
0x104DF0) picks "its human" into car **+0x1554**: 0 with one human
([0x73A4D0] = 1), else the AI's racer index parity (two-player split
screen). Then:
- **+0x1558** = 2 when the AI is ahead of that human, 3 when behind: the
  title's race order **0x194500**(ecx = human S, edx = AI S; al 1 when edx's
  is ahead: finish order, then lap / node / distance);
- **+0x155C** = clamp((+0x1560[human] - c) * k): the closeness from the
  squared distance, which 0x105F00 fills for the player pool only;
- +0x153E = behind.

The AI's driving reads them (driving state ebx, [ebx+0x7A0] the racer):
0x173930 the speed floor (its human's car speed +0xBC; catch-up speed
0x172FC0 when behind, 0x172E60 when ahead); 0x172790 no catch-up while its
human crashes (+0x18FA); 0x173760 the boost +0x9DC = (1 + closeness) * k
when behind (and a human just behind the AI); Road Rage's spawner 0x25910
places the rivals around their human (README "Road Rage rivals"). Each finds
the human as **0x73A4E0 + 0x27E0 * [car+0x1554]**, the player pool, which
online holds only the local human. So on the host every rival paces the host,
whoever leads. (0x169E70, the AI's choice of a human to fight, also takes
0x73A4E0 with one human; left as it is.)

### Pacing: the change (src/game/coopace.c, host only)

Marks (config/pal/patches_coop.json, appended to patches.json by
port_config.py; tools/region/check.py skips them):

| mark | va | does |
|---|---|---|
| sp_pick | 0x10670B | the leading human: 0x194500 on the two humans' S (host racer 0x73A4E0, guest = racer 1, a network racer), once a frame; a human who has finished no longer counts. Guest leads: +0x1554 = 1 and +0x1564 = squared distance to the guest's car (car +0x204 matrix, +0x30) |
| sp_human | 0x106725 | eax (the human) = the guest's racer when +0x1554 is 1 |
| sp_crash | 0x1727E1 | the same in 0x172790 |
| sp_speed | 0x1739A5 | ecx (the human's car) = the guest's car (racer table 0x64B69C; a network racer has no +0x2440) |
| sp_near | 0x1738A0 | 0x173760's "a human just behind": the guest's racer reads kind 0 |
| rr_human | 0x25971 | Road Rage spawner: ecx = the guest's racer when +0x1554 is 1 |
| rr_car1..3 | 0x25A23, 0x25ADD, 0x25B7B | edx (the human's car) = the guest's car |

`TAKEDAWN_COOP_PACE=0` keeps the title's choice (the host). Log:
`[PACE] host: the rivals pace the guest (leading); frame N` at each change,
`[PACE] host: last race, N rival picks, M on the guest` at the next race.

First-run checks (one short Race, the guest driven ahead, e.g. autopilot on
the guest, nothing on the host):
- `[PACE]` lines flip to the guest when it leads (sync_report places).
- picks > 0: sp_pick fires (0x10670B is a join point: both branches).
- The rivals end near the guest, not the host (positions in the 5 s line).
- No crash in 0x173930 / 0x25910 (the guest's car pointer).
- Road Rage: rivals spawn around the leading human.

### Contact hand-off: what the title does

Car on car: **0x112550**(pair; +0x24 / +0x28 the collision objects, [obj+0xC]
the car). Above the impact threshold, car a crashes (0x10DFD0(0x64AFF8, car,
idx), edi = the pair, esi 0) when **0x39B170[class a * 7 + class b]** says so,
then the same for b. Class **0x10FF20** (0 a car this copy runs, 1 a network
car). Row 1 is all zero: a car crashes only on its owner's copy, against
that copy's (delayed) view of the other car. Two humans live with that. For a
rival and the guest, the host judges against a delayed guest while the guest
saw the contact on time: the plan's "the guest's rams are resolved on the
host against a delayed copy of the guest".

The network car's update **0x10F6A0**, on a new record (+0x1A94): record not
crashed (+0x1A24 0) and the car crashed (+0x210) -> respawn 0x115070, reset
vt+0xC; record crashed and the car not -> **0x10E050** (the title's crash),
then follows the stream (0x10F430).

### Contact hand-off: the change (coopsync.c, `TAKEDAWN_COOP_HANDOFF=1`)

Off by default until runs measure it (`=in,out` sets the distances, default
12 and 30 units).
- **Who judges** the crash of a rival from the guest's car, per rival: the
  host (the owner) normally; the guest while the guest's car is within 12 of
  the rival and the host's is not. The host decides and sends EV_HAND (event
  type 6, the acked events of phase 3) and stops judging at once; back
  (EV_HAND 0) when the guest is beyond 30, or the host within 12, for 0.5 s
  and the rival not in a handed crash; the host judges again once the guest
  has acked it (a few frames where nobody judges, never both).
- **The table entry, per call** (wrapper on 0x112550, this pair only): the
  host reads [rival class][guest class] as 0; the guest reads [proxy class
  (1)][guest class (0)] as [0][0], so the title's own 0x112550 crashes the
  proxy there (0x10DFD0 -> 0x10E050, the judge 0x197730).
- **The crash** goes to the host as EV_CRASH (type 7); the host crashes its AI
  with **0x10DFD0**(0x64AFF8, car, idx), esi 0, edi 0 (a track trigger's way,
  as test_td does). Its records then carry the crash (SR4).
- **The guest keeps its crash** until the host's records show it: after the
  per-peer tail took the proxy's record (bo3_sync_peer_tick), while the record
  says not crashed, its "new" flag +0x1A94 is dropped, so 0x10F6A0 does not
  reset the proxy; at most 1.5 s, then the title's reset (logged).
- **The takedown** for a handed crash is the guest's to judge
  (bo3_sync_takedown: the guest judges its proxy, the host skips its own
  credit for that AI); the verdict travels as phase 3's (type 0, applied by
  0x102B70 with the guest's P). An attacker other than the guest (AI j, the
  host) for a handed crash cannot be expressed through 0x102B70 (both racers
  the host's): logged "neither racer is the other copy's" and dropped.

Log lines: `[SYNC] guest: racer k's contacts with our car judged here
(hand-off)`, `... crashed by the guest's car here (hand-off)`, `[SYNC] host:
racer k crashed as the guest judged it`, `... crash in the host's records`,
`... never came from the host (1.5 s)`.

First-run checks (`S1_ENV="TAKEDAWN_COOP_SYNC=1 TAKEDAWN_COOP_HANDOFF=1"`,
the guest driven into the pack, e.g. TAKEDAWN_COOP_TEST_TD style or the
autopilot):
- hand-offs happen and come back (counts in the log), never both judging.
- A guest ram that wrecks a proxy on the guest wrecks the AI on the host
  within ~RTT; the guest's proxy does not snap back (video), then follows
  the host's crash stream when it comes (a jump is expected there: the two
  crash simulations differ; measure it).
- The guest is credited (banner on the guest, count on both, phase 3's line).
- Takedown parity (plan phase 6): guest vs host takedown rate over 10 races,
  with and without the switch.
Open: 0x113CC0 (a crashed car hitting another, 0x10FF90) and the other table
readers (0x111AB0, 0x1131D0) are not handed off; the crash info the host's
0x10DFD0 gets is none (the guest's pair is not sent), so the host's crash
direction is its own.

## Road Rage like the career (static reading + code, 2026-12-07, not run yet)

Tanguy (2026-12-03): co-op Road Rage plays like the career's timed takedown
mode, not the online team chase. Branch claude/project-thread-nvizch (draft
PR into the phase 5 branch). Read from the PAL text.asm and default.xbe; none
of it has run yet.

### What single player's Road Rage is

- **Launch.** The World Tour event launch **0x5F250** builds the stage
  0x4D48F0: game type (+0x1BC) **0x4D5530, the career's**; mode (+0x1B8)
  0x4D4F48 (Road Rage, event type 7 -> jump table 0x5F62C case 3); rivals
  [0x4D499C] = **3** (Race 1 or 5). The co-op race's stage is the online one
  (type: the online game's), with SR7's mode swap and ctx_set's event record.
- **Start (+0x6C, 0x25FB0).** Each racer +0x16C8 = 1 (one life), AI parked.
  Each human's damage meter +0x16C4 = 1.0 - [0x463E48] * 0.01 (a career
  handicap). Targets 0x3C87D4..DC = stagehed +0x3A8 / +0x3A4 / +0x3A0, **only
  when [0x73A4D0] (humans) is 1**. For each human, **only when the stage's type
  is 0x4D5530**: targets pointer +0x1150 = 0x3C87D4 and **time limit +0x13A0 =
  180.0 s** (0x3B1D24); +0x6C[i] = 4.
- **During.** Contacts (+0x64 0x25E70) and crashes (+0x4C 0x25C60) take
  damage through +0x100 (0x23D30, rates at 0x4D5BF0). A crash with the meter
  at 0, or an AI takedown of the human with the meter under 0.3 (0x25F30),
  runs 0x261C0 on the human: its life goes, the race ends **end 4 (no medal
  yet, +0x1144 == 4) or end 5 (with one)**. Takedowns of rivals: +0x113C, and
  with targets the medal step +0x1144 (0 bronze, 1 silver, 2 gold, 4 none),
  points (0x3F7860) and the banner 0x19A1B0. The racer's score update
  (0x1938F0) ends a human **end 2 when its clock passes +0x13A0** (not for a
  network racer). The lap counter (0x194900) ends one **end 1 at its lap
  target +0x1394**, which the racer setup (0x18D4AC) takes from the stage's
  vtable +0x18 (online: the game's laps, 0x4D4E54); a target <= 0 never ends.
- **HUD.** 0x140490: when the stage's mode is 0x4D4F48, a countdown of
  human 0's +0x13A0 - its clock (0x141C40); 0x4FC3F beeps the last 5 s.
- **Update (0x25460).** Racing while some human i < [0x73A4D0] has not
  finished (+0x134C != 3), with 0x23EF0 (damage looks) and the spawner +0x10C
  every frame; all done: state 3, the game type's +0x1C, results 0x62170.
- **Results.** 0x62170 case 3 (mode +0x30 = 3): [0x5A3A69] set -> 0x61780
  (online Road Rage); else 0x61980: with +0xD0 (0x61FF0: stage type is the
  career's) the **medal from RS + 0x74** (the frozen +0x1144: 0 -> +0xC4 2,
  1 -> 1, 2 -> 0, else none) and its line (0x332..0x335); without, the online
  record table (0x337 / 0x338) and no medal.

### What co-op does today, and what this branch changes

| | single player | co-op today | this branch |
|---|---|---|---|
| G1 targets, medal steps, banners | from the start (career type) | none (+0x1150 0) | **the start (+0x6C) runs with the stage's type = 0x4D5530 for that call** (coopsr7.c slot_call; it compares, calls nothing through it) |
| G1 time limit 180 s, HUD countdown | yes | none (+0x13A0 = -1: the HUD counts from -1) | same fix |
| G2 laps | stage +0x18 of the career's stage (to read: RRWATCH in single player) | the online game's laps: the Road Rage ends at the last lap (p1gate5) | open: answer the career's value once known |
| G3 medal | 0x61980 from RS + 0x74 | coopwt's own count against stagehed | **coopwt takes the title's +0x1144** (0 bronze, 1 silver, 2 gold); results screen still the online filler (open, G3b) |
| G4 two humans | (split screen: waits for both) | each copy's update ends at its own human's end: on the host the spawner stops while the guest still races | open: needs [0x73A4D0] in co-op |
| G5 rivals' human | 1 human: all rivals ahead of it | all ahead of the host (AI vehicle +0x1554 = 0) | open: Tanguy's call (split between both humans, as the title's two-human spawner does: 5 s per pair) |
| G6 damage handicap | [0x463E48] of the career | whatever the global holds | to read |

Switches: `TAKEDAWN_COOP_RRWATCH=1` (tests, offline too: cooptrace.c, one
`[RRWATCH]` line per state / finish change and every 5 s with all of the
above), `TAKEDAWN_COOP_RR_CAREER=0` (development builds: the start with the
online type, to compare). Log: `[SR7] road rage start as the career's (...)`,
coopwt `finished (end e): n takedowns, the career's medal step s (...)`.
No new wrapper: no regen.

### Runs (cachyos3 thread)

1. `rrsp`, one copy, single player World Tour Road Rage (event 2), autopilot,
   `TAKEDAWN_COOP_RRWATCH=1`, to its end. Read: type 004d5530, humans 1,
   targets, limit 180, **laps (G2)**, handicap, each AI's human; the end
   (wreck 4/5 or time 2) and the medal step.
2. `rrc1`, two copies, a co-op Road Rage (`TAKEDAWN_COOP_PICK=2`), no
   `TAKEDAWN_COOP_LAPS`, `TAKEDAWN_COOP_RRWATCH=1` on both, to the end. Pass:
   `[SR7] road rage start as the career's` on both with targets != 0 and limit
   180; the HUD countdown from 3:00 on both videos; the medal banners as
   takedowns reach the targets; each human ends by wreck or at 3:00 (not at a
   lap); `finished (end e) ... medal step` matches the takedowns vs targets;
   both saves get the team medal (peek.sh). Note humans / laps / each AI's
   human on each copy for G2, G4, G5.
3. `rrc0`: the same with `TAKEDAWN_COOP_RR_CAREER=0` on both, only if rrc1
   fails, to set the two side by side.

### Run rrc1 (2026-12-07) and step 2 (code, not run)

rrc1 (two copies, event 2, RRWATCH): humans 1 on both, host ai 3 (the
event's), limit 180 and laps 3 from the start, targets **0 0 0**; host out by
wreck (end 5) at 128 s with 1 takedown, guest out of time (end 2) at ~182 s;
no 3:00 countdown on either HUD; the host's results the online Road Rage's
(lobby countdown, online table); the host's medal sent alone ("never came"),
then the host made the next game while the guest raced (guest: "host left").

Step 2 (coopsr7.c, coopwt.c, coopresult.c, recomp_manual_pal.c; **needs
regen**: a wrapper on 0x61780):
- **Targets.** The track's load puts the online track's stagehed record back
  at [0x735834] after ctx_set, so 0x25FB0 read zeros (Score::Finish 0x1989A0
  reads it too). At the Road Rage start the event's record (s_data_buf) goes
  back in. Log `road rage start: event data a -> b (... targets g/s/b)`.
- **The career's game type for the whole Road Rage** (type_career), from the
  HUD's query (+0x34, once at 0x7247F: 0x25D40 answers 9 for the career with
  one human, 2 for the online type) or the start, until restore() (the
  career's results are over). Readers in the race: the start, the HUD
  (0x571F0 takedowns to the next medal, 0x731F0), 0x61FF0 (+0xD0), the
  finish's type +0x1C (career 0x2D670: nothing for event type 7), the pause
  menu's title (0x861C0, through 0x67820; check with PR 15). The net code
  never reads +0x1BC.
- **Results.** 0x62170 case 3 takes the online filler 0x61780 whenever the
  session is online ([0x5A3A69]); the wrapper runs single player's 0x61980 in
  its place in a co-op career Road Rage: the career's lines and the medal from
  RS + 0x74. Log `road rage results: the career's filler ...`.
- **Two humans** (the title's rule: 0x25460 races on while some human is
  in). When our human is out and the partner's racer here is not
  (bo3_res_partner_racing), the career update is held and its racing frame
  runs instead: 0x277F0, 0x23EF0, the spawner +0x10C, each racer's 0x1938F0,
  the session tick; state 3 / results / medal when both are out. coopwt sends
  its medal only then. A host gone mid-race: no medal (as phase 4).
- The guest's finish clock FLT_MAX after an end 2: the title's own finish; a
  Road Rage's results show no time. Left as is.

Run `rrc2` (cachyos3, after regen): as rrc1 (`TAKEDAWN_COOP_PICK=2`,
`TAKEDAWN_COOP_RRWATCH=1` both, to the end). Pass: `event data ... targets
5/3/1` and `targets 1 3 5` (0x3C87D4..DC) on both; a 3:00 countdown on both
HUDs; the first out logs `our human is out ... the partner still races` and
its rivals keep spawning for the partner (RRWATCH ai lines) until the partner
is out; then both `road rage results: the career's filler` with the career's
medal line on both screens; `finished (end e) ... medal step` on both, team
medal in both saves (peek.sh), no "never came", no "host left". If the HUD
or the pause menu looks wrong, note it with a frame.

### Run rrc2 (2026-12-07) and step 3 (code, not run)

rrc2 passed: targets 5/3/1 (`targets 1 3 5` at 0x3C87D4), the TEMPS 3:00
countdown on both HUDs, the career's medal card at the next intro, the
two-human hold on the host, the career's filler on both, both medals in, no
"never came". The start line twice per race is the title's: the load calls
+0x6C twice (flows 18 -> 30 -> 18 -> 30, both from 0x16AE5); the type and
the event record go in once. Two faults, step 3 (**needs regen**, a wrapper
on 0x571F0):
- **ACCES AU LOBBY DANS 0 SEC on the host's HUD while racing.** The HUD's
  message picker 0x571F0, online, reads the stage's mode + 0x5C as the online
  object's lobby flag (0x57C4D) and counts down. With the career object as the
  mode, +0x5C is the low byte of Road Rage's spawn timer for racer 3 (+0x50[3],
  0x25910): non-zero once rivals spawn, so the host only (the guest runs no
  spawner). The wrapper gives the call the online object's byte, then puts the
  timer back. (+0x5D, the go-on byte, is read the same way by the online
  results pages 0x88190 / 0x8A980, which run after the post-race puts the
  online object back.)
- **The results screen stayed the online table** although 0x61980 ran: the
  lines are the filler's, the layout follows the online flags 0x61FF0 copied
  in (+0xD6, +0xD3 from [0x5A3A69]). In a co-op career Road Rage the filler
  wrapper clears them, as single player has them. Log: `online flags +D6 1 +D3
  1 cleared`. The co-op Race goes through the same table: same change to do
  for it once this passes.

Run `rrc3` (after regen): as rrc2. Pass: no lobby countdown on either HUD
while racing; both results screens single player's Road Rage page (the
career's lines, the medal, no online table), then the online post-race (stay
together) as before; medals as rrc2. A run with a takedown or two (or
`TAKEDAWN_COOP_TEST_TD` on a rival) would show the in-race medal banners.

### rrc3: medal order fixed (step 4)

rrc3 gave gold for one takedown (targets gold 5, silver 3, bronze 1). The
title's step at car +0x1144 (frozen into RS + 0x74) counts up, not down:
Score::Finish 0x1989A0 writes 2 for takedowns >= rec+0x3A0 (gold 5),
1 for >= +0x3A4 (silver 3), 0 for >= +0x3A8 (bronze 1), else 4. The single
player's filler 0x61980 agrees: RS+0x74 2 -> text 0x332, +0xC 1, +0xC4 0,
the same marks the Race filler 0x615D0 gives first place; 0 -> 0x334,
+0xC4 2 (third). So 0 bronze, 1 silver, 2 gold, 4 none. coopwt's mapping
was reversed; fixed. The title's own results page was already right.
rrc3's test saves hold a wrong gold for that event: throw them away.

Run rrc5: same as rrc3 (1 host takedown) -> both copies log medal 1
(bronze), team bronze, bronze on the results page. Then TEST_TD=20 run
reaching 5+ -> gold.
