/*
 * coopause.c - World Tour co-op, plan phase 6: the race's pause and its
 * Retry on both copies, through the career's own pause (PAL, career base,
 * TAKEDAWN_COOP_SYNC=1: the events ride coopsync.c's acked race-link events).
 *
 * How the career pauses (static reading, README "Phase 6: pause and retry"):
 * - The career's update (Race 0x248D0 at 0x24B7B, racing, not paused,
 *   [0x753043] 0) asks for a pause when a pad in use (0x4CFE10, 2 slots of
 *   0x24) presses Start (0x17AF0): [0x4D56A0] = the pad.
 * - The game's frame (0x16FB0, first thing) takes the ask: [0x4D569C] = the
 *   pad (paused), the sound paused (0x1B5AA0), the race stops (no sim steps);
 *   a paused frame runs the flow (0x17120) and the network session's pumps.
 *   The flow puts up the pause menu (0x559704).
 * - The menu's answer is the flow state's event 5 with the choice's code
 *   (state 0x90, handler 0x6B760: 6 Resume, 7 / 8 Retry, 0xB Quit; state
 *   0x30, 0x675D0 -> 0x67650: 6 Resume, 9 Retire, 0xB Quit). After any of
 *   them 0x6B760 asks for the end of the pause: [0x4D56A4] = [0x4D569C], which
 *   the next frame takes (only from the pad that paused).
 * - Retry (7 / 8) is the stage's event sequence (stage + 0x1BC, 0x4D5590 for
 *   a race the game record started, 0x5FCD0), its method +0x18 (0x2DBC0:
 *   back to the sequence's first stage, 0x2DC70: the stage's keys, module
 *   step [0x4D56D4] = 8 (this race again), flow 0x37AAA797:0x94413FA7): the
 *   race is loaded again; the online object's own start runs again with it.
 *
 * Co-op (Tanguy: the host picks, the guest follows):
 * - Either human's Start pauses both. The host's pause goes as the career's
 *   does and the host tells the guest (EV_PAUSE); the guest's Start is an ask
 *   (EV_ASK_PAUSE: the guest's own ask is taken back), the host pauses as if
 *   its own pad had asked, then tells the guest. Every pause and end of pause
 *   starts on the host, so both race clocks stop and start one trip apart in
 *   the same direction (the same race time on both after the pause).
 * - Resume: the host's ends the pause there (the title's) and tells the
 *   guest (EV_RESUME): the guest answers its own menu with Resume (the
 *   title's handler, as the menu would). The guest's Resume is an ask
 *   (EV_ASK_RESUME): the host answers its own menu with Resume, then as above.
 * - Retry: the host's only (the guest's is not taken: its menu stays). The
 *   host's choice waits for the guest's ack of EV_RETRY (at most 2 s), then
 *   the host's handler runs it; the guest runs the same code in its own menu
 *   as it gets it. Both load the race again; the race-link events start over
 *   with a new race id (bo3_pause_attempt).
 * - Quit: the host's waits for the ack of EV_QUIT like a Retry, then leaves
 *   as before; the guest ends its pause (Resume) so its race runs again and
 *   the host-left ending (coopsr7.c host_gone_end, PR 11) can run. The
 *   guest's Quit is its own (it leaves). A pause the host cannot end any
 *   more (bo3_res_abandoned) ends on the guest the same way.
 */
#include "coopause.h"
#include "coopsr7.h"
#include "coopwt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#define PAUSE_BUILT BO3_COOPWT_AVAILABLE

/* PAL addresses (README "Phase 6") */
#define PAUSED_BY  0x004D569Cu      /* game 0x4A74C0 + 0x2E1DC: the pad that paused, -1 none */
#define PAUSE_ASK  0x004D56A0u      /* + 0x2E1E0: a pause asked (the career's update on Start) */
#define RESUME_ASK 0x004D56A4u      /* + 0x2E1E4: the end of the pause asked (the pause menu) */
#define PADS       0x004CFE10u      /* the pads the career's update reads Start from (2 x 0x24, byte 0 in use) */
#define FLOW_MGR   0x00567490u
#define FLOW_CUR   0x00567494u      /* the flow's current state object */
#define MENU_PAUSE 0x00559704u      /* the pause menu (0x861C0's ebx) */
#define P1_PHASE   (0x0073A4E0u + 0x134Cu)
#define FRAME      0x004A20A4u
#define NONE       0xFFFFFFFFu

enum { EV_PAUSE = BO3_PAUSE_EV0, EV_RESUME, EV_RETRY, EV_QUIT, EV_ASK_PAUSE, EV_ASK_RESUME, EV_END };
enum { A_NONE, A_RESUME, A_RETRY, A_QUIT };
static const char *const k_act[4] = { "none", "Resume", "Retry", "Quit" };
static const char *const k_ev[EV_END - BO3_PAUSE_EV0] = {
    "pause", "end of pause", "retry", "quit", "pause asked", "end of pause asked"
};

/* the race's pause menus: the flow state, its codes */
static const struct { uint32_t off, resume, retry, retry2, quit; } k_menu[2] = {
    { 0x090u, 6u, 7u, 8u, 0xBu },           /* 0x6B760 */
    { 0x030u, 6u, 0u, 0u, 0xBu },           /* 0x675D0 (+0x58 0) -> 0x67650; 9 Retire, 0x40 class 6 only */
};

extern int bo3_res_abandoned(void);         /* coopresult.c: the host left before our place was final */

static int s_role;                          /* 1 host, 2 guest, this race */
static unsigned s_attempt;                  /* retries this session (both copies count the same) */
static int s_told;                          /* host: the guest was told we are paused */
static int s_our_pause, s_our_resume;       /* a pause / an end of pause we asked of the title for the other copy */
static unsigned long long s_our_pause_t, s_our_resume_t, s_asked_t, s_asked_res_t;
static int s_act;                           /* an answer for our pause menu: the host's word (guest), the guest's ask (host) */
static uint32_t s_act_code;
static unsigned long long s_act_t, s_act_log;
static int s_hold;                          /* host: its own Retry / Quit, waiting for the guest's ack */
static uint32_t s_hold_id, s_hold_code, s_hold_off;
static unsigned long long s_hold_t, s_hold_log;
static uint32_t s_a1 = MENU_PAUSE, s_a3;    /* the menu's last event 5 (its other two arguments) */
static uint32_t s_last_by = NONE;
static int s_injecting;

static unsigned long long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}

static const char *who(void) { return s_role == 1 ? "host" : "guest"; }

const char *bo3_pause_ev_name(int type)
{
    return type >= BO3_PAUSE_EV0 && type < EV_END ? k_ev[type - BO3_PAUSE_EV0] : "?";
}

unsigned bo3_pause_attempt(void) { return s_attempt; }

void bo3_pause_begin(int role)
{
    s_role = PAUSE_BUILT ? role : 0;
    s_told = s_our_pause = s_our_resume = 0;
    s_act = A_NONE;
    s_hold = 0;
    s_last_by = NONE;
    s_asked_t = s_asked_res_t = 0;
    if (s_role)
        xnet_hle_log("[PAUSE] %s: the pause and the retry shared (attempt %u)", who(), s_attempt);
}

/* the pad our human uses (the career's update's slot), for a pause asked on
 * its behalf: the menu answers that pad, the end of the pause takes only it */
static uint32_t pad(void)
{
    uint32_t k;
    for (k = 0; k < 2u; k++)
        if (MEM8(PADS + 0x24u * k))
            return k;
    return 0;
}

/* the pause menu we are in: k_menu's index, or -1 */
static int menu_now(void)
{
    uint32_t cur = MEM32(FLOW_CUR);
    int k;
    for (k = 0; k < 2; k++)
        if (cur == FLOW_MGR + k_menu[k].off)
            return k_menu[k].off == 0x030u && MEM32(FLOW_MGR + 0x030u + 0x58u) ? -1 : k;
    return -1;
}

static int menu_of(uint32_t off)
{
    int k;
    for (k = 0; k < 2; k++)
        if (k_menu[k].off == off)
            return k;
    return -1;
}

static int act_of(int m, uint32_t code)
{
    if (m < 0 || !code)
        return A_NONE;
    if (code == k_menu[m].resume)
        return A_RESUME;
    if (code == k_menu[m].retry || code == k_menu[m].retry2)
        return A_RETRY;
    if (code == k_menu[m].quit)
        return A_QUIT;
    return A_NONE;
}

static uint32_t code_of(int m, int act)
{
    return act == A_RESUME ? k_menu[m].resume : act == A_RETRY ? k_menu[m].retry : act == A_QUIT ? k_menu[m].quit : 0;
}

/* the title's handler of menu state off answers code, as when its menu does */
static void answer(uint32_t off, uint32_t code, const char *why)
{
    xnet_hle_log("[PAUSE] %s: state %X answers %X (%s; paused by %d, frame %u)", who(), off, code, why,
                 (int)MEM32(PAUSED_BY), MEM32(FRAME));
    s_injecting = 1;
    if (!bo3_sr7_flow_send(off, 5u, s_a1, code, s_a3))
        xnet_hle_log("[PAUSE] %s: state %X is not traced: no answer", who(), off);
    s_injecting = 0;
    xnet_hle_log("[PAUSE] %s: after it: paused by %d, pause asked %d, end asked %d, flow state %08x, module step %u",
                 who(), (int)MEM32(PAUSED_BY), (int)MEM32(PAUSE_ASK), (int)MEM32(RESUME_ASK), MEM32(FLOW_CUR),
                 MEM32(0x004D56D4u));
}

int bo3_pause_flow(uint32_t off, uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3)
{
    int m, act;
    uint32_t id;
    if (!s_role || s_injecting || !bo3_sr7_career_on())
        return 0;
    if (off != 0x090u && off != 0x030u && off != 0x0A8u)
        return 0;
    if (ev == 3u)
        xnet_hle_log("[PAUSE] %s: flow state %X entered (%08x %08x %08x), paused by %d, frame %u", who(), off, a1, a2,
                     a3, (int)MEM32(PAUSED_BY), MEM32(FRAME));
    if (ev != 5u || (m = menu_of(off)) < 0)
        return 0;
    if (off == 0x030u && MEM32(FLOW_MGR + off + 0x58u))
        return 0;                               /* 0x675D0 passes it to its base menu (0x67820): not a choice */
    act = act_of(m, a2);
    xnet_hle_log("[PAUSE] %s: menu choice %X in state %X (%s; %08x %08x), paused by %d, frame %u", who(), a2, off,
                 k_act[act], a1, a3, (int)MEM32(PAUSED_BY), MEM32(FRAME));
    s_a1 = a1;
    s_a3 = a3;
    if (act == A_NONE)
        return 0;
    if (s_role == 1) {
        if (act == A_RESUME)
            return 0;                           /* its end of pause goes out from the flip */
        if (s_hold)
            return 1;
        id = bo3_sync_ctl_push(act == A_RETRY ? EV_RETRY : EV_QUIT, (int)a2);
        if (!id) {
            xnet_hle_log("[PAUSE] host: %s: the guest cannot be told (no channel): the host's alone", k_act[act]);
            return 0;
        }
        s_hold = act;
        s_hold_id = id;
        s_hold_code = a2;
        s_hold_off = off;
        s_hold_t = s_hold_log = mono_ms();
        xnet_hle_log("[PAUSE] host: %s: event %u to the guest, ours when it is acked", k_act[act], id);
        return 1;
    }
    if (act == A_RESUME) {
        unsigned long long now = mono_ms();
        if (now - s_asked_res_t > 500) {
            s_asked_res_t = now;
            bo3_sync_ctl_push(EV_ASK_RESUME, 0);
            xnet_hle_log("[PAUSE] guest: Resume asked of the host (our menu stays until its word)");
        }
        return 1;
    }
    if (act == A_RETRY) {
        xnet_hle_log("[PAUSE] guest: Retry is the host's to pick: not taken");
        return 1;
    }
    xnet_hle_log("[PAUSE] guest: Quit: the guest leaves (its own)");
    return 0;
}

void bo3_pause_event(int type, int arg)
{
    uint32_t by = MEM32(PAUSED_BY);
    xnet_hle_log("[PAUSE] %s: %s in (%d); paused by %d, our human phase %u, frame %u", who(), bo3_pause_ev_name(type),
                 arg, (int)by, MEM32(P1_PHASE), MEM32(FRAME));
    if (!s_role)
        return;
    if (s_role == 1) {
        if (type == EV_ASK_PAUSE) {
            if (by == NONE && MEM32(PAUSE_ASK) == NONE && MEM32(P1_PHASE) == 2u) {
                MEM32(PAUSE_ASK) = pad();
                s_our_pause = 1;
                s_our_pause_t = mono_ms();
                xnet_hle_log("[PAUSE] host: the guest's Start: our pause asked (pad %u)", pad());
            } else
                xnet_hle_log("[PAUSE] host: the guest's Start not taken (paused by %d, asked %d, phase %u)", (int)by,
                             (int)MEM32(PAUSE_ASK), MEM32(P1_PHASE));
        } else if (type == EV_ASK_RESUME) {
            if (by != NONE && !s_hold) {
                s_act = A_RESUME;
                s_act_t = s_act_log = mono_ms();
            }
        }
        return;
    }
    switch (type) {
    case EV_PAUSE:
        if (by == NONE && MEM32(P1_PHASE) == 2u) {
            MEM32(PAUSE_ASK) = pad();
            s_our_pause = 1;
            s_our_pause_t = mono_ms();
        } else
            xnet_hle_log("[PAUSE] guest: the host's pause not followed (paused by %d, our human phase %u)", (int)by,
                         MEM32(P1_PHASE));
        break;
    case EV_RESUME:
        if (s_act == A_RETRY)
            break;                              /* the host's retry ends its pause itself */
        s_act = A_RESUME;
        s_act_t = s_act_log = mono_ms();
        break;
    case EV_RETRY:
        s_act = A_RETRY;
        s_act_code = (uint32_t)arg;
        s_act_t = s_act_log = mono_ms();
        break;
    case EV_QUIT:
        xnet_hle_log("[PAUSE] guest: the host leaves: our pause ends, the host-left ending follows");
        s_act = A_RESUME;
        s_act_t = s_act_log = mono_ms();
        break;
    }
}

/* runs s_act in our pause menu when we are in it; 1 done */
static int act_step(unsigned long long now)
{
    uint32_t by = MEM32(PAUSED_BY);
    int m = menu_now();
    if (s_act == A_RESUME && by == NONE)
        return 1;
    if (m >= 0) {
        uint32_t code = s_act == A_RETRY && s_act_code && act_of(m, s_act_code) == A_RETRY ? s_act_code : code_of(m, s_act);
        if (!code) {
            xnet_hle_log("[PAUSE] %s: menu state %X has no %s", who(), k_menu[m].off, k_act[s_act]);
            return 1;
        }
        if (s_act == A_RESUME) {
            s_our_resume = 1;
            s_our_resume_t = now;
        }
        if (s_act == A_RETRY)
            s_attempt++;
        answer(k_menu[m].off, code, s_role == 1 ? "the guest's ask" : "the host's word");
        return 1;
    }
    if (s_act == A_RETRY && by == NONE && !s_our_pause) {
        /* not paused here (our human had finished, or the word came first):
         * the career's own pause first, its menu then answers */
        MEM32(PAUSE_ASK) = pad();
        s_our_pause = 1;
        s_our_pause_t = now;
        xnet_hle_log("[PAUSE] %s: Retry: not paused here, our pause asked first", who());
    }
    if (s_act == A_RETRY && now - s_act_t > 3000) {
        /* the retry's code is the stage's event sequence (+0x1BC +0x18) and
         * the module step, not the menu's: the pause menu's own handler */
        s_attempt++;
        answer(0x090u, s_act_code && act_of(0, s_act_code) == A_RETRY ? s_act_code : 7u,
               "the host's Retry, not in our pause menu after 3 s");
        return 1;
    }
    if (now - s_act_log >= 5000) {
        s_act_log = now;
        xnet_hle_log("[PAUSE] %s: %s waits for our pause menu (flow state %08x, paused by %d)", who(), k_act[s_act],
                     MEM32(FLOW_CUR), (int)by);
    }
    return 0;
}

static void test_flip(unsigned long long now);

void bo3_pause_flip(void)
{
    unsigned long long now;
    uint32_t by, ask, res;
    if (!s_role || !g_xbox_mem_offset || !bo3_sr7_career_on())
        return;
    now = mono_ms();
    by = MEM32(PAUSED_BY);
    ask = MEM32(PAUSE_ASK);
    res = MEM32(RESUME_ASK);
    if (by != s_last_by) {
        xnet_hle_log("[PAUSE] %s: paused by %d -> %d, our human phase %u, flow state %08x, frame %u", who(),
                     (int)s_last_by, (int)by, MEM32(P1_PHASE), MEM32(FLOW_CUR), MEM32(FRAME));
        s_last_by = by;
    }
    if (s_our_pause && (by != NONE || now - s_our_pause_t > 1000))
        s_our_pause = 0;
    if (s_our_resume && (by == NONE || now - s_our_resume_t > 1000))
        s_our_resume = 0;
    if (s_role == 1) {
        /* paused, or about to be, and not about to end it */
        int paused = (ask != NONE && by == NONE) || (by != NONE && !(res != NONE && res == by));
        if (paused != s_told && bo3_sync_ctl_push(paused ? EV_PAUSE : EV_RESUME, 0)) {
            s_told = paused;
            xnet_hle_log("[PAUSE] host: %s to the guest (paused by %d, asked %d / %d)", paused ? "pause" : "end of pause",
                         (int)by, (int)ask, (int)res);
        }
        if (s_hold) {
            int acked = bo3_sync_ctl_acked(s_hold_id);
            if (acked || now - s_hold_t > 2000) {
                if (s_hold == A_RETRY)
                    s_attempt++;
                s_hold = 0;
                answer(s_hold_off, s_hold_code, acked ? "the guest has it" : "no ack from the guest in 2 s");
            }
        }
    } else {
        if (ask != NONE && by == NONE && !s_our_pause) {
            /* our human's Start: an ask of the host, not our pause */
            MEM32(PAUSE_ASK) = NONE;
            if (now - s_asked_t > 1000) {
                s_asked_t = now;
                bo3_sync_ctl_push(EV_ASK_PAUSE, 0);
                xnet_hle_log("[PAUSE] guest: our Start: a pause asked of the host (pad %u), frame %u", ask, MEM32(FRAME));
            }
        }
        if (by != NONE && res != NONE && res == by && !s_our_resume && s_act == A_NONE) {
            /* an end of pause not from the host's word (not the menu: its
             * Resume is held in bo3_pause_flow): an ask of the host */
            MEM32(RESUME_ASK) = NONE;
            if (now - s_asked_res_t > 1000) {
                s_asked_res_t = now;
                bo3_sync_ctl_push(EV_ASK_RESUME, 0);
                xnet_hle_log("[PAUSE] guest: an end of pause here (not the host's): asked of the host");
            }
        }
        if (by != NONE && s_act == A_NONE && bo3_res_abandoned()) {
            xnet_hle_log("[PAUSE] guest: the host left while we are paused: our pause ends");
            s_act = A_RESUME;
            s_act_t = s_act_log = now;
        }
    }
    if (s_act != A_NONE && act_step(now))
        s_act = A_NONE;
    test_flip(now);
}

/* Test switch TAKEDAWN_COOP_TEST_PAUSE=<s>[g][r][x] (not in release builds),
 * both copies: s seconds into the race a human presses Start (the host's, or
 * with g the guest's: its pad's pause ask, as the career's update makes it);
 * 4 s later that human's menu answers Resume, or with r the host's answers
 * Retry; with x the guest's menu answers Retry first (2 s in: not taken) and
 * the host's Resume 4 s in. Once a race attempt, twice at most (a Retry's
 * reload races again). */
#if PAUSE_BUILT && !defined(BO3_RELEASE_BUILD)
static void choose(int act)
{
    int m = menu_now();
    uint32_t code;
    if (m < 0) {
        xnet_hle_log("[PAUSE] test: %s: not in a pause menu (flow state %08x, paused by %d)", k_act[act],
                     MEM32(FLOW_CUR), (int)MEM32(PAUSED_BY));
        return;
    }
    code = code_of(m, act);
    xnet_hle_log("[PAUSE] test: %s's menu answers %s (%X)", who(), k_act[act], code);
    if (!bo3_pause_flow(k_menu[m].off, 5u, s_a1, code, s_a3))
        answer(k_menu[m].off, code, "the test's choice");
}

static void test_flip(unsigned long long now)
{
    static int secs = -2, guest, retry, wrong, runs;
    static unsigned last_attempt = ~0u;
    static unsigned long long t0;
    static int step;
    int presser, ok;
    if (secs == -2) {
        const char *e = getenv("TAKEDAWN_COOP_TEST_PAUSE");
        secs = e && *e ? atoi(e) : -1;
        guest = e && strchr(e, 'g') != NULL;
        retry = e && strchr(e, 'r') != NULL;
        wrong = e && strchr(e, 'x') != NULL;
    }
    if (secs < 0 || runs >= 2)
        return;
    if (last_attempt != s_attempt) {
        last_attempt = s_attempt;
        t0 = 0;
        step = 0;
    }
    if (!t0) {
        if (MEM32(P1_PHASE) == 2u && MEM32(PAUSED_BY) == NONE)
            t0 = now;
        return;
    }
    presser = guest ? 2 : 1;
    ok = 0;
    if (step == 0 && now - t0 >= (unsigned long long)secs * 1000ull) {
        step = 1;
        if (s_role == presser && MEM32(PAUSED_BY) == NONE) {
            xnet_hle_log("[PAUSE] test: %s presses Start (pad %u), frame %u", who(), pad(), MEM32(FRAME));
            MEM32(PAUSE_ASK) = pad();
        }
        return;
    }
    if (step == 1 && wrong && s_role == 2 && now - t0 >= (unsigned long long)secs * 1000ull + 2000ull) {
        step = 2;
        choose(A_RETRY);
        return;
    }
    if (step >= 1 && step < 3 && now - t0 >= (unsigned long long)secs * 1000ull + 4000ull) {
        step = 3;
        runs++;
        if (retry)
            ok = s_role == 1;
        else if (wrong)
            ok = s_role == 1;
        else
            ok = s_role == presser;
        if (ok)
            choose(retry ? A_RETRY : A_RESUME);
    }
}
#else
static void test_flip(unsigned long long now) { (void)now; }
#endif
