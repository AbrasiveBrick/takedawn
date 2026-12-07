/*
 * coopresult.c - World Tour co-op, plan phase 4: one result for the race on
 * both copies, and the career's own results and medal from it. PAL. Behind
 * TAKEDAWN_COOP_SYNC=1 (synced rivals) on a co-op career Race.
 *
 * What the title does (PAL, notes in tools/headless/coop/README.md "Phase 4"):
 * - A racer finishes through 0x18E350 (eax the racer, one stack argument, the
 *   end: 1 normal, 2..6 the career's others): the mode's +0x7C, then the
 *   score object (racer + 0x10D0) is frozen at racer + 0x16D0 (0x32 dwords;
 *   +0 the place, +8 the end, +0xC the race time), and a normal end takes the
 *   place from the finish counter [0x73A49C]: the order racers finish on
 *   THIS copy. Lap counting (0x194900) never finishes a network racer (kind 2).
 * - Online, a car's owner sends its finish: 0x2A870 builds the 48-byte result
 *   with 0x102EE0 (ecx the frozen result, eax the record) into every peer's
 *   message slot (P + 0xB88, type 0xC). The receiver's 0xFDF00 adds the sender
 *   to the session's results table (0x5A3490, one entry per id, a second one
 *   ignored), unpacks the record into its network racer (0x102F60: eax the
 *   score object, ecx the record) and finishes it with the owner's end and
 *   time (0x18E350). 0x76470 then takes the place from the times (0x2B610)
 *   and writes it to racer + 0x10D0 and + 0x16D0 before the results (0x62170).
 * - The career Race's update (0x248D0) runs its results (0x62170(0x463F98):
 *   the medal from the place at [0x73BBB0], 1st gold .. 3rd bronze, made
 *   pending by 0x1E0E0 and stored by 0x1BF80) and its results screen as soon
 *   as every local player has finished (racer + 0x134C == 3).
 *
 * So each copy alone would place its racers in the order their finishes
 * reach it. Here:
 * - Each copy's human: at its finish the title's own 0x2A870 sends its result
 *   (the other copy's 0xFDF00 finishes its network racer with it). The online
 *   object would send it again at the post-race: 0xFDF00 drops the second.
 * - The host's rivals: at each one's finish the host builds its result with
 *   the title's 0x102EE0 and sends it (TKAI kind 4, resent until the guest
 *   acks it); the guest's proxy is finished as 0xFDF00 finishes a peer's
 *   racer (0x102F60, 0x18E350), its own peer having no id of its own.
 * - The host referees (coop.h coop_board): owner-stamped times, its own clock
 *   and the guest's (TKAI kind 5, 10 Hz); each place once final goes to the
 *   guest in a RESULT (coop.c, the side channel, acked). Both copies write
 *   the places to racer + 0x10D0 and + 0x16D0 as 0x76470 does.
 * - The career's update waits (coopsr7.c, bo3_res_hold) from the local
 *   human's finish until its place is final, running only each racer's score
 *   update (0x1938F0, the loop its own update ends with) and the session
 *   tick; then its results run on the shared place: medal, results screen.
 * - The host leaves before the guest's place is final: the guest's race is
 *   over, no result, no medal (Tanguy, 2026-12-04).
 */
#include "coopwt.h"
#include "coop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#define RES_BUILT BO3_COOPWT_AVAILABLE

extern void BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)(void);   /* the title heap's alloc */
extern void sub_0002A870(void);     /* the online finish: our result to every peer */
extern void sub_00102EE0(void);     /* a result record from a frozen result */
extern void sub_00102F60(void);     /* a result record into a score object */
extern void sub_0018E350(void);     /* a racer finishes */
extern void sub_001938F0(void);     /* a score object's update */
#if RES_BUILT && !defined(BO3_RELEASE_BUILD)
extern void sub_00067650(void);     /* the race's pause-menu actions (ecx the code; 0xB Quit) */
#endif
extern int bo3_sync_on(void);
extern int bo3_link_send(const void *buf, int len);
extern int bo3_coopwt_result_send(const uint8_t *place, uint8_t final);
extern int bo3_coopwt_result_get(uint8_t *place, uint8_t *final);

#define PEERS     0x00572C98u
#define NPEERS    0x00572CB8u
#define HOST_ID   0x00572D10u       /* the session's host */
#define MY_ID     0x00572D08u
#define RACERS    0x0073A4B8u
#define NRACERS   0x0073A4ACu
#define P1        0x0073A4E0u       /* the local human's racer */
#define FRAME     0x004A20A4u
#define R_S       0x10D0u           /* the score object */
#define R_RS      0x16D0u           /* its frozen result */
#define R_PHASE   0x134Cu           /* 1 before the go, 2 racing, 3 finished */
#define R_KIND    0x1920u           /* 0 local human, 1 AI, 2 network */
#define R_IDX     0x19BCu
#define S_CLOCK   0x0Cu
#define RS_END    0x08u
#define RS_TIME   0x0Cu
#define REC_LEN   0x30u
#define BIG       1.0e30f

static int s_role;                  /* 1 host, 2 guest; 0 off */
static int s_started, s_sent_mine, s_abandon, s_gone_after, s_n;
static uint32_t s_scratch, s_host_p, s_host_id;
static coop_board s_board;
static uint8_t s_place[COOP_RACERS], s_final, s_applied[COOP_RACERS];
static uint8_t s_fin_logged;
/* host: the rivals' results to the guest, until acked */
static uint8_t s_ai_rec[COOP_RACERS][REC_LEN], s_ai_have;
static volatile uint8_t s_guest_acked;
static volatile float s_guest_mark;
static volatile int s_guest_mark_in;
/* guest: the host's rivals' results as they came (any thread) */
static uint8_t s_in_rec[COOP_RACERS][REC_LEN];
static volatile uint8_t s_in_have;
static uint8_t s_in_done;
static long s_hold_frames;

static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }

static unsigned long long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}

static uint32_t title_alloc(uint32_t size)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, p;
    PUSH32(g_esp, 0x53455254u);     /* "TRES" */
    PUSH32(g_esp, size);
    PUSH32(g_esp, 0);
    BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)();
    p = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp;
    return p;
}

/* a title function with eax / ecx and stack arguments (stdcall); eax back */
static uint32_t call_regs(void (*fn)(void), uint32_t eax, uint32_t ecx, const uint32_t *args, int n)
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

static uint32_t racer(int idx)
{
    uint32_t r;
    if (idx < 0 || idx >= COOP_RACERS || (uint32_t)idx >= MEM32(NRACERS))
        return 0;
    r = MEM32(RACERS + 4u * (uint32_t)idx);
    return ok_va(r) ? r : 0;
}

static int finished(uint32_t r) { return r && MEM32(r + R_PHASE) == 3u; }

static uint32_t peer0(void)
{
    uint32_t np = MEM32(NPEERS), k;
    for (k = 0; k < np && k < 8u; k++)
        if (ok_va(MEM32(PEERS + 4u * k)))
            return MEM32(PEERS + 4u * k);
    return 0;
}

int bo3_res_on(void) { return s_role != 0; }

/* the race's setup (coopsync.c's bo3_sync_racers calls it): role 1 host, 2 guest */
void bo3_res_begin(int role)
{
    s_role = RES_BUILT && bo3_sync_on() ? role : 0;
    s_started = s_sent_mine = s_abandon = s_gone_after = 0;
    s_final = s_ai_have = s_in_done = s_fin_logged = 0;
    s_in_have = 0;
    s_guest_acked = 0;
    s_guest_mark = 0.f;
    s_guest_mark_in = 0;
    s_hold_frames = 0;
    s_host_p = s_host_id = 0;
    memset(s_place, 0, sizeof s_place);
    memset(s_applied, 0, sizeof s_applied);
    if (s_role)
        xnet_hle_log("[RESULT] %s: one result for the race (owner-stamped times, the host referees)",
                     s_role == 1 ? "host" : "guest");
}

/* TKAI version 2, kinds 4 (host: rivals' results) and 5 (guest: its clock,
 * the results it applied); from the recvfrom hook, any thread */
int bo3_res_take(const void *buf, int len)
{
    const uint8_t *b = buf;
    int n, k;
    if (len < 20)
        return 1;
    if (b[6] == 4 && s_role == 2) {
        n = b[5];
        for (k = 0; k < n && 16 + (k + 1) * 52 <= len; k++) {
            const uint8_t *e = b + 16 + k * 52;
            int r = e[0];
            if (r < 2 || r >= COOP_RACERS || (s_in_have >> r & 1))
                continue;
            memcpy(s_in_rec[r], e + 4, REC_LEN);
            s_in_have |= (uint8_t)(1u << r);
        }
    } else if (b[6] == 5 && s_role == 1) {
        float m;
        memcpy(&m, b + 12, 4);
        s_guest_mark = m;
        s_guest_mark_in = 1;
        s_guest_acked |= b[16];
    }
    return 1;
}

/* the places that are final and whose racer has finished here: into its
 * score object and its frozen result, as 0x76470 does */
static void apply_places(void)
{
    int i;
    for (i = 0; i < s_n; i++) {
        uint32_t r = racer(i);
        if (!(s_final >> i & 1) || !finished(r))
            continue;
        if (MEM16(r + R_S) != s_place[i] || MEM16(r + R_RS) != s_place[i]) {
            if (!s_applied[i] || MEM16(r + R_RS) != s_place[i])
                xnet_hle_log("[RESULT] racer %d: place %u (this copy had %d), time %.3f, end %u, frame %u", i,
                             s_place[i], (int16_t)MEM16(r + R_RS), (double)MEMF(r + R_RS + RS_TIME),
                             MEM32(r + R_RS + RS_END), MEM32(FRAME));
            MEM16(r + R_S) = s_place[i];
            MEM16(r + R_RS) = s_place[i];
        }
        s_applied[i] = 1;
    }
}

static void host_step(void)
{
    static unsigned long long next;
    unsigned long long now = mono_ms();
    float mark = BIG;
    int i, got;
    uint8_t d[16 + 4 * 52];
    int n = 0;
    for (i = 0; i < s_n; i++) {
        uint32_t r = racer(i);
        if (!r)
            continue;
        if (finished(r)) {
            if (!s_board.fin[i]) {
                uint32_t end = MEM32(r + R_RS + RS_END);
                bo3_board_finish(&s_board, i, MEMF(r + R_RS + RS_TIME), end == 1u);
                xnet_hle_log("[RESULT] host: racer %d finished: time %.3f (its owner's), end %u, here place %d, frame %u",
                             i, (double)MEMF(r + R_RS + RS_TIME), end, (int16_t)MEM16(r + R_RS), MEM32(FRAME));
            }
            if (i >= 2 && !(s_ai_have >> i & 1) && s_scratch) {
                /* the rival's result, built by the title's own builder */
                memset((void *)XBOX_PTR(s_scratch), 0, 0x40u);
                call_regs(sub_00102EE0, s_scratch, r + R_RS, NULL, 0);
                memcpy(s_ai_rec[i], (const void *)XBOX_PTR(s_scratch), REC_LEN);
                s_ai_have |= (uint8_t)(1u << i);
            }
        } else if (i != 1 && MEMF(r + R_S + S_CLOCK) < mark)
            mark = MEMF(r + R_S + S_CLOCK);     /* the host's race clock */
    }
    bo3_board_mark(&s_board, 0, mark);
    if (s_guest_mark_in)
        bo3_board_mark(&s_board, 1, s_guest_mark);
    if (!s_board.gone[1] && !peer0()) {
        bo3_board_gone(&s_board, 1);
        xnet_hle_log("[RESULT] host: the guest left: its racer never finishes");
    }
    if ((got = bo3_board_settle(&s_board)) != 0) {
        for (i = 0; i < s_n; i++)
            if (got >> i & 1) {
                s_place[i] = s_board.place[i];
                xnet_hle_log("[RESULT] host: racer %d's place is final: %u (time %.3f)", i, s_place[i],
                             (double)s_board.t[i]);
            }
        s_final = s_board.final;
    }
    bo3_coopwt_result_send(s_place, s_final);
    apply_places();
    /* the rivals' results to the guest, 10 Hz, until each is acked */
    if (now < next)
        return;
    next = now + 100;
    memset(d, 0, sizeof d);
    memcpy(d, "TKAI", 4);
    d[4] = 2;
    d[6] = 4;
    for (i = 2; i < s_n; i++)
        if ((s_ai_have >> i & 1) && !(s_guest_acked >> i & 1)) {
            d[16 + n * 52] = (uint8_t)i;
            memcpy(d + 16 + n * 52 + 4, s_ai_rec[i], REC_LEN);
            n++;
        }
    d[5] = (uint8_t)n;
    if (n)
        bo3_link_send(d, 16 + n * 52);
}

static void guest_step(void)
{
    static unsigned long long next;
    unsigned long long now = mono_ms();
    uint8_t place[COOP_RACERS], final = 0, have = s_in_have, d[20];
    uint32_t me = racer(1);
    int i;
    /* the host's rivals' results, as the title finishes a peer's racer */
    for (i = 2; i < s_n; i++) {
        uint32_t r = racer(i);
        if (!(have >> i & 1) || (s_in_done >> i & 1) || !r)
            continue;
        s_in_done |= (uint8_t)(1u << i);
        if (MEM32(r + R_KIND) != 2u || finished(r)) {
            xnet_hle_log("[RESULT] guest: racer %d's result came, the racer is kind %u phase %u: left", i,
                         MEM32(r + R_KIND), MEM32(r + R_PHASE));
            continue;
        }
        {
            uint32_t rec = s_scratch + 0x40u, end, arg[1];
            memcpy((void *)XBOX_PTR(rec), s_in_rec[i], REC_LEN);
            end = MEM32(rec + 4u);
            call_regs(sub_00102F60, r + R_S, rec, NULL, 0);
            arg[0] = end;
            call_regs(sub_0018E350, r, 0, arg, 1);
            xnet_hle_log("[RESULT] guest: the host's racer %d finished: time %.3f, end %u, here place %d, frame %u", i,
                         (double)MEMF(r + R_RS + RS_TIME), end, (int16_t)MEM16(r + R_RS), MEM32(FRAME));
        }
    }
    if (bo3_coopwt_result_get(place, &final)) {
        for (i = 0; i < s_n; i++)
            if ((final >> i & 1) && !(s_final >> i & 1)) {
                s_place[i] = place[i];
                xnet_hle_log("[RESULT] guest: racer %d's place from the host: %u", i, place[i]);
            }
        s_final |= final;
    }
    apply_places();
    /* the host left before our place was final. While our human still
     * races: the race is over for us (no result, no medal). Once our human
     * has finished (its result sent), the host leaving is not a mid-race
     * leave (a Road Rage host that wrecked early and went back to re-make
     * the game, stay-together): our place stays the one we have, the
     * results go on, staying together is untouched. */
    if (!s_abandon && !s_gone_after && !(s_final >> 1 & 1)) {
        uint32_t p = peer0();
        if (!p || p != s_host_p || (MEM32(HOST_ID) != s_host_id && MEM32(HOST_ID) == MEM32(MY_ID))) {
            if (s_sent_mine) {      /* our human finished, its result sent (the racer may be gone by now) */
                s_gone_after = 1;
                xnet_hle_log("[RESULT] guest: the host left after our finish (peer %08x, host id %08x -> %08x, "
                             "ours %08x): not mid-race; our place stays %d", p, s_host_id, MEM32(HOST_ID),
                             MEM32(MY_ID), (int16_t)MEM16(P1 + R_RS));
            } else {
                s_abandon = 1;
                xnet_hle_log("[RESULT] guest: the host left mid-race (peer %08x, host id %08x -> %08x, ours %08x): "
                             "no result, no medal", p, s_host_id, MEM32(HOST_ID), MEM32(MY_ID));
            }
        }
    }
    /* our clock and the results we applied, 10 Hz */
    if (now < next)
        return;
    next = now + 100;
    memset(d, 0, sizeof d);
    memcpy(d, "TKAI", 4);
    d[4] = 2;
    d[6] = 5;
    {
        float m = me && !finished(me) ? MEMF(me + R_S + S_CLOCK) : BIG;
        memcpy(d + 12, &m, 4);
    }
    d[16] = s_in_done;
    bo3_link_send(d, sizeof d);
}

/* Test switch TAKEDAWN_COOP_TEST_HOSTQUIT=s (not in release builds): the
 * host leaves s seconds into the race, once. "s": the pause menu's Quit, its
 * Yes (the action 0x67650 runs with code 0xB after the fade: the race module
 * is left, the flow goes to the online lobby path). "sk": the host's program
 * ends there (_Exit: the link just stops, as a crash or a pulled cable).
 * The guest's side is the test: its abandon line, then the race ended the
 * online race's way (coopsr7.c, host_gone_end), no medal. */
#if RES_BUILT && !defined(BO3_RELEASE_BUILD)
static void test_hostquit(uint32_t phase)
{
    static int secs = -2, hard, done;
    static unsigned long long t0;
    if (secs == -2) {
        const char *e = getenv("TAKEDAWN_COOP_TEST_HOSTQUIT");
        secs = e && *e ? atoi(e) : -1;
        hard = e && strchr(e, 'k') != NULL;
    }
    if (secs < 0 || done || s_role != 1 || phase != 2u)
        return;
    if (!t0) {
        t0 = mono_ms();
        return;
    }
    if (mono_ms() - t0 < (unsigned long long)secs * 1000ull)
        return;
    done = 1;
    if (hard) {
        xnet_hle_log("[RESULT] host: TAKEDAWN_COOP_TEST_HOSTQUIT: the program ends now (frame %u)", MEM32(FRAME));
        _Exit(0);
    }
    xnet_hle_log("[RESULT] host: TAKEDAWN_COOP_TEST_HOSTQUIT: the pause menu's Quit (0x67650, code 0xB), frame %u",
                 MEM32(FRAME));
    call_regs(sub_00067650, 0, 0xBu, NULL, 0);
}
#else
static void test_hostquit(uint32_t phase) { (void)phase; }
#endif

/* every flip (online.c, after bo3_sync_flip) */
void bo3_res_flip(void)
{
    uint32_t phase;
    if (!s_role || !g_xbox_mem_offset)
        return;
    phase = MEM32(P1 + R_PHASE);
    if (!s_started) {
        uint8_t owner[COOP_RACERS] = { 0, 1, 0, 0, 0, 0 };
        /* not 3: at a stay-together race's setup our racer still holds the
         * last race's finish (phase 3, its RS) until the race resets it
         * (p4b: race 2's setup re-sent race 1's result) */
        if (phase < 1u || phase > 2u)
            return;
        s_started = 1;
        s_n = (int)MEM32(NRACERS) < COOP_RACERS ? (int)MEM32(NRACERS) : COOP_RACERS;
        bo3_board_begin(&s_board, s_n, owner);
        if (!s_scratch)
            s_scratch = title_alloc(0x100u);
        s_host_p = peer0();
        s_host_id = MEM32(HOST_ID);
        {
            int i;
            for (i = 0; i < s_n; i++) {
                uint32_t r = racer(i);
                if (r && MEM8(r + R_IDX) != (uint8_t)i)
                    xnet_hle_log("[RESULT] racer list %d holds racer index %u", i, MEM8(r + R_IDX));
            }
        }
        xnet_hle_log("[RESULT] %s: %d racers, the partner %08x, host id %08x", s_role == 1 ? "host" : "guest", s_n,
                     s_host_p, s_host_id);
    }
    if (!s_scratch)
        return;
    test_hostquit(phase);
    if (phase == 3u && !s_sent_mine && !s_abandon) {
        /* our human finished: the title's own online finish sends its result
         * to the partner (its 0xFDF00 finishes our network racer there) */
        uint32_t al;
        s_sent_mine = 1;
        al = call_regs(sub_0002A870, 0, 0, NULL, 0) & 0xFFu;
        xnet_hle_log("[RESULT] %s: finished (time %.3f, end %u, here place %d): our result sent by 0x2A870 (%u), frame %u",
                     s_role == 1 ? "host" : "guest", (double)MEMF(P1 + R_RS + RS_TIME), MEM32(P1 + R_RS + RS_END),
                     (int16_t)MEM16(P1 + R_RS), al, MEM32(FRAME));
    }
    if (s_role == 1)
        host_step();
    else
        guest_step();
}

/* the local human's racer index */
static int mine(void) { return s_role == 1 ? 0 : 1; }

/* coopsr7.c, before the career Race's update: 1 while the local human has
 * finished and its place is not final (or the host left: for good) */
int bo3_res_hold(void)
{
    if (!s_role || !s_started || MEM32(P1 + R_PHASE) != 3u)
        return 0;
    if (s_abandon)
        return 1;
    if (s_gone_after)
        return 0;               /* the host left after our finish: no shared place will come */
    return !(s_final >> mine() & 1) || !s_applied[mine()];
}

/* the hold's frame: what the career's update ends with, each racer's score
 * update (0x248D0's last loop, 0x24CBB) */
void bo3_res_hold_frame(void)
{
    uint32_t n = MEM32(NRACERS), i;
    if (!s_hold_frames++)
        xnet_hle_log("[RESULT] the career's results wait for the shared place (frame %u)", MEM32(FRAME));
    for (i = 0; i < n && i < 8u; i++) {
        uint32_t r = MEM32(RACERS + 4u * i);
        if (ok_va(r))
            call_regs(sub_001938F0, r + R_S, 0, NULL, 0);
    }
    if (!s_fin_logged && !bo3_res_hold()) {
        s_fin_logged = 1;
        xnet_hle_log("[RESULT] the place is in after %ld held frames", s_hold_frames);
    }
}

/* coopsr7.c: 1 on the guest once the host left before our place was final
 * (its race is then ended the title's own way, bo3_sr7's host-left step) */
int bo3_res_abandoned(void)
{
    return s_role == 2 && s_abandon;
}

/* coopwt.c: the local human's shared place (1-based), 0 not yet; -1 the
 * race is over without one (the host left) */
int bo3_res_place(void)
{
    if (!s_role)
        return 0;
    if (s_abandon)
        return -1;
    if ((s_final >> mine() & 1) && s_applied[mine()])
        return s_place[mine()];
    /* the host left after our finish: the place the title gave us */
    return s_gone_after ? (int16_t)MEM16(P1 + R_RS) : 0;
}

/* co-op Road Rage (coopsr7.c, coopwt.c): the title's two-human rule. The
 * career Road Rage update (0x25460) races on while some human has not
 * finished; in co-op the other human is the partner's racer here (host: racer
 * 1, guest: racer 0, kind 2), which its own [0x73A4D0] loop does not see.
 * 1 while the partner's racer has not finished here and the partner is still
 * in the race (host: the board's gone flag; guest: not abandoned) */
int bo3_res_partner_racing(void)
{
    uint32_t r;
    if (!s_role || !s_started)
        return 0;
    if (s_role == 1 ? s_board.gone[1] != 0 : s_abandon != 0)
        return 0;
    r = racer(s_role == 1 ? 1 : 0);
    return r && !finished(r);
}
