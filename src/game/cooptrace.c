/*
 * cooptrace.c - test switch TAKEDAWN_COOP_TRACE=1 (PAL, not in release
 * builds): the title functions of spikes SR4 (crash) and SR5 (takedown),
 * wrapped in recomp/recomp_manual_pal.c. Each call is counted; the first
 * ones are logged with their registers and stack arguments; every flip the
 * crash state of the local car and of the other player's car (as this copy
 * has it) is logged when it changes.
 */
#include "coopwt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#if BO3_COOPWT_AVAILABLE && !defined(BO3_RELEASE_BUILD)
#define TR_BUILT 1
#else
#define TR_BUILT 0
#endif

static const char *const k_name[] = {
    "0x10E050 crash", "0x1981A0 contact", "0x197730 pending takedown", "0x199160 Score::Takedown",
    "0x102B70 record events", "0x101610 apply record", "0x10F6A0 network car update",
    "0x115070 respawn", "0x25C60 Road Rage +0x4C", "0x1906D0 flag: racer did it to me",
    "0x190700 flag: I did it to racer",
};
#define TR_N ((int)(sizeof k_name / sizeof k_name[0]))
static int s_on = -1;
static unsigned s_cnt[TR_N], s_logged[TR_N];

static int on(void)
{
    if (s_on < 0) {
        const char *e = TR_BUILT ? getenv("TAKEDAWN_COOP_TRACE") : NULL;
        s_on = e && *e && *e != '0';
    }
    return s_on;
}

void bo3_trace_call(int id, void (*gen)(void))
{
    if (on() && id >= 0 && id < TR_N) {
        s_cnt[id]++;
        /* the per-frame ones (record apply, network car update): counted only */
        if ((id < 5 || id >= 7) && s_logged[id] < 40) {
            s_logged[id]++;
            xnet_hle_log("[TRACE] %s: eax %08x ecx %08x edx %08x esi %08x edi %08x; args %08x %08x %08x %08x; ret %08x; frame %u",
                         k_name[id], g_eax, g_ecx, g_edx, g_esi, g_edi, MEM32(g_esp + 4u), MEM32(g_esp + 8u),
                         MEM32(g_esp + 12u), MEM32(g_esp + 16u), MEM32(g_esp), MEM32(0x004A20A4u));
        }
    }
    gen();
}

void bo3_trace_flip(void)
{
    static unsigned long long next;
    static uint8_t last[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    struct timespec ts;
    unsigned long long now;
    uint8_t v[8];
    int k;
    if (!on() || !g_xbox_mem_offset)
        return;
    /* the local car (player car 1, 0x6681A0) +0x210 crashed, +0x1524 state;
     * the first network car (0x6782C0, the other human) the same; the first
     * peer's network racer +0x1A24 / +0x1A28 (the record's crash state) */
    {
        uint32_t P = MEM32(0x00572CB8u) ? MEM32(0x00572C98u) : 0, R = 0;
        if (!P && MEM32(0x00572CB8u) > 1u)
            P = MEM32(0x00572C9Cu);
        if (P >= 0x10000u && P < 0x04000000u)
            R = MEM32(P + 0x6F0u);
        v[0] = MEM8(0x006681A0u + 0x210u);
        v[1] = (uint8_t)MEM32(0x006681A0u + 0x1524u);
        v[2] = MEM8(0x006782C0u + 0x210u);
        v[3] = (uint8_t)MEM32(0x006782C0u + 0x1524u);
        v[4] = R >= 0x10000u && R < 0x04000000u ? MEM8(R + 0x1A24u) : 0xEE;
        v[5] = R >= 0x10000u && R < 0x04000000u ? (uint8_t)MEM32(R + 0x1A28u) : 0xEE;
        v[6] = MEM8(0x0073A4E0u + 0x18FAu);      /* the local racer: crashing */
        v[7] = (uint8_t)MEM32(0x0073A4E0u + 0x113Cu);   /* its takedowns */
    }
    if (memcmp(v, last, sizeof v)) {
        memcpy(last, v, sizeof v);
        xnet_hle_log("[TRACE] state: local car crashed %u state %u; network car crashed %u state %u; "
                     "its racer's record crashed %u state %u; local racer crashing %u takedowns %u; frame %u",
                     v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], MEM32(0x004A20A4u));
    }
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
    if (now < next)
        return;
    next = now + 5000;
    {
        char line[400];
        int o = snprintf(line, sizeof line, "[TRACE] counts:");
        for (k = 0; k < TR_N; k++)
            o += snprintf(line + o, sizeof line - (size_t)o, " %s %u;", k_name[k], s_cnt[k]);
        xnet_hle_log("%s", line);
    }
}

/* TAKEDAWN_COOP_AIWATCH=1 (tests, offline too): each AI racer's active flag
 * (+0x19A8), state (+0x1978), its car's height, logged when they change */
void bo3_aiwatch_flip(void)
{
    static int on = -1;
    static uint32_t last[6];
    uint32_t nr, i;
    if (on < 0) {
        const char *e = TR_BUILT ? getenv("TAKEDAWN_COOP_AIWATCH") : NULL;
        on = e && *e && *e != '0';
    }
    if (!on || !g_xbox_mem_offset)
        return;
    nr = MEM32(0x0073A4ACu);
    for (i = 0; i < nr && i < 6u; i++) {
        uint32_t R = MEM32(0x0073A4B8u + 4u * i), veh, m, v;
        float y = 0.f;
        if (R < 0x10000u || R >= 0x04000000u || MEM32(R + 0x1920u) != 1u)
            continue;
        veh = MEM32(R + 0x2440u);
        m = veh >= 0x10000u && veh < 0x04000000u ? MEM32(veh + 0x204u) : 0;
        if (m >= 0x10000u && m < 0x04000000u)
            memcpy(&y, (const void *)XBOX_PTR(m + 0x34u), 4);
        v = MEM8(R + 0x19A8u) | (MEM32(R + 0x1978u) & 0xFFu) << 8 | (y < -1000.f ? 1u : 0u) << 16;
        if (v != last[i]) {
            last[i] = v;
            xnet_hle_log("[AIWATCH] racer %u: active %u, state %u, %s (y %.0f); frame %u", i, MEM8(R + 0x19A8u),
                         MEM32(R + 0x1978u), y < -1000.f ? "parked" : "on the road", (double)y, MEM32(0x004A20A4u));
        }
    }
}

/* TAKEDAWN_COOP_RRWATCH=1 (tests, offline too): a career Road Rage's own
 * state, to set the co-op one beside single player's (README "Road Rage like
 * the career"). Whenever the stage's mode is the Road Rage object (0x4D4F48:
 * single player's World Tour, or co-op's career base), one line when the
 * object's state (+0x40) or a human's finish phase changes, and every 5 s:
 * - the stage's game type (+0x1BC; the career's is 0x4D5530) and laps
 *   (stage vtable +0x18, copied into each racer's +0x1394);
 * - [0x73A4D0] humans, [0x73A4AC] racers, [0x73A4D4] AI, [0x73A4B4] in race,
 *   [0x73A4A8] point to point, [0x463E48] (the start's damage handicap),
 *   the targets 0x3C87D4..DC (only loaded with one human);
 * - each human (0x73A4E0 + i * 0x27E0): phase +0x134C, end +0x10D8, time
 *   limit +0x13A0 (180 s for a career human; -1 none), laps +0x1394, targets
 *   +0x1150, medal step +0x1144 (0 bronze, 1 silver, 2 gold, 4 none), takedowns
 *   +0x113C, damage meter +0x16C4, in race +0x16C8, clock +0x10DC;
 * - each AI: in race +0x19A8 / +0x16C8 and its human ([+0x2440] + 0x1554). */
static void rr_line(const char *why)
{
    char line[1400];
    uint32_t st = MEM32(0x004D5690u), n, i;
    int o;
    if (st < 0x10000u || st >= 0x04000000u)
        return;
    n = MEM32(0x0073A4D0u);
    o = snprintf(line, sizeof line,
                 "[RRWATCH] %s: rr state %u; stage %08x type %08x; humans %u racers %u ai %u in race %u p2p %u; "
                 "handicap %d; targets %d %d %d;",
                 why, MEM32(0x004D4F48u + 0x40u), st, MEM32(st + 0x1BCu), n, MEM32(0x0073A4ACu), MEM32(0x0073A4D4u),
                 MEM32(0x0073A4B4u), MEM8(0x0073A4A8u), (int)MEM32(0x00463E48u), (int)MEM32(0x003C87D4u),
                 (int)MEM32(0x003C87D8u), (int)MEM32(0x003C87DCu));
    for (i = 0; i < 2u && o < (int)sizeof line - 260; i++) {
        uint32_t R = 0x0073A4E0u + 0x27E0u * i;
        float lim, dmg, clk;
        memcpy(&lim, (const void *)XBOX_PTR(R + 0x13A0u), 4);
        memcpy(&dmg, (const void *)XBOX_PTR(R + 0x16C4u), 4);
        memcpy(&clk, (const void *)XBOX_PTR(R + 0x10DCu), 4);
        o += snprintf(line + o, sizeof line - (size_t)o,
                      " human %u: kind %u phase %u end %u limit %.1f laps %d targets %08x step %d td %u dmg %.2f in %d clock %.1f;",
                      i, MEM32(R + 0x1920u), MEM32(R + 0x134Cu), MEM32(R + 0x10D8u), (double)lim,
                      (int)MEM32(R + 0x1394u), MEM32(R + 0x1150u), (int)MEM32(R + 0x1144u), MEM32(R + 0x113Cu),
                      (double)dmg, (int)MEM32(R + 0x16C8u), (double)clk);
    }
    o += snprintf(line + o, sizeof line - (size_t)o, " ai");
    for (i = 0; i < MEM32(0x0073A4D4u) && i < 6u && o < (int)sizeof line - 40; i++) {
        uint32_t A = 0x0073F4A0u + 0x2470u * i, veh = MEM32(A + 0x2440u);
        o += snprintf(line + o, sizeof line - (size_t)o, " %u:%u/%d>%d", i, MEM8(A + 0x19A8u), (int)MEM32(A + 0x16C8u),
                      veh >= 0x10000u && veh < 0x04000000u ? (int)(int8_t)MEM8(veh + 0x1554u) : -9);
    }
    xnet_hle_log("%s; frame %u", line, MEM32(0x004A20A4u));
}

void bo3_rrwatch_flip(void)
{
    static int on = -1;
    static uint32_t last_st = 0xFFFFFFFFu, last_ph[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    static unsigned long long next;
    struct timespec ts;
    unsigned long long now;
    uint32_t stage, ph0, ph1, st;
    if (on < 0) {
        const char *e = TR_BUILT ? getenv("TAKEDAWN_COOP_RRWATCH") : NULL;
        on = e && *e && *e != '0';
    }
    if (!on || !g_xbox_mem_offset)
        return;
    stage = MEM32(0x004D5690u);
    if (stage < 0x10000u || stage >= 0x04000000u || MEM32(stage + 0x1B8u) != 0x004D4F48u) {
        last_st = 0xFFFFFFFFu;
        return;
    }
    st = MEM32(0x004D4F48u + 0x40u);
    ph0 = MEM32(0x0073A4E0u + 0x134Cu);
    ph1 = MEM32(0x0073A4E0u + 0x27E0u + 0x134Cu);
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
    if (st != last_st || ph0 != last_ph[0] || ph1 != last_ph[1]) {
        last_st = st;
        last_ph[0] = ph0;
        last_ph[1] = ph1;
        rr_line("change");
        next = now + 5000;
        return;
    }
    if (now < next)
        return;
    next = now + 5000;
    rr_line("5s");
}
