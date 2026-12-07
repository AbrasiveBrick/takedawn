/*
 * coopsr7.c - spike SR7: the online race's mode object and a career mode
 * object online (coopsr7.h). A test switch: PAL (Fr/De/It) only, off unless
 * TAKEDAWN_COOP_SR7 is set, compiled out of release builds.
 */
#include "coopsr7.h"
#include "coopwt.h"
#include "coop.h"
#include "stay.h"
#include "coopause.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

extern void BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)(void);   /* the title heap's alloc */

/* the career base runs in every PAL build when co-op races (coopwt.h); the
 * TAKEDAWN_COOP_SR7* switches are tests, not in release builds */
#define SR7_BUILT BO3_COOPWT_AVAILABLE
#if BO3_COOPWT_AVAILABLE && !defined(BO3_RELEASE_BUILD)
#define SR7_TESTS 1
#else
#define SR7_TESTS 0
#endif

/* PAL addresses (README "SR7") */
#define STAGE_PTR    0x004D5690u    /* the stage */
#define STAGE_MODE   0x1B8u         /* its mode object */
#define STAGE_TYPE   0x1BCu         /* its game type (career 0x4D5530, set up by the World Tour launch 0x5F250) */
#define CAREER_TYPE  0x004D5530u
#define OBJ_ONLINE   0x004D5234u    /* game 0x4A74C0 + 0x2DD74, vtable 0x3A9F50 */
#define VT_ONLINE    0x003A9F50u
#define OBJ_RACE     0x004D4E60u    /* + 0x2D9A0, vtable 0x3AA450: career mode 0 (Race) */
#define VT_RACE      0x003AA450u
#define OBJ_RR       0x004D4F48u    /* + 0x2DA88, vtable 0x3A9A98: career mode 3 (Road Rage) */
#define VT_RR        0x003A9A98u
#define PEERS        0x00572C98u    /* the session's peers (session 0x572C90 + 8) */
#define NPEERS       0x00572CB8u
#define P1_CAR       0x0073A4E0u
#define FRAME        0x004A20A4u

enum { M_OFF, M_LOG, M_RACE, M_RR };

/* the stack bytes each method takes (its ret n; the same in the online, Race
 * and Road Rage classes, from the generated code) */
static const uint8_t k_argb[BO3_SR7_SLOTS] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 4, 4, 8, 4, 8, 4, 16, 4, 0, 0, 4, 4, 8,
    8, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 8, 0, 0, 0, 0, 0, 4, 12, 0, 4, 4, 0, 0, 0,
    12, 8, 0, 0     /* +0x104 0x15680, +0x108 0x15690, +0x10C (Road Rage 0x25910, the rival spawner) */
};

static int s_mode = -1;     /* the test switch (TAKEDAWN_COOP_SR7), M_OFF in a release */
static int s_cur;           /* this race: the test's mode, or M_RACE / M_RR for a co-op event */
static char s_pol[BO3_SR7_SLOTS];
static uint32_t s_net_lo = 0xFC000u, s_net_hi = 0x120000u;
static uint32_t s_vt;               /* our vtable (title heap) */
static uint32_t s_stage, s_prim, s_prim_vt, s_sec, s_sec_vt;
static uint32_t s_cnt[BO3_SR7_SLOTS], s_cnt_sec[BO3_SR7_SLOTS];
static struct { uint32_t slot, from, n, eax; } s_seen[512];
static int s_nseen, s_lines;
static volatile long s_send_n, s_send_b, s_recv_n, s_recv_b;
/* the synchronized start (TAKEDAWN_COOP_SR7_SYNC, on by default in race /
 * rr): the career's update waits for the online start handshake's moment */
static int s_sync = 1, s_released, s_go_done, s_pol_env;
/* the host left mid-race (guest, phase 4): the race was ended the title's way */
static int s_host_gone;
/* Road Rage's start ran as the career's (slot_call, +0x6C): the medal is the
 * title's own step (+0x1144) */
static int s_rr_career;
/* the post-race (TAKEDAWN_COOP_SR7_POST, on by default in race / rr): once the
 * career's results screen (flow 0x210) ends, the stage's mode is the online
 * object again and the title's online post-race runs */
static int s_post = 1;
#define SHARED_CLOCK 0x005A3A28u    /* the session's shared clock (float), the start time at online + 0x58 */

static unsigned long long sr7_ms(void)
{
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
#endif
}

static unsigned long long wall_ms(void)
{
#ifdef _WIN32
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ((((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime) - 116444736000000000ull) / 10000ull;
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
#endif
}

static long take(volatile long *v)
{
#ifdef _WIN32
    return InterlockedExchange(v, 0);
#else
    return __atomic_exchange_n(v, 0, __ATOMIC_ACQ_REL);
#endif
}

static void add(volatile long *v, long n)
{
#ifdef _WIN32
    InterlockedExchangeAdd(v, n);
#else
    __atomic_fetch_add(v, n, __ATOMIC_RELAXED);
#endif
}

void bo3_sr7_count_send(int bytes)
{
    if (s_cur > 0 && bytes > 0) { add(&s_send_n, 1); add(&s_send_b, bytes); }
}

void bo3_sr7_count_recv(int bytes)
{
    if (s_cur > 0 && bytes > 0) { add(&s_recv_n, 1); add(&s_recv_b, bytes); }
}

#define HPTR(va) ((void *)XBOX_PTR(va))
static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }
/* the title's data, its contiguous memory (0x80000000 up) included */
static int ok_data(uint32_t v) { return ok_va(v) || (v >= 0x80000000u && v < 0x84000000u); }

/* Road Rage's start as the career's (slot_call +0x6C). Always in a co-op Road
 * Rage; a development build's TAKEDAWN_COOP_RR_CAREER=0 leaves the online
 * game type in (to set the two side by side) */
static int rr_career_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = SR7_TESTS ? getenv("TAKEDAWN_COOP_RR_CAREER") : NULL;
        on = !(e && *e == '0');
        if (!on)
            xnet_hle_log("[SR7] TAKEDAWN_COOP_RR_CAREER=0: Road Rage starts with the online game type");
    }
    return on;
}

int bo3_sr7_rr_career(void) { return s_rr_career; }

/* the career's game type on the stage for a co-op Road Rage, as single
 * player's stage has it (0x5F250): from Road Rage's start (or the HUD's
 * query before it) until the race's results are over (restore). What reads
 * it in the race: the Road Rage start (targets, 180 s), the HUD (0x571F0: the
 * takedowns to the next medal; 0x731F0), the results (0x61FF0: +0xD0 the
 * career's lines and medal), the finish's type +0x1C (the career's 0x2D670
 * does nothing for a Road Rage, event type 7; the online one's 0x20DE0
 * nothing at all). The net code never reads it (README "Road Rage like the
 * career", run rrc2) */
static uint32_t s_type_stage, s_type_was;

static void type_career(uint32_t stage, const char *why)
{
    if (s_type_stage || !ok_va(stage))
        return;
    s_type_stage = stage;
    s_type_was = MEM32(stage + STAGE_TYPE);
    MEM32(stage + STAGE_TYPE) = CAREER_TYPE;
    xnet_hle_log("[SR7] road rage: the stage's game type %08x -> %08x (the career's), %s", s_type_was, CAREER_TYPE, why);
}

static void type_restore(const char *why)
{
    if (!s_type_stage)
        return;
    if (ok_va(s_type_stage) && MEM32(s_type_stage + STAGE_TYPE) == CAREER_TYPE)
        MEM32(s_type_stage + STAGE_TYPE) = s_type_was;
    xnet_hle_log("[SR7] road rage: the stage's game type back to %08x (%s)", s_type_was, why);
    s_type_stage = s_type_was = 0;
}

/* the defaults of the career probes, from the vtable diff (README "SR7"):
 * the lifecycle and the update of both, the network's callbacks to the online
 * object, the class queries by caller */
static void default_policy(void)
{
    int i;
    for (i = 0; i < (int)BO3_SR7_SLOTS; i++)
        s_pol[i] = 'c';
    if (s_cur == M_LOG)
        return;
    s_pol[0] = s_pol[1] = s_pol[2] = 'b';       /* reset, init, update */
    s_pol[4] = s_pol[5] = s_pol[7] = 'b';       /* restart, finish */
    s_pol[28] = s_pol[32] = s_pol[50] = 'o';    /* +0x70 session tick, +0x80 / +0xC8 the session's callbacks */
    s_pol[51] = s_pol[54] = s_pol[55] = 'b';
    for (i = 9; i <= 16; i++)                   /* the class queries */
        s_pol[i] = 'n';
    s_pol[36] = s_pol[37] = 'n';
}

static void sr7_init(void)
{
    const char *e;
    s_mode = M_OFF;
#if SR7_TESTS
    e = getenv("TAKEDAWN_COOP_SR7");
    if (e && !strcmp(e, "log")) s_mode = M_LOG;
    else if (e && !strcmp(e, "race")) s_mode = M_RACE;
    else if (e && !strcmp(e, "rr")) s_mode = M_RR;
    if (s_mode == M_OFF)
        return;
    s_cur = s_mode;
    default_policy();
    s_pol_env = 1;
    e = getenv("TAKEDAWN_COOP_SR7_POL");
    while (e && *e) {
        char *end;
        long k = strtol(e, &end, 10);
        if (end != e && k >= 0 && k < (long)BO3_SR7_SLOTS && *end && strchr("cobBn", *end))
            s_pol[k] = *end++;
        e = strchr(end, ',');
        if (e) e++;
    }
    e = getenv("TAKEDAWN_COOP_SR7_SYNC");
    if (e)
        s_sync = atoi(e);
    e = getenv("TAKEDAWN_COOP_SR7_POST");
    if (e)
        s_post = atoi(e);
    e = getenv("TAKEDAWN_COOP_SR7_NET");
    if (e) {
        unsigned lo, hi;
        if (sscanf(e, "%x-%x", &lo, &hi) == 2) { s_net_lo = lo; s_net_hi = hi; }
    }
    {
        char p[BO3_SR7_SLOTS * 6], *o = p;
        int i;
        for (i = 0; i < (int)BO3_SR7_SLOTS; i++)
            if (s_pol[i] != 'c')
                o += sprintf(o, " %d%c", i, s_pol[i]);
        xnet_hle_log("[SR7] mode %s, policy (others c):%s, net range %x-%x, sync start %d",
                     s_mode == M_LOG ? "log" : s_mode == M_RACE ? "race" : "rr", p, s_net_lo, s_net_hi, s_sync);
    }
#else
    (void)e;
#endif
}

static uint32_t title_alloc(uint32_t size)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, p;
    PUSH32(g_esp, 0x37525354u);     /* "TSR7" */
    PUSH32(g_esp, size);
    PUSH32(g_esp, 0);
    BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)();
    p = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp;
    return p;
}

static void flow_trace_install(void);
extern int bo3_res_hold(void);          /* phase 4 (coopresult.c) */
extern void bo3_res_hold_frame(void);
extern int bo3_res_abandoned(void);

/* ---- the event's career context (co-op): what the career's own rules and
 * medal read. [0x463F28] the current event's record (the World Tour event
 * page's walk, 0x66DF0: the career tree at [0x4D2308]); [0x735834] the stage's
 * record of stagehed.bin (the Road Rage targets, 0x24510) ---- */
#define CUR_EVENT   0x00463F28u
#define EVENT_DATA  0x00735834u
#define CAREER_TREE 0x004D2308u
static uint32_t s_old_event, s_old_data, s_data_buf;
static int s_ctx;

/* the event's record as the World Tour event page finds it (0x66DF0): every
 * record of every location of every region, its stage's text key (stage + 8,
 * + 0xC) against the event's */
static uint32_t career_record(uint64_t key)
{
    uint32_t t = MEM32(CAREER_TREE), regions, nreg, r, seen = 0;
    if (!ok_data(t) || !ok_data(regions = MEM32(t + 4u)) || (nreg = MEM32(t + 8u)) > 64u) {
        xnet_hle_log("[SR7] the career tree [%08x] = %08x has no regions", CAREER_TREE, t);
        return 0;
    }
    for (r = 0; r < nreg; r++) {
        uint32_t locs = MEM32(regions + 8u * r), nloc = MEM32(regions + 8u * r + 4u), l;
        if (!ok_data(locs) || nloc > 64u)
            continue;
        for (l = 0; l < nloc; l++) {
            uint32_t recs = MEM32(locs + 0x18u * l + 0x10u), nrec = MEM32(locs + 0x18u * l + 0x14u), k;
            if (!ok_data(recs) || nrec > 64u)
                continue;
            for (k = 0; k < nrec; k++) {
                uint32_t rec = recs + 0x40u * k, st = MEM32(rec + 0x34u);
                seen++;
                if (ok_data(st) && MEM32(st + 8u) == (uint32_t)key && MEM32(st + 12u) == (uint32_t)(key >> 32))
                    return rec;
            }
        }
    }
    xnet_hle_log("[SR7] the career tree: %u regions, %u records, none with stage key %08x:%08x",
                 nreg, seen, (uint32_t)key, (uint32_t)(key >> 32));
    return 0;
}

uint32_t bo3_sr7_record(uint64_t key) { return career_record(key); }

static void ctx_set(int id, uint64_t key)
{
    uint32_t rec = career_record(key), stage;
    uint8_t buf[0x3E0];
    s_old_event = MEM32(CUR_EVENT);
    s_old_data = MEM32(EVENT_DATA);
    s_ctx = 1;
    stage = rec ? MEM32(rec + 0x34u) : 0;   /* (ok_data: the tree is in contiguous memory) */
    if (rec) {
        MEM32(CUR_EVENT) = rec;
    }
    if (!s_data_buf)
        s_data_buf = title_alloc(0x3E0u);
    if (s_data_buf && bo3_coopwt_stagehed(key, buf, sizeof buf)) {
        memcpy(HPTR(s_data_buf), buf, sizeof buf);
        MEM32(EVENT_DATA) = s_data_buf;
    }
    xnet_hle_log("[SR7] event %d: record %08x (type %u, stage %08x, key %08x:%08x; was %08x), event data %08x (was %08x), targets %.0f/%.0f/%.0f",
                 id, rec, rec ? MEM32(rec + 0x30u) : 0, stage, ok_data(stage) ? MEM32(stage + 8u) : 0,
                 ok_data(stage) ? MEM32(stage + 12u) : 0, s_old_event, MEM32(EVENT_DATA), s_old_data,
                 MEM32(EVENT_DATA) == s_data_buf ? (double)MEMF(s_data_buf + 0x3A0u) : -1.0,
                 MEM32(EVENT_DATA) == s_data_buf ? (double)MEMF(s_data_buf + 0x3A4u) : -1.0,
                 MEM32(EVENT_DATA) == s_data_buf ? (double)MEMF(s_data_buf + 0x3A8u) : -1.0);
}

static void ctx_restore(void)
{
    if (!s_ctx)
        return;
    s_ctx = 0;
    MEM32(CUR_EVENT) = s_old_event;
    MEM32(EVENT_DATA) = s_old_data;
}

static void restore(const char *why)
{
    if (s_prim && s_prim_vt && MEM32(s_prim) == s_vt) {
        MEM32(s_prim) = s_prim_vt;
        xnet_hle_log("[SR7] vtable of %08x back to %08x (%s)", s_prim, s_prim_vt, why);
    }
    type_restore(why);
    s_prim = s_prim_vt = s_sec = s_sec_vt = s_stage = 0;
    ctx_restore();
}

void bo3_sr7_setup(uint32_t stage)
{
    uint32_t mode, i;
    int cev = -1, ctype = 0;
    uint64_t ckey = 0;
    if (s_mode < 0)
        sr7_init();
    restore("a new race");
    s_cur = s_mode;
    if (s_cur <= M_OFF && SR7_BUILT && bo3_coopwt_career(&cev, &ctype, &ckey)) {
        /* a co-op event: its own career mode on this copy */
        s_cur = ctype == COOP_ROADRAGE ? M_RR : M_RACE;
        if (!s_pol_env)
            default_policy();
        xnet_hle_log("[SR7] co-op event %d (%s): the career base", cev, ctype == COOP_ROADRAGE ? "Road Rage" : "Race");
    }
    else if (s_cur <= M_OFF && SR7_BUILT && bo3_coopwt_on())
        /* a co-op game races only on the career base: the host holds the
         * start until its event is picked and acked (an older partner for
         * good), and both offer only events their own table has. A race
         * here anyway is the plain online race, with no rivals and no medal */
        xnet_hle_log("[SR7] a co-op game's race without a co-op event (older partner %d): the plain online race",
                     bo3_coopwt_old_partner());
    if (s_cur <= M_OFF)
        return;
    if (!ok_va(stage) || !ok_va(mode = MEM32(stage + STAGE_MODE))) {
        xnet_hle_log("[SR7] setup: stage %08x has no mode", stage);
        return;
    }
    if (!s_vt) {
        s_vt = title_alloc(BO3_SR7_SLOTS * 4u);
        if (!s_vt) {
            xnet_hle_log("[SR7] no memory for the vtable");
            return;
        }
        for (i = 0; i < BO3_SR7_SLOTS; i++)
            MEM32(s_vt + 4u * i) = BO3_SR7_VA_BASE + 4u * i;
    }
    xnet_hle_log("[SR7] setup: stage %08x ([%08x] %08x), mode %08x vt %08x, laps %u; online obj +60 %u +5C %u +5D %u",
                 stage, STAGE_PTR, MEM32(STAGE_PTR), mode, MEM32(mode), MEM32(0x004D4E54u), MEM32(OBJ_ONLINE + 0x60u),
                 MEM8(OBJ_ONLINE + 0x5Cu), MEM8(OBJ_ONLINE + 0x5Du));
    if (mode != OBJ_ONLINE || MEM32(mode) != VT_ONLINE) {
        xnet_hle_log("[SR7] not the online race's mode object: left alone");
        return;
    }
    s_released = s_go_done = s_host_gone = s_rr_career = 0;
    memset(s_cnt, 0, sizeof s_cnt);
    memset(s_cnt_sec, 0, sizeof s_cnt_sec);
    s_stage = stage;
    if (s_cur == M_LOG) {
        s_prim = OBJ_ONLINE;
        s_prim_vt = VT_ONLINE;
    } else {
        s_prim = s_cur == M_RACE ? OBJ_RACE : OBJ_RR;
        s_prim_vt = s_cur == M_RACE ? VT_RACE : VT_RR;
        if (MEM32(s_prim) != s_prim_vt) {
            xnet_hle_log("[SR7] career object %08x has vt %08x, not %08x: left alone", s_prim, MEM32(s_prim), s_prim_vt);
            s_prim = s_prim_vt = s_stage = 0;
            return;
        }
        s_sec = OBJ_ONLINE;
        s_sec_vt = VT_ONLINE;
        MEM32(stage + STAGE_MODE) = s_prim;
    }
    MEM32(s_prim) = s_vt;
    flow_trace_install();
    if (s_cur >= M_RACE && cev >= 0)
        ctx_set(cev, ckey);
#if SR7_TESTS
    {
        /* TAKEDAWN_COOP_LAPS=n (tests): the race's laps (0x4D4E54, which
         * sub_000A3DF0 sets from the game record) */
        const char *e = getenv("TAKEDAWN_COOP_LAPS");
        if (e && atoi(e) > 0) {
            xnet_hle_log("[SR7] laps %u -> %d (TAKEDAWN_COOP_LAPS)", MEM32(0x004D4E54u), atoi(e));
            MEM32(0x004D4E54u) = (uint32_t)atoi(e);
        }
    }
#endif
    xnet_hle_log("[SR7] the stage's mode is %08x (vt %08x, ours %08x), alongside %08x",
                 s_prim, s_prim_vt, s_vt, s_sec);
}

/* calls method va on this with the stack arguments of the call at sp (its
 * return address at sp, ab bytes above it); eax, edx back */
static void call_method(uint32_t va, uint32_t self, uint32_t sp, uint32_t ab, uint32_t *ra, uint32_t *rd)
{
    recomp_func_t fn = recomp_lookup_manual(va);
    uint32_t c = g_ecx, k, seh = g_seh_ebp, bp = g_ebp, b = g_ebx, si = g_esi, di = g_edi;
    if (!fn)
        fn = recomp_lookup(va);
    if (!fn) {
        *ra = *rd = 0;
        return;
    }
    g_esp = sp;
    for (k = ab; k >= 4u; k -= 4u)
        PUSH32(g_esp, MEM32(sp + k));
    PUSH32(g_esp, MEM32(sp));
    g_ecx = self;
    fn();
    *ra = g_eax;
    *rd = g_edx;
    g_esp = sp;
    g_ecx = c; g_seh_ebp = seh; g_ebp = bp; g_ebx = b; g_esi = si; g_edi = di;
}

/* sub_000FD1E0(0x572C90, 0) (stdcall): the session's tick, as the online
 * object's update makes it every frame */
extern void sub_000FD1E0(void);
static void session_tick(void)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    PUSH32(g_esp, 0u);
    PUSH32(g_esp, 0x00572C90u);
    PUSH32(g_esp, 0u);
    sub_000FD1E0();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
}

/* ---- the host left mid-race (guest; coopresult.c's abandon line) ----
 * Tanguy (2026-12-04): the guest's race is shut down, no medal, by the
 * title's own code. The online race has that ending: when the host's "go on"
 * word comes (the session calls the mode's +0xC8, 0x2B220, flag 2: +0x44 =
 * -1, +0x5D = 1) the online object's racing state (6, 0x29A70) runs 0x2B400
 * for a racer that is still out there: our human's race ends "out"
 * (0x18E350(P1, 2): end 2, which 0x615D0 gives no medal) and its results
 * (0x62170), or nothing more if it had finished; then the race module is
 * left (0x4D5694 = 0x4D4328, 0x4D56D4 = 6, when 0x4D56D8 is 5) and the flow
 * goes on by 0x37AAA797:0x94413FA7, as the pause menu's Quit (0x67650
 * case 0xB). Here the word is the host's leaving: the same +0xC8 call, then
 * the same 0x2B400 the online object's state 6 would run (in the career
 * base its update only ticks the session while racing). The career's own
 * update stays held (bo3_res_hold: its results and medal never run). */
extern void sub_0002B220(void);     /* online +0xC8: the session's word (ecx this; arg, flags; ret 8) */
extern void sub_0002B400(void);     /* online state 6: the host's "go on" for a racer still racing (eax this) */
#define MODULE_NEXT  0x004D5694u
#define MODULE_STEP  0x004D56D4u
#define MODULE_STATE 0x004D56D8u

static uint32_t call_title(void (*fn)(void), uint32_t eax, uint32_t ecx, const uint32_t *args, int n)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp, r;
    int k;
    for (k = n - 1; k >= 0; k--)
        PUSH32(g_esp, args[k]);
    PUSH32(g_esp, 0u);
    g_eax = eax;
    g_ecx = ecx;
    fn();
    r = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
    return r;
}

static void host_gone_end(uint32_t online)
{
    static const uint32_t word[2] = { 0u, 2u };     /* +0xC8(arg, flags): flag 2 = "go on" */
    uint32_t ph = MEM32(P1_CAR + 0x134Cu), end = MEM32(P1_CAR + 0x16D0u + 8u), st = MEM32(MODULE_STATE), r;
    s_host_gone = 1;
    xnet_hle_log("[SR7] the host left mid-race: the race ends the online race's way (our human phase %u, end %u; "
                 "online +60 %u +5D %u; module state %u, step %u; frame %u)", ph, end, MEM32(online + 0x60u),
                 MEM8(online + 0x5Du), st, MEM32(MODULE_STEP), MEM32(FRAME));
    call_title(sub_0002B220, 0, online, word, 2);
    r = call_title(sub_0002B400, online, 0, NULL, 0) & 0xFFu;
    xnet_hle_log("[SR7] the host left: 0x2B400 -> %u; our human phase %u, end %u (2: out, no medal), "
                 "module next %08x step %u (state was %u)", r, MEM32(P1_CAR + 0x134Cu), MEM32(P1_CAR + 0x16D0u + 8u),
                 MEM32(MODULE_NEXT), MEM32(MODULE_STEP), st);
    bo3_stay_host_gone_midrace();   /* no staying together after it: the title's own way to the online page */
}

static void seen(uint32_t slot, uint32_t from, uint32_t eax, char how)
{
    int i;
    for (i = 0; i < s_nseen; i++)
        if (s_seen[i].slot == slot && s_seen[i].from == from) {
            s_seen[i].n++;
            return;
        }
    if (s_nseen < (int)(sizeof s_seen / sizeof s_seen[0])) {
        s_seen[s_nseen].slot = slot; s_seen[s_nseen].from = from;
        s_seen[s_nseen].n = 1; s_seen[s_nseen].eax = eax;
        s_nseen++;
    }
    if (s_lines++ < 600)
        xnet_hle_log("[SR7] first: slot %u (+0x%X) from %08x, %c -> eax %08x; frame %u, online +60 %u, p1 phase %u",
                     slot, slot * 4u, from, how, eax, MEM32(FRAME), MEM32(OBJ_ONLINE + 0x60u),
                     MEM32(P1_CAR + 0x134Cu));
}

extern void sub_000277F0(void);     /* the mode's per-frame start (ecx this) */
extern void sub_00023EF0(void);     /* Road Rage's racing frame: damage looks */
extern void sub_001938F0(void);     /* a score object's update (eax the score) */
extern int bo3_res_partner_racing(void);    /* coopresult.c */
static long s_rr_held;

static void rr_hold_frame(uint32_t self)
{
    uint32_t a = 0, d = 0, n, i, sp;
    if (!s_rr_held++)
        xnet_hle_log("[SR7] road rage: our human is out (end %u), the partner still races: the racing frame goes on "
                     "(spawner, score updates) until it is out too (frame %u)", MEM32(P1_CAR + 0x10D8u), MEM32(FRAME));
    call_title(sub_000277F0, 0, self, NULL, 0);
    call_title(sub_00023EF0, 0, 0, NULL, 0);
    /* the spawner, as the update calls it: [this] + 0x10C, no stack args */
    sp = g_esp;
    PUSH32(g_esp, 0u);                  /* a return address slot for call_method */
    call_method(MEM32(VT_RR + 0x10Cu), self, g_esp, 0, &a, &d);
    g_esp = sp;
    n = MEM32(0x0073A4ACu);
    for (i = 0; i < n && i < 8u; i++) {
        uint32_t r = MEM32(0x0073A4B8u + 4u * i);
        if (ok_va(r))
            call_title(sub_001938F0, r + 0x10D0u, 0, NULL, 0);
    }
}

/* the results' Road Rage filler (wrapper on 0x61780, recomp_manual_pal.c;
 * esi the results). 0x62170's case 3 (mode +0x30 = 3) takes the online
 * Road Rage's 0x61780 whenever the session is online ([0x5A3A69], copied to
 * +0xD6), single player's 0x61980 otherwise: with the career's type on the
 * stage (+0xD0 from 0x61FF0) its lines (0x330 / 0x331 / 0x323) and the medal
 * from the frozen step (RS + 0x74: +0xC, +0xC4), which 0x62170 then hands to
 * the career's pending medal as for a Race. A co-op career Road Rage takes
 * single player's filler; any other online Road Rage the title's. */
extern void sub_00061980(void);
void bo3_sr7_rr_filler(void (*gen)(void))
{
    if (s_cur == M_RR && s_type_stage && ok_va(g_esi)) {
        /* rrc2: the lines alone left the online table: the screen's layout
         * follows the online flags 0x61FF0 copied in (+0xD6, +0xD3 from
         * [0x5A3A69]); single player's results have them clear */
        xnet_hle_log("[SR7] road rage results: the career's filler 0x61980 (career lines %u, end %u, step %d; "
                     "online flags +D6 %u +D3 %u cleared)", MEM8(g_esi + 0xD0u), MEM32(0x0073BBB8u),
                     (int)MEM32(0x0073BC24u), MEM8(g_esi + 0xD6u), MEM8(g_esi + 0xD3u));
        MEM8(g_esi + 0xD6u) = 0;
        MEM8(g_esi + 0xD3u) = 0;
        sub_00061980();             /* in 0x61780's place: same esi, same return */
        xnet_hle_log("[SR7] road rage results: line %08x, kind %u, medal %d", MEM32(g_esi + 4u), MEM32(g_esi + 0xCu),
                     (int)MEM32(g_esi + 0xC4u));
        return;
    }
    gen();
}

/* the race HUD's messages (wrapper on 0x571F0, recomp_manual_pal.c). In an
 * online session it reads the stage's mode + 0x5C as the online object's
 * "back to the lobby" flag (0x57C4D) and counts down ACCES AU LOBBY DANS n SEC.
 * With the career's object as the stage's mode that byte is the low byte of
 * Road Rage's spawn timer for racer 3 (+0x50 + 4 * 3): non-zero once a rival
 * has spawned (rrc2: the host's HUD only, the guest runs no spawner). For the
 * call the byte is the online object's own; the timer is put back after */
void bo3_sr7_hud_msg(void (*gen)(void))
{
    uint32_t prim = s_prim, keep;
    if (s_cur < M_RACE || !prim || !s_sec || !ok_va(s_stage) || MEM32(s_stage + STAGE_MODE) != prim) {
        gen();
        return;
    }
    keep = MEM32(prim + 0x5Cu);
    MEM8(prim + 0x5Cu) = MEM8(s_sec + 0x5Cu);
    gen();
    MEM32(prim + 0x5Cu) = keep;
}

static void slot_call(uint32_t slot)
{
    uint32_t sp = g_esp, self = g_ecx, from = MEM32(sp), ab = k_argb[slot];
    uint32_t a = 0, d = 0, a2 = 0, d2 = 0;
    char how = s_pol[slot];
    uint32_t prim = s_prim, pvt = s_prim_vt, sec = s_sec, svt = s_sec_vt;
    if (self != prim || !pvt) {
        /* not ours any more (the object was let go mid-call): its own class */
        pvt = self == OBJ_ONLINE ? VT_ONLINE : self == OBJ_RACE ? VT_RACE : self == OBJ_RR ? VT_RR : 0;
        how = 'c';
        prim = self;
        sec = 0;
    }
    if (!sec && how != 'c')
        how = 'c';
    if (how == 'n')
        how = from >= s_net_lo && from < s_net_hi ? 'o' : 'c';
    if (s_sync && sec && s_cur >= M_RACE) {
        if (slot == 2u && !s_released) {
            /* the career's update waits: the online object's update alone runs
             * its handshake (1 load sync, 3 host sends / 4 guest gets the start
             * time, 5 waits for the shared clock); at the start time the
             * career's update runs, its rolling start calls go (+0x1C) */
            uint32_t st = MEM32(sec + 0x60u);
            float clock, at;
            memcpy(&clock, HPTR(SHARED_CLOCK), 4);
            memcpy(&at, HPTR(sec + 0x58u), 4);
            if (st == 5u && clock >= at) {
                s_released = 1;
                xnet_hle_log("[SR7] start: released at wall ms %llu, shared clock %.3f (start time %.3f), frame %u",
                             wall_ms(), (double)clock, (double)at, MEM32(FRAME));
            } else if (st >= 6u) {
                s_released = 1;
                xnet_hle_log("[SR7] start: online object already in state %u, released (wall ms %llu)", st, wall_ms());
            } else
                how = 'o';
        }
        if (slot == 7u) {
            if (s_go_done) {
                xnet_hle_log("[SR7] start: a second go from %08x dropped", from);
                s_cnt[slot]++;
                g_eax = 0;
                g_esp = sp + 4u + ab;
                return;
            }
            s_go_done = 1;
        }
    }
    if (slot == 2u && s_cur == M_RACE && sec && s_released && prim == s_prim && !s_host_gone &&
        MEM32(sec + 0x60u) == 6u && bo3_res_abandoned())
        host_gone_end(sec);
    if (slot == 2u && s_cur == M_RR && sec && s_released && how != 'o' && prim == s_prim &&
        MEM32(prim + 0x40u) == 2u && MEM32(P1_CAR + 0x134Cu) == 3u && bo3_res_partner_racing()) {
        /* co-op Road Rage, the title's two-human rule: its update (0x25460)
         * races on while some human has not finished, but its loop counts
         * only this copy's human ([0x73A4D0] 1). While the partner still
         * races here, the update's racing frame runs as the title runs it
         * with a human left: 0x277F0, 0x23EF0, the rival spawner (+0x10C),
         * each racer's score update (its tail); not the "all finished" step
         * (state 3, results, results screen) */
        rr_hold_frame(prim);
        session_tick();
        s_cnt[slot]++;
        s_cnt_sec[slot]++;
        seen(slot, from, 0, 'r');
        g_eax = 0;
        g_esp = sp + 4u + ab;
        return;
    }
    if (slot == 2u && s_cur == M_RACE && sec && s_released && how != 'o' && prim == s_prim &&
        MEM32(prim + 0x40u) == 2u && bo3_res_hold()) {
        /* phase 4 (coopresult.c): the local human has finished, its shared
         * place is not in yet. The career Race's update would run its
         * results now (0x248D0: every local player finished -> state 3,
         * 0x62170, the results screen); until the place is in, only each
         * racer's score update (its own last loop) and the online session's
         * tick run */
        bo3_res_hold_frame();
        session_tick();
        s_cnt[slot]++;
        s_cnt_sec[slot]++;
        seen(slot, from, 0, 'h');
        g_eax = 0;
        g_esp = sp + 4u + ab;
        return;
    }
    if ((slot == 13u || slot == 27u) && s_cur == M_RR && prim == s_prim && how != 'o' && pvt && rr_career_on())
        type_career(s_stage, slot == 27u ? "its start (+0x6C)" : "the HUD's query (+0x34)");
    if (slot == 27u && s_cur == M_RR && prim == s_prim && how != 'o' && pvt && rr_career_on() && ok_va(s_stage)) {
        /* Road Rage's start (+0x6C, 0x25FB0) is single player's with the
         * career's game type on the stage (type_career): each human's takedown
         * targets (+0x1150 -> 0x3C87D4, from the event's stagehed record at
         * [0x735834] + 0x3A0 when one human), its 180 s time limit (+0x13A0,
         * ended by the score update 0x1938F0 with end 2) and the medal steps
         * (+0x1144; Score::Finish 0x1989A0 reads the same record). The track's
         * load put the online track's record back at [0x735834] after our
         * setup (rrc1: targets 0 0 0): the event's record goes in again */
        uint32_t data_was = MEM32(EVENT_DATA);
        if (s_ctx && s_data_buf && data_was != s_data_buf) {
            MEM32(EVENT_DATA) = s_data_buf;
            xnet_hle_log("[SR7] road rage start: event data %08x -> %08x (the event's stagehed record, targets %.0f/%.0f/%.0f)",
                         data_was, s_data_buf, (double)MEMF(s_data_buf + 0x3A0u), (double)MEMF(s_data_buf + 0x3A4u),
                         (double)MEMF(s_data_buf + 0x3A8u));
        }
        call_method(MEM32(pvt + 4u * slot), prim, sp, ab, &a, &d);
        /* the title's medal step runs only with the targets in (one human) */
        s_rr_career = MEM32(P1_CAR + 0x1150u) != 0u && MEM32(0x003C87D4u) != 0u;
        if (!s_rr_career)
            xnet_hle_log("[SR7] road rage start: the title loaded no targets (humans %u, pointer %08x, %d/%d/%d): "
                         "coopwt counts the medal from stagehed this race", MEM32(0x0073A4D0u), MEM32(P1_CAR + 0x1150u),
                         (int)MEM32(0x003C87D4u), (int)MEM32(0x003C87D8u), (int)MEM32(0x003C87DCu));
        xnet_hle_log("[SR7] road rage start as the career's (stage type %08x): humans %u, "
                     "p1 targets %08x (%d/%d/%d), time limit %.1f, laps %d, damage %.2f",
                     MEM32(s_stage + STAGE_TYPE), MEM32(0x0073A4D0u), MEM32(P1_CAR + 0x1150u), (int)MEM32(0x003C87D4u),
                     (int)MEM32(0x003C87D8u), (int)MEM32(0x003C87DCu), (double)MEMF(P1_CAR + 0x13A0u),
                     (int)MEM32(P1_CAR + 0x1394u), (double)MEMF(P1_CAR + 0x16C4u));
    } else if (how != 'o' && pvt)
        call_method(MEM32(pvt + 4u * slot), prim, sp, ab, &a, &d);
    if (how != 'c' && slot == 2u && s_sync && s_released && MEM32(sec + 0x60u) == 6u && s_cur >= M_RACE) {
        /* racing: the career drives the race and its finish; of the online
         * object's update only its session tick runs (0x29A70's first call) */
        session_tick();
        s_cnt_sec[slot]++;
        how = 'c';
    }
    if (how != 'c')
        call_method(MEM32(svt + 4u * slot), sec, sp, ab, &a2, &d2);
    if (how == 'o' || how == 'B') { a = a2; d = d2; }
    s_cnt[slot]++;
    if (how != 'c')
        s_cnt_sec[slot]++;
    seen(slot, from, a, how);
    g_eax = a;
    g_edx = d;
    g_esp = sp + 4u + ab;
}

#define T(n) static void sr7_t##n(void) { slot_call(n); }
#define T10(n) T(n##0) T(n##1) T(n##2) T(n##3) T(n##4) T(n##5) T(n##6) T(n##7) T(n##8) T(n##9)
T(0) T(1) T(2) T(3) T(4) T(5) T(6) T(7) T(8) T(9)
T10(1) T10(2) T10(3) T10(4) T10(5)
T(60) T(61) T(62) T(63) T(64) T(65) T(66) T(67)
#define R(n) sr7_t##n
#define R10(n) R(n##0), R(n##1), R(n##2), R(n##3), R(n##4), R(n##5), R(n##6), R(n##7), R(n##8), R(n##9)
static const bo3_sr7_fn k_thunk[BO3_SR7_SLOTS] = {
    R(0), R(1), R(2), R(3), R(4), R(5), R(6), R(7), R(8), R(9),
    R10(1), R10(2), R10(3), R10(4), R10(5),
    R(60), R(61), R(62), R(63), R(64), R(65), R(66), R(67)
};

/* ---- the flow states' trace: each state object (FLOW + off) has a vtable of
 * one entry, its handler (event, a, b, c; ret 16). Ours logs each call that
 * is not a plain tick, then calls the title's. ---- */
#define FLOW_MGR 0x00567490u
static const uint32_t k_flow_off[BO3_SR7_FLOWS] = { 0x018u, 0x178u, 0x210u, 0x228u, 0x240u, 0x4D8u, 0x030u, 0x1C8u,
                                                     0x090u, 0x0A8u };
static uint32_t s_flow_vt[BO3_SR7_FLOWS], s_flow_ours;
static uint32_t s_flow_seen[BO3_SR7_FLOWS][8];

static void flow_call(uint32_t i)
{
    uint32_t sp = g_esp, ev = MEM32(sp + 4u), a1 = MEM32(sp + 8u), a2 = MEM32(sp + 12u), a3 = MEM32(sp + 16u);
    uint32_t ra = 0, rd = 0, vt = s_flow_vt[i];
    if (ev < 8u && s_flow_seen[i][ev] < 40u && (ev != 0u || s_flow_seen[i][0] < 2u)) {
        s_flow_seen[i][ev]++;
        xnet_hle_log("[SR7] flow state %X event %u (%08x %08x %08x) from %08x, frame %u",
                     k_flow_off[i], ev, a1, a2, a3, MEM32(sp), MEM32(FRAME));
    }
    if (bo3_pause_flow(k_flow_off[i], ev, a1, a2, a3)) {
        /* phase 6 (coopause.c): a choice in the race's pause menu that the
         * other copy hears first (the host's Retry / Quit), or that the host
         * makes for both (the guest's Resume, Retry): not passed on now */
        g_eax = 0;
        g_esp = sp + 20u;
        return;
    }
    if (k_flow_off[i] == 0x210u && ev == 5u && s_post && s_cur >= M_RACE && s_prim && s_sec && ok_va(s_stage)) {
        /* the career's results screen is done: instead of its post-race menu
         * (flow 0x240, single player's Continue / Retry), the online object is
         * the stage's mode again; its update (online state 6) sees every local
         * car finished and goes on as an online race does: its results page
         * (0x178), states 7 and 8, the host's go-on word, the autosave */
        uint32_t sec = s_sec;
        MEM32(s_stage + STAGE_MODE) = sec;
        restore("the career's results are over: the online post-race");
        xnet_hle_log("[SR7] post-race: stage mode %08x (online state %u), flow 0x210's exit not passed on",
                     sec, MEM32(sec + 0x60u));
        g_eax = 0;
        g_esp = sp + 20u;
        return;
    }
    if (vt)
        call_method(MEM32(vt), g_ecx, sp, 16u, &ra, &rd);
    g_eax = ra;
    g_edx = rd;
    g_esp = sp + 20u;
}
#define F(n) static void sr7_f##n(void) { flow_call(n); }
F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9)
static const bo3_sr7_fn k_fthunk[BO3_SR7_FLOWS] = { sr7_f0, sr7_f1, sr7_f2, sr7_f3, sr7_f4, sr7_f5, sr7_f6, sr7_f7,
                                                    sr7_f8, sr7_f9 };

static void flow_trace_install(void)
{
    uint32_t i;
    if (s_flow_ours)
        return;
    s_flow_ours = title_alloc(BO3_SR7_FLOWS * 8u);
    if (!s_flow_ours)
        return;
    for (i = 0; i < BO3_SR7_FLOWS; i++) {
        uint32_t obj = FLOW_MGR + k_flow_off[i];
        s_flow_vt[i] = MEM32(obj);
        /* two entries each: ours, then the class's second (a derived state
         * calls its base's handler through it: 0x675D0, state 0x30, jumps
         * to [vt + 4] = 0x67820) */
        MEM32(s_flow_ours + 8u * i) = BO3_SR7_FVA_BASE + 4u * i;
        MEM32(s_flow_ours + 8u * i + 4u) = ok_va(s_flow_vt[i]) ? MEM32(s_flow_vt[i] + 4u) : 0;
        MEM32(obj) = s_flow_ours + 8u * i;
    }
    xnet_hle_log("[SR7] flow trace on (%u states)", BO3_SR7_FLOWS);
}

int bo3_sr7_career_on(void)
{
    return s_cur >= M_RACE && s_prim && s_sec;
}

int bo3_sr7_flow_send(uint32_t off, uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3)
{
    uint32_t i, sp0 = g_esp, a = g_eax, d = g_edx, sp, ra = 0, rd = 0;
    for (i = 0; i < BO3_SR7_FLOWS && k_flow_off[i] != off; i++)
        ;
    if (i == BO3_SR7_FLOWS || !ok_va(s_flow_vt[i]))
        return 0;
    /* the stack a flow manager's call leaves: return address, 4 arguments */
    sp = (sp0 - 0x40u) & ~3u;
    MEM32(sp) = 0;
    MEM32(sp + 4u) = ev;
    MEM32(sp + 8u) = a1;
    MEM32(sp + 12u) = a2;
    MEM32(sp + 16u) = a3;
    call_method(MEM32(s_flow_vt[i]), FLOW_MGR + off, sp, 16u, &ra, &rd);
    g_esp = sp0;
    g_eax = a;
    g_edx = d;
    return 1;
}

bo3_sr7_fn bo3_sr7_lookup(uint32_t va)
{
    if (va >= BO3_SR7_FVA_BASE && va < BO3_SR7_FVA_BASE + BO3_SR7_FLOWS * 4u && !(va & 3u))
        return k_fthunk[(va - BO3_SR7_FVA_BASE) / 4u];
    if (va < BO3_SR7_VA_BASE || va >= BO3_SR7_VA_BASE + BO3_SR7_SLOTS * 4u || (va & 3u))
        return 0;
    return k_thunk[(va - BO3_SR7_VA_BASE) / 4u];
}

void bo3_sr7_flip(void)
{
    static unsigned long long next;
    static uint32_t last60 = 0xFFFFFFFFu, last40 = 0xFFFFFFFFu, lastph = 0xFFFFFFFFu, last5d = 0xFFu;
    static unsigned long long dumped;
    unsigned long long now;
    uint32_t v, k, np;
    char line[1400];
    int o = 0;
    if (s_cur <= M_OFF)
        return;
    if (s_prim && (!ok_va(s_stage) || MEM32(s_stage + STAGE_MODE) != s_prim || MEM32(s_prim) != s_vt))
        restore("the stage's mode changed");
    v = MEM32(OBJ_ONLINE + 0x60u);
    if (v != last60) {
        xnet_hle_log("[SR7] online object state %d -> %u (frame %u, wall ms %llu)", (int)last60, v, MEM32(FRAME), wall_ms());
        last60 = v;
    }
    if (MEM8(OBJ_ONLINE + 0x5Du) != last5d) {
        last5d = MEM8(OBJ_ONLINE + 0x5Du);
        xnet_hle_log("[SR7] online object go-on byte +5D = %u", last5d);
    }
    if (s_cur >= M_RACE) {
        v = MEM32((s_cur == M_RACE ? OBJ_RACE : OBJ_RR) + 0x40u);
        if (v != last40) {
            xnet_hle_log("[SR7] career object state %d -> %u (frame %u)", (int)last40, v, MEM32(FRAME));
            last40 = v;
        }
    }
    v = MEM32(P1_CAR + 0x134Cu);
    if (v != lastph) {
        xnet_hle_log("[SR7] p1 phase %d -> %u (frame %u, wall ms %llu)", (int)lastph, v, MEM32(FRAME), wall_ms());
        lastph = v;
    }
    now = sr7_ms();
    if (now < next)
        return;
    next = now + 2000;
    if (!s_prim && !s_send_n && !s_recv_n)
        return;
    o += snprintf(line + o, sizeof line - o, "[SR7] 2s: stage mode %08x; send %ld (%ld B) recv %ld (%ld B); online +60 %u +5C %u +5D %u; p1 phase %u; peers",
                  ok_va(MEM32(STAGE_PTR)) ? MEM32(MEM32(STAGE_PTR) + STAGE_MODE) : 0,
                  take(&s_send_n), take(&s_send_b), take(&s_recv_n), take(&s_recv_b),
                  MEM32(OBJ_ONLINE + 0x60u), MEM8(OBJ_ONLINE + 0x5Cu), MEM8(OBJ_ONLINE + 0x5Du),
                  MEM32(P1_CAR + 0x134Cu));
    np = MEM32(NPEERS);
    for (k = 0; k < np && k < 8; k++) {
        uint32_t P = MEM32(PEERS + 4u * k);
        if (ok_va(P))
            o += snprintf(line + o, sizeof line - o, " %u:link %u silent %u", k, MEM32(P + 0x4F0u), MEM8(P + 0x4D8Cu));
    }
    o += snprintf(line + o, sizeof line - o, "; slots");
    for (k = 0; k < BO3_SR7_SLOTS && o < (int)sizeof line - 24; k++)
        if (s_cnt[k]) {
            o += snprintf(line + o, sizeof line - o, " %u:%u", k, s_cnt[k]);
            if (s_cnt_sec[k] && s_cnt_sec[k] != s_cnt[k])
                o += snprintf(line + o, sizeof line - o, "/%u", s_cnt_sec[k]);
            s_cnt[k] = s_cnt_sec[k] = 0;
        }
    xnet_hle_log("%s", line);
    /* every 30 s: each (slot, caller) seen and how often */
    if (now - dumped >= 30000 && s_nseen) {
        int i;
        dumped = now;
        o = snprintf(line, sizeof line, "[SR7] callers:");
        for (i = 0; i < s_nseen; i++) {
            if (o > (int)sizeof line - 32) {
                xnet_hle_log("%s", line);
                o = snprintf(line, sizeof line, "[SR7] callers:");
            }
            o += snprintf(line + o, sizeof line - o, " %u@%x x%u", s_seen[i].slot, s_seen[i].from, s_seen[i].n);
        }
        xnet_hle_log("%s", line);
    }
}

void bo3_sr7_peek(void)
{
#if SR7_TESTS
    static int init, n, ev[8], last[8];
    uint32_t prof;
    int k;
    if (!init) {
        const char *e = getenv("TAKEDAWN_COOP_PEEK");
        init = 1;
        while (e && *e && n < 8) {
            ev[n] = atoi(e);
            last[n++] = -99;
            e = strchr(e, ',');
            if (e) e++;
        }
    }
    if (!n || !g_xbox_mem_offset)
        return;
    prof = MEM32(0x0044D2DCu);      /* the profile (coopwt.c CW_PROFILE_PTR) */
    if (!ok_va(prof))
        return;
    for (k = 0; k < n; k++) {
        int m = ev[k] >= 0 && ev[k] < 0x49 ? (int8_t)MEM8(prof + 0x386u + (uint32_t)ev[k]) : -99;
        if (m != last[k]) {
            last[k] = m;
            xnet_hle_log("[SR7] peek: event %d medal %d", ev[k], m);
        }
    }
#endif
}
