/*
 * coopsr3.c - spike SR3 (synced rivals plan): a spare network driver shown
 * by the title's own code, fed the other player's own car records (a twin).
 * Test switch TAKEDAWN_COOP_SR3=1, PAL, not in release builds. Notes:
 * tools/headless/coop/sr2-sr3-sr6.md, "SR3"; results in README.md "SR3".
 *
 * At the racers' setup (bo3_coop_racers, after the title's list): one more
 * network driver from the pool (world + 0x13BDC0 + n x 0x1AB0), +0x19BC its
 * racer index, the network count and the racer count one up. Its receive
 * record Pp is a copy of the other player's P (the title's heap), reset, at
 * 0x572C98[its racer index] without raising 0x572CB8 (so 0x110780 gives it
 * its vehicle and the session's loops never see it); driver + 0x1A98 = the
 * real P (the vehicle step follows the real player's silence).
 * Each record the title takes for P (sub_00100F10, ecx = P, eax = the
 * sequence; wrapped) is copied into Pp + 0x938 with its x moved by
 * TAKEDAWN_COOP_SR3_DX quantized steps (default 60) and taken by the same
 * function for Pp.
 */
#include "coopwt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#if BO3_COOPWT_AVAILABLE && !defined(BO3_RELEASE_BUILD)
#define SR3_BUILT 1
#else
#define SR3_BUILT 0
#endif

extern void BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)(void);   /* the title heap's alloc */

#define PEERS     0x00572C98u
#define NPEERS    0x00572CB8u
#define P_SIZE    0x4DB0u
#define P_REC     0x938u
#define REC_LEN   0x30u

static int s_on = -1, s_dx = 60;
static uint32_t s_pp, s_preal, s_drv, s_slot = 0xFFFFFFFFu, s_world;
static unsigned long s_fed, s_real;

static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }

static int on(void)
{
    if (s_on < 0) {
        const char *e = SR3_BUILT ? getenv("TAKEDAWN_COOP_SR3") : NULL;
        s_on = e && *e && *e != '0';
        e = getenv("TAKEDAWN_COOP_SR3_DX");
        if (e)
            s_dx = atoi(e);
    }
    return s_on;
}

static uint32_t title_alloc(uint32_t size)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, p;
    PUSH32(g_esp, 0x33525354u);     /* "TSR3" */
    PUSH32(g_esp, size);
    PUSH32(g_esp, 0);
    BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)();
    p = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp;
    return p;
}

/* bo3_coop_racers, after the title's list (world in eax at the call) */
void bo3_sr3_racers(uint32_t world)
{
    uint32_t np, k, c, nnet, drv;
    if (!on())
        return;
    if (s_slot != 0xFFFFFFFFu && MEM32(PEERS + 4u * s_slot) == s_pp)
        MEM32(PEERS + 4u * s_slot) = 0;            /* the last race's */
    s_slot = 0xFFFFFFFFu;
    s_preal = s_drv = 0;
    np = MEM32(NPEERS);
    for (k = 0; k < np && k < 8; k++)
        if (ok_va(MEM32(PEERS + 4u * k)))
            s_preal = MEM32(PEERS + 4u * k);
    c = MEM32(world + 0x12B79Cu);                   /* region: not an address (world offsets) */
    nnet = MEM32(world + 0x12B7C8u);                /* region: not an address (world offsets) */
    if (!s_preal || c >= 6u || nnet >= 5u || np != c) {
        xnet_hle_log("[SR3] no twin: peers %u, racers %u, network drivers %u, the other player %08x", np, c, nnet, s_preal);
        return;
    }
    if (!s_pp)
        s_pp = title_alloc(P_SIZE);
    if (!s_pp) {
        xnet_hle_log("[SR3] no memory for the twin's record");
        return;
    }
    drv = world + 0x13BDC0u + nnet * 0x1AB0u;       /* region: not an address (world offsets) */
    MEM32(world + 0x12B7A8u + 4u * c) = drv;        /* region: not an address (world offsets) */
    MEM8(drv + 0x19BCu) = (uint8_t)c;
    MEM32(world + 0x12B7C8u) = nnet + 1u;           /* region: not an address (world offsets) */
    MEM32(world + 0x12B79Cu) = c + 1u;              /* region: not an address (world offsets) */
    memcpy((void *)XBOX_PTR(s_pp), (const void *)XBOX_PTR(s_preal), P_SIZE);
    MEM8(s_pp + P_REC) &= 0xFEu;                    /* no record yet */
    MEM32(s_pp + 0x5DCu) = 0xFFFFFFFFu;
    MEM32(s_pp + 0x3B6Cu) = 0;
    MEM32(s_pp + 0x4D70u) = 0;
    MEM32(s_pp + 0x4DA4u) = 0;
    MEM32(s_pp + 0x6F0u) = drv;
    MEM32(s_pp + 0x6F4u) = 0;                       /* 0x110780 sets it (its vehicle) */
    MEM32(PEERS + 4u * c) = s_pp;                   /* the count 0x572CB8 stays */
    s_slot = c;
    s_drv = drv;
    s_world = world;
    s_fed = s_real = 0;
    xnet_hle_log("[SR3] twin: racer %u, network driver %08x (pool %u), its record %08x (a copy of %08x), dx %d",
                 c, drv, nnet, s_pp, s_preal, s_dx);
}

/* every flip: the twin's driver follows the real player's silence (+0x1A98,
 * which the stage setup 0x1AA30 sets for the real players only) */
void bo3_sr3_flip(void)
{
    static unsigned long long n;
    if (s_on <= 0 || !s_drv || !g_xbox_mem_offset)
        return;
    if (MEM32(PEERS + 4u * s_slot) != s_pp)
        return;                                     /* the race is over */
    if (MEM32(s_drv + 0x1A98u) != s_preal)
        MEM32(s_drv + 0x1A98u) = s_preal;
    if ((++n % 300u) == 0u) {
        uint32_t veh = MEM32(s_pp + 0x6F4u), rv = MEM32(s_preal + 0x6F4u);
        float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 };
        if (ok_va(veh) && ok_va(MEM32(veh + 0x204u)))
            memcpy(a, (const void *)XBOX_PTR(MEM32(veh + 0x204u) + 0x30u), 12);
        if (ok_va(rv) && ok_va(MEM32(rv + 0x204u)))
            memcpy(b, (const void *)XBOX_PTR(MEM32(rv + 0x204u) + 0x30u), 12);
        xnet_hle_log("[SR3] twin: records %lu (the real %lu); its vehicle %08x at %.1f %.1f %.1f, near %u, crashed %u; "
                     "the real car %08x at %.1f %.1f %.1f; silent %u",
                     s_fed, s_real, veh, (double)a[0], (double)a[1], (double)a[2], MEM8(s_drv + 0x1AA0u),
                     ok_va(veh) ? MEM8(veh + 0x210u) : 0, rv, (double)b[0], (double)b[1], (double)b[2],
                     MEM8(s_preal + 0x4D8Cu));
    }
}

/* sub_00100F10 (ecx = P, eax = the sequence): the real player's record, then
 * the twin's copy of it */
extern void bo3_sync_rx_note(uint32_t P);

void bo3_sr3_record(void (*gen)(void))
{
    uint32_t P = g_ecx, seq = g_eax;
    bo3_sync_rx_note(P);
    uint32_t a = g_eax, c = g_ecx, d = g_edx, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp, seh = g_seh_ebp;
    int feed = s_on > 0 && s_pp && P == s_preal && MEM32(PEERS + 4u * s_slot) == s_pp && (MEM8(P + P_REC) & 1u);
    if (feed) {
        uint16_t x;
        memcpy((void *)XBOX_PTR(s_pp + P_REC), (const void *)XBOX_PTR(P + P_REC), REC_LEN);
        x = MEM16(s_pp + P_REC + 0x14u);
        MEM16(s_pp + P_REC + 0x14u) = (uint16_t)(x + (uint16_t)s_dx);
        s_real++;
    }
    gen();
    if (feed) {
        uint32_t ra = g_eax;
        g_esp = sp;
        PUSH32(g_esp, 0u);                          /* the return address its ret takes */
        g_ecx = s_pp;
        g_eax = seq;
        gen();
        s_fed++;
        g_eax = ra;
        g_ecx = c; g_edx = d; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
        g_esp = sp + 4u;                            /* the title's own ret */
        (void)a;
    }
}
