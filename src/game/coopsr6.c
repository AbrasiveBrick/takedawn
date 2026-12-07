/*
 * coopsr6.c - spike SR6 (synced rivals plan), step 1: the title's car-state
 * record built for an AI car. Test switch TAKEDAWN_COOP_SR6=1 (PAL, not in
 * release builds), with rivals in the online race (TAKEDAWN_COOP_AI=4).
 * Notes: tools/headless/coop/sr2-sr3-sr6.md "SR6"; results in README.md.
 *
 * Every 30 flips, for each AI racer (kind 1): the record by the title's
 * builder 0x103CB0 (eax = the matrix, the AI driver + 0x10; out, velocity
 * and angular velocity (its vehicle + 0xB0, + 0xD0), the 3 control bytes
 * (packed as 0x1185D7 packs a player's), the state block, the sequence;
 * ret 24), then decoded by the title's 0x104310 (eax = a matrix out, edi =
 * the record; velocity, angular velocity, control, state out, the
 * sequence; ret 20) into scratch, the decoded position against the AI car's
 * (its vehicle + 0x204 -> + 0x30).
 */
#include "coopwt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#if BO3_COOPWT_AVAILABLE && !defined(BO3_RELEASE_BUILD)
#define SR6_BUILT 1
#else
#define SR6_BUILT 0
#endif

extern void BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)(void);   /* the title heap's alloc */
extern void sub_00103CB0(void);
extern void sub_00104310(void);

#define RACERS  0x0073A4B8u
#define NRACERS 0x0073A4ACu

static int s_on = -1;
static uint32_t s_buf;      /* scratch: record 0x40, state in 0x40, matrix out 0x40, vel 0x10, angvel 0x10, ctl 0x10, state out 0x40, seq 4 */

static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }

static uint32_t title_alloc(uint32_t size)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, p;
    PUSH32(g_esp, 0x36525354u);     /* "TSR6" */
    PUSH32(g_esp, size);
    PUSH32(g_esp, 0);
    BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)();
    p = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp;
    return p;
}

/* a title function with stack arguments args[0..n-1] (args[0] nearest the
 * return address), eax and edi set */
static void call5(void (*fn)(void), uint32_t eax, uint32_t edi, const uint32_t *args, int n)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    int k;
    for (k = n - 1; k >= 0; k--)
        PUSH32(g_esp, args[k]);
    PUSH32(g_esp, 0u);
    g_eax = eax;
    g_edi = edi;
    fn();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void bo3_sr6_flip(void)
{
    static unsigned n;
    static uint16_t seq;
    uint32_t nr, i;
    if (s_on < 0) {
        const char *e = SR6_BUILT ? getenv("TAKEDAWN_COOP_SR6") : NULL;
        s_on = e && *e && *e != '0';
    }
    if (s_on <= 0 || !g_xbox_mem_offset || MEM32(0x0073A4E0u + 0x134Cu) != 2u)
        return;
    if (++n % 30u)
        return;
    if (!s_buf && !(s_buf = title_alloc(0x200u)))
        return;
    nr = MEM32(NRACERS);
    for (i = 0; i < nr && i < 6u; i++) {
        uint32_t drv = MEM32(RACERS + 4u * i), veh, mat, rec = s_buf, st = s_buf + 0x40u, mout = s_buf + 0x80u;
        uint32_t vel = s_buf + 0xC0u, ang = s_buf + 0xD0u, ctl = s_buf + 0xE0u, sto = s_buf + 0xF0u, sq = s_buf + 0x130u;
        float real[3], dec[3], drvpos[3], err, derr;
        uint8_t c3[3];
        uint32_t args[6];
        if (!ok_va(drv) || MEM32(drv + 0x1920u) != 1u)
            continue;
        veh = MEM32(drv + 0x2440u);
        mat = ok_va(veh) ? MEM32(veh + 0x204u) : 0;
        if (!ok_va(veh) || !ok_va(mat))
            continue;
        memset((void *)XBOX_PTR(s_buf), 0, 0x140u);
        /* the 3 control bytes as 0x1185D7 packs a player's: throttle 5 bits |
         * brake << 5, steer signed, buttons (boost 8) */
        {
            float thr = MEMF(veh + 0x1414u) * MEMF(0x003B2144u), brk = MEMF(veh + 0x1404u) * MEMF(0x003B1A28u);
            float str = MEMF(veh + 0x1408u) * MEMF(0x003B1A2Cu);
            c3[0] = (uint8_t)(((int)clampf(thr, 0.f, 31.f) & 0x1F) | (((int)clampf(brk, 0.f, 7.f) & 7) << 5));
            c3[1] = (uint8_t)(int8_t)(int)clampf(str, -127.f, 127.f);
            c3[2] = (uint8_t)(MEM8(veh + 0x13FCu) ? 8u : 0u);
            memcpy((void *)XBOX_PTR(ctl), c3, 3);
        }
        /* the state block as 0x102400 fills it (the AI's fields at the same offsets) */
        MEM32(st + 0x00u) = i;
        MEMF(st + 0x04u) = MEMF(drv + 0x16C4u) * MEMF(0x003B19E4u);
        MEM32(st + 0x10u) = MEM32(veh + 0x1524u);
        MEM8(st + 0x14u) = MEM8(veh + 0x210u);
        MEM8(st + 0x15u) = MEM8(veh + 0x1528u);
        MEM8(st + 0x16u) = MEM8(veh + 0x1446u);
        seq++;
        args[0] = rec; args[1] = veh + 0xB0u; args[2] = veh + 0xD0u; args[3] = ctl; args[4] = st; args[5] = seq;
        call5(sub_00103CB0, drv + 0x10u, 0, args, 6);
        MEM16(sq) = seq;
        args[0] = vel; args[1] = ang; args[2] = ctl + 4u; args[3] = sto; args[4] = sq;
        MEM8(rec) |= 1u;
        call5(sub_00104310, mout, rec, args, 5);
        memcpy(real, (const void *)XBOX_PTR(mat + 0x30u), 12);
        memcpy(dec, (const void *)XBOX_PTR(mout + 0x30u), 12);
        memcpy(drvpos, (const void *)XBOX_PTR(drv + 0x10u + 0x30u), 12);
        err = sqrtf((real[0] - dec[0]) * (real[0] - dec[0]) + (real[1] - dec[1]) * (real[1] - dec[1]) +
                    (real[2] - dec[2]) * (real[2] - dec[2]));
        derr = sqrtf((real[0] - drvpos[0]) * (real[0] - drvpos[0]) + (real[1] - drvpos[1]) * (real[1] - drvpos[1]) +
                     (real[2] - drvpos[2]) * (real[2] - drvpos[2]));
        xnet_hle_log("[SR6] racer %u (AI %08x, vehicle %08x): the car at %.2f %.2f %.2f; the driver's matrix %.2f away; "
                     "decoded %.2f %.2f %.2f, error %.3f; velocity %.2f %.2f %.2f -> %.2f %.2f %.2f; ctl %02x %02x %02x -> %02x %02x %02x; "
                     "crashed %u state %u; record %02x %02x",
                     i, drv, veh, (double)real[0], (double)real[1], (double)real[2], (double)derr,
                     (double)dec[0], (double)dec[1], (double)dec[2], (double)err,
                     (double)MEMF(veh + 0xB0u), (double)MEMF(veh + 0xB4u), (double)MEMF(veh + 0xB8u),
                     (double)MEMF(vel), (double)MEMF(vel + 4u), (double)MEMF(vel + 8u),
                     c3[0], c3[1], c3[2], MEM8(ctl + 4u), MEM8(ctl + 5u), MEM8(ctl + 6u),
                     MEM8(veh + 0x210u), MEM32(veh + 0x1524u), MEM8(rec + 0x2Cu), MEM8(rec + 0x2Du));
    }
}
