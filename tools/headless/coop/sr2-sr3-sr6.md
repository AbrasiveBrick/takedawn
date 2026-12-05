# Synced rivals: SR2, SR3, SR6 from the code (PAL, static, 2026-12-05)

Static reading only (build/xr-pal/disasm/asm/text.asm and gen.pal), no run
yet. Builds on "SR2 (receive path), static reading" in README.md. Every
address is PAL (Fr/De/It). "Verify" marks what a run has to confirm.

## The objects (one race)

World = 0x60ED10 (static). Three driver ("car") classes share a base of
~0x19C0 bytes; the racer list holds drivers, each driver has a vehicle
(the physics body).

| kind (+0x1920) | driver pool | count | vehicle pool (mgr = 0x110780's ebx) | driver -> vehicle | vehicle -> driver |
|---|---|---|---|---|---|
| 0 player (CB3PlayerCar) | world+0x12B7D0, 2 x 0x27E0 (0x73A4E0) | world+0x12B7C0 (0x73A4D0) | mgr+0x1CB80, 2 x 0x4AD0 | +0x2440 | +0x1580 |
| 1 AI | world+0x130790, 5 x 0x2470 (0x73F4A0) | world+0x12B7C4 (0x73A4D4) | mgr+0x26120, 5 x 0x1580 | +0x2440 | +0x13F4 |
| 2 network | world+0x13BDC0, 5 x 0x1AB0 (0x74AAD0) | world+0x12B7C8 (0x73A4D8) | mgr+0x2CCA0, 5 x 0x1560 | P+0x6F4 (via P) | +0x1550 (and +0x13F4) |

- Racer list world+0x12B7A8 (0x73A4B8), 6 slots, count world+0x12B79C
  (0x73A4AC); driver +0x19BC = its racer index. Racer table 0x64B69C
  (0x30 a racer, [+0] = the vehicle). +0x1920 is the kind: 0x50590 (race
  leader), 0x104600, 0x18DA90 and 0x1AA400 branch on it.
- World init sub_001A9C30 sets the class vtables: 0x3B14F8 player,
  0x3B1494 AI, 0x3B1470 network (5 slots each).
- sub_001AAFB0 (our bo3_coop_racers wraps it): online it lists the network
  players 0x572C98[k] (k < 0x572CB8) in order: null = the local player
  (player pool), else the next network driver. So racer index = network
  player index.
- sub_0001AA30 (stage setup, state 1): for each network player P:
  P+0x6F0 = its network driver, driver+0x1A98 = P (skipped when the mode's
  +0x94 == 3).
- sub_00110780 (from 0x1AA400, the race setup): builds the vehicles from
  the three counts; for each network driver d it writes
  `[0x572C98 + 4 * d+0x19BC] + 0x6F4 = vehicle`. A network driver whose
  index has no network player writes to address 0x6F4 (null + 0x6F4).
- Names: 0x1AA400 fills driver+0x1984 (16 bytes) by kind: player = the
  profile, AI = the event's roster (0x4D564C, index = AI number), network
  = P->vtable[+8] (P via +0x1A98).

## SR2 additions (the per-peer path)

- Message table: sub_00101030 registers P's slots with the session
  0x572C90 via sub_001B7460: type 8 = the car state, 0x240 bytes, tx
  P+0x6F8, rx P+0x938. sub_001B76F0 sets the length to send (48, or 48 +
  22 x n with crash cars).
- Per frame, per peer: session 0xFCA70 -> sub_00101FF0(P): needs P+0x5D4,
  !P+0x5D5, P+0x6F4, [0x5A3A70] != -1; then 0x100F10 (the car record),
  0x101260 (queued messages) -> 0x101AF0, 0x1013E0, 0x101D10, then the
  **silent check**: more than 180 frames (0xB4, sub_000FC1C0 against P+0x4D84)
  without a record sets P+0x4D8C = 1, saves driver+0x179C in P+0x4D80 and
  sets driver+0x179C = 2; a record clears it and restores +0x179C. Only
  P+0x6F0 (one driver) gets this.
- 0x100F10 -> 0x100E60 (frame offset average P+0x5E0, samples P+0x5E8,
  [0x3EC0E4] of them), 0x1011E0 (crash records queued at P+0x176C, 16 x
  0x240, index P+0x3B6C), 0x101610 (apply, below).
- 0x101610 writes the driver: +0x19C0 matrix, +0x1A00 velocity, +0x1A10
  angular velocity, +0x1A20..22 the 3 control bytes, +0x1A24 crashed,
  +0x1A25, +0x1A26, +0x1A28 (vehicle+0x1524 state), +0x1A94/95 "new",
  +0x1A96 sequence gap, +0x11EE (boost: 0x1A22 & 8), speed byte x
  [0x3B19CC] -> +0x16C4 (mode class 0/1). Then 0x102B70(P, state): the
  event bytes (+0x17 vehicle vtable+0x20, +0x18 the crash camera,
  +0x19 a takedown counter) with a 5-frame hold P+0x4DA4.
- The crash variant: 0x101AF0, while the remote is crashed (driver+0x1A24,
  rec+0x2C & 4, vehicle+0x210), reads rec+0x2B extra 22-byte records
  (0x101850 / 0x1039C0) for the traffic cars in the crash (object handles
  0x62642C, type 4) and 0x101480 re-applies the queued crash state.
  The sender side is 0x102400 from 0x102612: cars of 0x7321A0 (count
  0x7322AC) owned by this side (+0x242B), encoder 0x1042B0 / 0x1034B0, up to
  8 or 24 (0x173D0(0x4A74C0)). This is SR4's material (the title already
  carries crash traffic).

### The 48-byte record, sender side (0x102400 -> builder 0x103CB0)

`0x103CB0(eax = matrix, out, vel, angvel, ctl3, state, seq)`, ret 24. It is
pure: it reads only its arguments and the world bounds (0x753070/0x753080,
0x40A530/0x40A540, clamps 0x5A3BF0/0x5A3C50 and 0x5A3C20/0x5A3C30). The
caller is what ties it to the local player:

| argument | 0x102400 passes | record |
|---|---|---|
| eax matrix (rows + position +0x30) | 0x73A4F0 = player car 1 + 0x10 (hard-coded) | +0x10..0x12 orientation, +0x14/16/18 position |
| vel | vehicle+0xB0 | +0x1A..0x1E |
| angvel | vehicle+0xD0 (0xFFFB0) | +0x20..0x24 |
| ctl3 (3 bytes) | 0x73C954 = player car 1 + 0x2474 | +0x28..0x2A |
| state +0x00 | [P+0x6F0]+0x19BC (the peer's own racer index, skipped by 0x104600) | +0x2D (with +0x1C/+0x20) |
| state +0x04 | driver+0x16C4 x [0x3B19E4] (speed) | +0x13 |
| state +0x08 | driver+0x1172 -> 1, +0x1171 -> 2 (mode class 1) | +0x2E |
| state +0x0C | P+0x4D9C | +0x2F |
| state +0x10 | vehicle+0x1524 (== 1 -> bit 2, == 2 -> bit 1) | +0x2C |
| state +0x14/15/16 | vehicle+0x210 (crashed), +0x1528, +0x1446 | +0x2C bits 4, 8, 0x10 |
| state +0x17/18/19 | P+0x4D99, +0x4D9A, +0x4D9B (event outbox) | +0x2C 0x20, 0x40; +0x2D 0x80 |
| state +0x1A | [0x73BE88] == 0 | +0x2C 0x80 |
| state +0x1C/+0x20 | P+0x4D8D[6], P+0x4D93[6] (per-racer event bits, 0x104600) | +0x2D |
| seq | 0x102300's frame stamp | +0x26 |

The vehicle is [0x64B69C + 0x30 x [0x73BE9C]]. After the send 0x102B20
clears P's event outbox (or counts P+0x4DA0 down).

The 3 control bytes: the player vehicle packs them into its driver
(vehicle+0x1580 -> +0x2474) in sub_001182F0 (0x1185D7..): byte 0 = throttle
(vehicle+0x1414 x [0x3B2144], 5 bits) | brake (+0x1404 x [0x3B1A28]) << 5;
byte 1 = steer (+0x1408 x [0x3B1A2C], signed); byte 2 = buttons (& 8 boost,
& 0x10). The network vehicle unpacks them in sub_0010F9D0 into the same
vehicle fields (+0x1414, +0x1404, +0x1408, +0x13FC).

## SR3: a spare network driver shown by the title's own code

**Reading: yes, without a network player of its own for the display.**
The network vehicle's step sub_0010F6A0 (no direct caller: the network
vehicle's vtable) reads only its driver (vehicle+0x1550: +0x1A20..0x1AA0,
+0x19C0, +0x1A50) and one byte of P, P+0x4D8C (silent -> vehicle+0x20E),
through driver+0x1A98. It places the car from the received pose
(0x10F220, 0x10F430 / 0x10F530 prediction, 0x10F3B0), runs the real
physics 0x11C1B0 while near (driver+0x1AA0), and the crash path
(0x115070, vtable+0xC, 0x11FBF0, 0x120820). The driver's update is the
shared racer update 0x18DA90 (laps, progress; a network driver skips the
respawn, +0x1920 == 2). Nothing else per frame needs P.

What needs P is the **setup** and the **receive**:
1. 0x110780 indexes 0x572C98 by racer index (above).
2. 0x101610 / 0x100F10 / 0x102B70 take P (esi/ecx) and reach the driver
   through P+0x6F0 / P+0x6F4.
3. The silent check (0x101FF0) only drives P+0x6F0.
4. Names (kind 2 -> P->GetName) and the leader (0x50590: kind 2 + P+0x4D8C).

Proposal (no substitute of ours for any title step):
- **Guest race setup** (bo3_coop_racers, guest only): build the title's list
  (local + host), then append network drivers 1..4 (0x74AAD0 + k x 0x1AB0
  past the host's) with +0x19BC = 2..5, count world+0x12B7C8 += 4 (so
  0x110780 builds their vehicles) and the racer count to 6.
- **One receive record per proxy** ("Pp", a copy of the host's P made at
  setup: P_host's bytes, then rx/state reset: +0x938 bit 0 = 0, +0x5DC =
  -1, +0x3B6C = 0, +0x4D70 = 0, +0x4DA4 = 0; +0x6F0 = the proxy driver).
  Put Pp in 0x572C98[2..5] **without** raising 0x572CB8, so 0x110780 sets
  Pp+0x6F4 itself and the session's peer loops never see them.
- **Bind to the host** (DECISION 2026-12-04 16:05): proxy driver+0x1A98 =
  P_host, so the title's vehicle step and leader code follow the host's
  silent flag. Open: the silent check's +0x179C = 2 is only applied to
  P_host+0x6F0; the proxies need the same (a run shows what +0x179C = 2
  does; if it matters, call the title's own block per proxy from the
  0x101FF0 hook).
- **Feed**: per received AI record (SR1's TKAI carriage), write the 48
  bytes to Pp+0x938, set bit 0, call sub_00100F10(ecx = Pp, eax = seq):
  the title's own sequence check, timing, crash queue, decode and apply.
- **Names**: after 0x1AA400, write each proxy's +0x1984 by the AI path
  (0x4D564C roster, sub_001A9BF0) so the event's own rival names show.

Spike SR3 run (for the runs thread): host sends nothing new. Guest only:
TAKEDAWN_COOP_SR3=1 builds the 4 proxies as above and feeds proxy 1 with
the **host's own** record (copy each record 0x100F10 accepts for P_host into
Pp1 with the same seq). Pass: proxy 1 is drawn and moves exactly on the
host's car (same pose each frame, both on the guest's screen), its vehicle
switches to physics when near (+0x1AA0), no write at 0x6F4 (watch), the
host's own car unaffected; when the host goes quiet both freeze together.
Video both copies as usual.

## SR6: the title's builder on an AI car

**Reading: yes.** 0x103CB0 is pure; every input has an AI equivalent at the
same offset, except the 3 control bytes:

| input | player (0x102400) | AI rival k on the host |
|---|---|---|
| matrix | 0x73A4F0 (driver+0x10) | AI driver+0x10 (verify the AI keeps it there; hirefresh reads +0x204) |
| vel / angvel | vehicle+0xB0 / +0xD0 | AI vehicle (driver+0x2440) +0xB0 / +0xD0 |
| speed, class-1 flags | driver+0x16C4, +0x1172/+0x1171 | same offsets (base class) |
| vehicle state bytes | vehicle+0x1524, +0x210, +0x1528, +0x1446 | same (the AI vehicle methods 0x104DF0..0x105670 write the same fields) |
| ctl3 | driver+0x2474 (player car only) | none: the AI driver is 0x2470 bytes. Pack from the AI vehicle's +0x1414/+0x1404/+0x1408/+0x13FC with 0x1185D7's formula and constants |
| events (P outbox) | P+0x4D99..9C, +0x4D8D/+0x4D93 | per-AI outboxes (SR4/SR5: the title's own events for AI crashes and takedowns) |
| seq | 0x102300(P) | the same stamp as the host's own record that frame |

Proposal: a hook at the end of 0x102400's body (after 0x1B76F0, the host
only) builds 4 more records with 0x103CB0, one per AI, into SR1's TKAI
datagram, same seq as the host's record. The guest feeds them per SR3.
The pack of the 3 control bytes is the one piece we write ourselves (the
title only packs for a player vehicle); it uses the title's fields and
constants. Alternative if that is unwelcome: run each rival as a player
car driven by the title's AI (CB3PlayerCar +0x27D8, see autopilot.c), so
sub_001182F0 packs them itself; that changes the rivals' class, so not
recommended.

Spike SR6 run (runs thread, after SR1 is in): host builds the 4 AI records
each send and also decodes them locally with 0x104310 into a scratch
driver, logging the pose error against the AI car (should be the
quantisation only: position u16 over the world bounds, 8.7 velocities).
Then with SR3's guest side: the 4 proxies follow the host's AI. Pass: the
guest's 4 rivals on the host's path (cars.py distance under a car length
when near), steering and boost visible, crash flag set when the host's AI
crashes (the crash itself is SR4).

## Open, for the runs

- AI driver +0x10 as its matrix (SR6 table).
- What driver+0x179C = 2 does on silence, and whether proxies need it.
- 0x1AA400 runs before or after bo3_coop_racers' list: when to write names.
- Whether anything iterates 0x572C98 past 0x572CB8 (none found).
- P's size (the highest field read is +0x4DA4); copy 0x4DB0 bytes until
  the allocation is found.
