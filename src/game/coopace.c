/*
 * coopace.c - World Tour co-op with synced rivals (plan phase 6, pacing):
 * the rivals' rubber band follows the LEADING human (Tanguy, 2026-12-04),
 * through the title's own pacing code. PAL; on the host only, behind
 * TAKEDAWN_COOP_SYNC=1 (TAKEDAWN_COOP_PACE=0 leaves the title's choice).
 *
 * How the title paces its AI (static reading, README "Phase 6: pacing"):
 * every frame each AI car's 0x1066A0 (from the car update 0x104DF0) picks
 * "its human" into car +0x1554 (racer 0 with one human; with two, the AI's
 * racer index parity), then +0x1558 = 2 when the AI is ahead of that human
 * or 3 when behind (the title's race order 0x194500), +0x155C the closeness
 * factor from the squared distance car +0x1560[human]. The AI's driving
 * reads them: 0x173930 the speed floor (its human's car speed +0xBC) or the
 * catch-up speed 0x172FC0 when behind, 0x172790 no catch-up while its human
 * is crashing (+0x18FA), 0x173760 the boost when behind (+0x9DC), and Road
 * Rage's spawner 0x25910 places the rivals 30 nodes ahead of / behind their
 * human. Each finds the human as 0x73A4E0 + 0x27E0 * [car + 0x1554]: the
 * player pool, which online holds the local human only ([0x73A4D0] = 1). So
 * on the host every rival paces the host's car, whoever leads.
 *
 * What we change, with marks (config/pal/patches_coop.json): the title's
 * pick at 0x10670B takes the leading human (the title's own 0x194500 on the
 * two humans' score objects; a human who has finished no longer counts);
 * where the title then turns +0x1554 into the human (and that human's car),
 * the guest's network racer (and its car) is taken when +0x1554 is 1. The
 * squared distance to the guest, which 0x105F00 only computes for the player
 * pool, is put in +0x1564 the same way (car matrix +0x204, position +0x30).
 * 0x173760's "a human just behind the AI" also counts the guest (kind 2 read
 * as 0 for the guest's racer only).
 *
 * The guest needs nothing: its rivals are the host's, streamed (coopsync.c).
 */
#include "coopwt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform/recomp_patch.h"
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#define PACE_BUILT BO3_COOPWT_AVAILABLE

#if PACE_BUILT
extern int bo3_sync_on(void);
extern int bo3_sync_role(void);     /* 1 host, 2 guest, 0 none (this race) */
extern void sub_00194500(void);     /* the race order: al = 1 when edx's score object is ahead of ecx's */

#define RACERS    0x0073A4B8u
#define NRACERS   0x0073A4ACu
#define PLAYER0   0x0073A4E0u       /* the player pool's first racer (the host's own) */
#define CARS      0x0064B69Cu       /* racer table: [+0x30 * idx] = the car */
#define FRAME     0x004A20A4u
#define GUEST     1                 /* racer index of the guest's car, on both copies */

static int s_on = -1;
static uint32_t s_frame = 0xFFFFFFFFu;
static int s_leader;                /* this frame's: 0 the host, 1 the guest */
static int s_leader_logged = -1;
static long s_picks, s_guest_picks;

static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }

static float rdf(uint32_t va)
{
    uint32_t u = MEM32(va);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static void wrf(uint32_t va, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    MEM32(va) = u;
}

static int active(void)
{
    if (s_on < 0) {
        const char *e = getenv("TAKEDAWN_COOP_PACE");
        s_on = !(e && *e == '0');
    }
    return s_on && bo3_sync_on() && bo3_sync_role() == 1;
}

/* the guest's network racer and its car on the host, or 0 */
static uint32_t guest_racer(void)
{
    uint32_t r;
    if (MEM32(NRACERS) <= GUEST)
        return 0;
    r = MEM32(RACERS + 4u * GUEST);
    return ok_va(r) && MEM32(r + 0x1920u) == 2u ? r : 0;
}

static uint32_t guest_car(void)
{
    uint32_t c = MEM32(CARS + 0x30u * GUEST);
    return guest_racer() && ok_va(c) ? c : 0;
}

static int finished(uint32_t racer) { return MEM32(racer + 0x134Cu) == 3u; }

/* the leading human, once a frame: the title's own order (0x194500, as
 * 0x1066A0 uses it) on the two humans' score objects (racer + 0x10D0) */
static int leader(void)
{
    uint32_t g = guest_racer(), f = MEM32(FRAME);
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    int ahead;
    if (f == s_frame)
        return s_leader;
    s_frame = f;
    if (!g) {
        s_leader = 0;
        return 0;
    }
    if (finished(g) != finished(PLAYER0)) {
        s_leader = finished(PLAYER0) ? 1 : 0;   /* the one still racing */
    } else {
        PUSH32(g_esp, 0u);
        g_ecx = PLAYER0 + 0x10D0u;
        g_edx = g + 0x10D0u;
        sub_00194500();
        ahead = (int)(g_eax & 0xFFu);
        g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
        s_leader = ahead ? 1 : 0;
    }
    if (s_leader != s_leader_logged) {
        xnet_hle_log("[PACE] host: the rivals pace the %s (leading%s); frame %u", s_leader ? "guest" : "host",
                     finished(s_leader ? PLAYER0 : g) ? ", the other has finished" : "", f);
        s_leader_logged = s_leader;
    }
    return s_leader;
}

/* sp_pick, 0x10670B in 0x1066A0 (esi the AI's car, +0x1554 just stored):
 * the leading human, and the squared distance to the guest in +0x1564 */
static void sp_pick(void)
{
    uint32_t car = g_esi, gc, m, gm;
    float dx, dy, dz;
    if (!active() || !ok_va(car) || !ok_va(MEM32(car + 0x13F4u)) || MEM32(MEM32(car + 0x13F4u) + 0x1920u) != 1u)
        return;
    s_picks++;
    if (!leader() || !(gc = guest_car()))
        return;
    m = MEM32(car + 0x204u);
    gm = MEM32(gc + 0x204u);
    if (!ok_va(m) || !ok_va(gm))
        return;
    dx = rdf(gm + 0x30u) - rdf(m + 0x30u);
    dy = rdf(gm + 0x34u) - rdf(m + 0x34u);
    dz = rdf(gm + 0x38u) - rdf(m + 0x38u);
    wrf(car + 0x1564u, dx * dx + dy * dy + dz * dz);
    MEM8(car + 0x1554u) = GUEST;
    s_guest_picks++;
}

/* the human from +0x1554: the guest's racer for 1 */
static int targets_guest(uint32_t car) { return ok_va(car) && MEM8(car + 0x1554u) == GUEST && active(); }

/* sp_human, 0x106725 in 0x1066A0: eax the human (esi the AI's car) */
static void sp_human(void)
{
    uint32_t g;
    if (targets_guest(g_esi) && (g = guest_racer()))
        g_eax = g;
}

/* sp_crash, 0x1727E1 in 0x172790: eax the human, ecx the AI's car */
static void sp_crash(void)
{
    uint32_t g;
    if (targets_guest(g_ecx) && (g = guest_racer()))
        g_eax = g;
}

/* sp_speed, 0x1739A5 in 0x173930: ecx the human's car (ebx the AI's
 * driving state, +0x7A0 its racer, racer +0x2440 its car) */
static void sp_speed(void)
{
    uint32_t r = MEM32(g_ebx + 0x7A0u), g;
    if (ok_va(r) && targets_guest(MEM32(r + 0x2440u)) && (g = guest_car()))
        g_ecx = g;
}

/* sp_near, 0x1738A0 in 0x173760: ecx racer esi's kind; the guest is a human */
static void sp_near(void)
{
    if (g_ecx == 2u && g_esi && g_esi == guest_racer() && active())
        g_ecx = 0;
}

/* Road Rage's spawner 0x25910 (edi = the AI racer + 0x2440, [edi] its car):
 * rr_human 0x25971, ecx the human; rr_car1..3 0x25A23 / 0x25ADD / 0x25B7B,
 * edx the human's car (ecx the human) */
static void rr_human(void)
{
    uint32_t g;
    if (ok_va(g_edi) && targets_guest(MEM32(g_edi)) && (g = guest_racer()))
        g_ecx = g;
}

static void rr_car(void)
{
    uint32_t g;
    if (g_ecx && g_ecx == guest_racer() && active() && (g = guest_car()))
        g_edx = g;
}

/* coopsync.c, at each race's start on the host */
void bo3_pace_start(void)
{
    static int marks;
    if (!marks) {
        recomp_patch_on_mark("sp_pick", sp_pick);
        recomp_patch_on_mark("sp_human", sp_human);
        recomp_patch_on_mark("sp_crash", sp_crash);
        recomp_patch_on_mark("sp_speed", sp_speed);
        recomp_patch_on_mark("sp_near", sp_near);
        recomp_patch_on_mark("rr_human", rr_human);
        recomp_patch_on_mark("rr_car1", rr_car);
        recomp_patch_on_mark("rr_car2", rr_car);
        recomp_patch_on_mark("rr_car3", rr_car);
        marks = 1;
    }
    if (s_picks)
        xnet_hle_log("[PACE] host: last race, %ld rival picks, %ld on the guest", s_picks, s_guest_picks);
    s_frame = 0xFFFFFFFFu;
    s_leader = 0;
    s_leader_logged = -1;
    s_picks = s_guest_picks = 0;
    if (active())
        xnet_hle_log("[PACE] host: the rivals pace the leading human (TAKEDAWN_COOP_PACE=0: the host only, as the title)");
}
#else
void bo3_pace_start(void) {}
#endif
