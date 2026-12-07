/*
 * coopsync.c - World Tour co-op, plan phase 2: the host's rivals on both
 * copies (synced rivals). PAL. How every co-op race runs (COOP_VERSION 2: no
 * local rivals any more); a development build's TAKEDAWN_COOP_SYNC=0 turns it
 * off (the two humans race alone). A co-op race on the career base only.
 *
 * Each car has one owner. The host races the rivals as the title's AI
 * (racers 2..5, appended by bo3_coop_racers as v1 did); every 50 ms it
 * builds each rival's car record with the title's own builder 0x103CB0 (the
 * record the title sends for a player car: SR6) and sends them in one TKAI
 * datagram (version 2) on the race link (coopsr1.c, SR1). The guest has a
 * network driver per rival at the same racer index (SR3), each with a
 * receive record of its own (a copy of the host's P at 0x572C98[racer],
 * the peer count unchanged; +0x1A98 = the host's P so the title's vehicle
 * step follows the host's silence); the newest record of each is taken by
 * the title's own 0x100F10 every flip: the title places, predicts, runs the
 * physics near, crashes and resets the proxy as it does the other player's
 * car (SR4). Notes: tools/headless/coop/README.md, "Phase 2".
 */
#include "coopwt.h"
#include "coop.h"
#include "coopause.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

#define SYNC_BUILT BO3_COOPWT_AVAILABLE

extern void BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)(void);   /* the title heap's alloc */
extern void sub_00103CB0(void);     /* the car record's builder (SR6) */
extern void sub_00100F10(void);     /* a peer's car record taken (SR2, SR3) */
extern int bo3_link_send(const void *buf, int len);
extern uint32_t bo3_sr7_record(uint64_t key);
extern void sub_0005F250(void);     /* the career's race setup for a World Tour stage (ebx the context) */

#define PEERS     0x00572C98u
#define NPEERS    0x00572CB8u
#define RACERS    0x0073A4B8u
#define NRACERS   0x0073A4ACu
#define ALIVE     0x0073A4B4u       /* Road Rage: the cars in the race (0x261C0, 0x25910) */
#define FRAME     0x004A20A4u
#define RACE_T0   0x005A3A70u       /* the race's first frame (0x101450) */
#define P1_PHASE  (0x0073A4E0u + 0x134Cu)
#define P_SIZE    0x4DB0u
#define P_REC     0x938u
#define REC_LEN   0x30u
#define MAXR      4
#define SEND_MS   50

static int s_on = -1;
static int s_role;                  /* 1 host, 2 guest, this race */
static uint32_t s_host_p, s_scratch;
static int s_tail_on;                /* the proxies through the title's per-peer tail (TAKEDAWN_COOP_SYNC_TAIL, default 1) */
static struct { uint32_t drv, pp; int racer, named, tail_logged; } s_px[MAXR];
static int s_npx;
/* the guest's newest record of each racer (from the network thread maybe) */
static volatile uint32_t s_rx_seq[6], s_rx_done[6];
static uint8_t s_rx[6][REC_LEN];
static volatile long s_sent, s_got, s_applied;
static uint32_t s_crash_log[6];
/* phase 3: takedowns and hits (README "Phase 3"). The owner of the victim
 * judges a takedown with the title's own 0x197730 / 0x197340 / 0x199160; the
 * other copy's local credit on that victim is skipped (bo3_sync_takedown) and
 * the owner's verdict is applied there by the title's own 0x102B70, as the
 * title does for the other human. The hits (types 1-4: slam, slam, shunt,
 * contact) a copy sees its own car make on a car the other copy owns go to
 * that owner the same way, so its judge knows them (the title's flags do
 * this for two humans only). Events go both ways on the race link, ordered,
 * with cumulative acks: each is applied once. */
#define EV_Q   32                   /* events in flight, each way */
#define EV_MAX 16                   /* in one datagram */
#define EV_IN  64
typedef struct { uint32_t id; uint8_t type, att, vic; unsigned long long t; int late; } sync_ev;
static sync_ev s_out[EV_Q];
static uint32_t s_out_next = 1, s_out_acked;        /* the flip's */
static volatile uint32_t s_peer_ack;                 /* from the network thread */
static uint32_t s_in_next = 1;
static unsigned long long s_ack_changed;
static volatile uint32_t s_ev_in_id[EV_IN];
static volatile uint8_t s_ev_in[EV_IN][3];          /* type, attacker, victim */
static volatile uint32_t s_ev_in_n;
static uint32_t s_ev_seen;
static volatile uint32_t s_race_id;
static volatile long s_ev_sent, s_ev_applied, s_ev_old, s_td_skipped, s_td_judged, s_td_agreed, s_td_refused;
static unsigned long long s_hit_last[6][6][6];      /* a repeated hit, at most every 250 ms */
/* phase 6, the contact hand-off (README "Phase 6: contact hand-off"), by
 * rival racer index: who judges a crash from a contact between that rival and
 * the guest's car. 0 the host (the owner, as the title has it), 1 the guest,
 * 2 back to the host once the guest has the word (host only) */
static int s_hand_on = -1;
static float s_hand_in = 12.f, s_hand_out = 30.f;
static uint8_t s_hand[6];
static uint32_t s_hand_ev[6];                       /* host: the hand-off event's id, to know when it is acked */
static unsigned long long s_hand_far[6];            /* host: since when the hand-off's reason is gone */
static uint8_t s_hand_crash[6];                     /* a crash the guest judged: host, its AI's; guest, its proxy's */
static unsigned long long s_hold[6];                /* guest: the proxy's own crash kept until the host's records show it */
static long s_hand_n, s_hand_crashes, s_hand_held, s_hand_timeouts;
extern void sub_00102B70(void);
extern void bo3_trace_call(int id, void (*gen)(void));   /* cooptrace.c: counts, then runs it */
extern int bo3_res_take(const void *buf, int len);
extern void bo3_pace_start(void);
extern void bo3_res_begin(int role);
static unsigned s_named_host;           /* the host's rivals whose names were logged */         /* each racer's last crash state logged */

static unsigned long long wall_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}

/* a racer's crash state (its car's crashed flag and state; on the guest
 * also the record's), logged when it changes */
static void crash_note(int racer, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t v = a | b << 8 | c << 16 | d << 24;
    if (racer < 0 || racer > 5 || v == s_crash_log[racer])
        return;
    s_crash_log[racer] = v;
    xnet_hle_log("[SYNC] racer %d: car crashed %u state %u; record crashed %u state %u; wall %llu frame %u",
                 racer, a, b, c, d, wall_ms(), MEM32(FRAME));
}

int bo3_sync_role(void) { return s_role; }

/* on in every build that has co-op; TAKEDAWN_COOP_SYNC=0 (development
 * builds only, both copies alike) races the two humans without rivals */
int bo3_sync_on(void)
{
    if (s_on < 0) {
        s_on = SYNC_BUILT;
#ifndef BO3_RELEASE_BUILD
        {
            const char *e = getenv("TAKEDAWN_COOP_SYNC");
            if (s_on && e && *e == '0') {
                s_on = 0;
                xnet_hle_log("[SYNC] off (TAKEDAWN_COOP_SYNC=0): co-op races have no rivals");
            }
        }
#endif
    }
    return s_on;
}

static int ok_va(uint32_t v) { return v >= 0x10000u && v < 0x04000000u; }
/* the title's data, its contiguous memory (0x80000000 up) included */
static int ok_data(uint32_t v) { return ok_va(v) || (v >= 0x80000000u && v < 0x84000000u); }

static uint32_t title_alloc(uint32_t size)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, p;
    PUSH32(g_esp, 0x4E595354u);     /* "TSYN" */
    PUSH32(g_esp, size);
    PUSH32(g_esp, 0);
    BO3_SUB(sub_001D2879, sub_001D2B99, sub_001D2C39)();
    p = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp;
    return p;
}

static void call_regs(void (*fn)(void), uint32_t eax, uint32_t ecx, uint32_t edi, const uint32_t *args, int n)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    int k;
    for (k = n - 1; k >= 0; k--)
        PUSH32(g_esp, args[k]);
    PUSH32(g_esp, 0u);
    g_eax = eax;
    g_ecx = ecx;
    g_edi = edi;
    fn();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
}

/* the same, every register set, eax back */
static uint32_t call_all(void (*fn)(void), uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx, const uint32_t *args, int n)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp, r;
    int k;
    for (k = n - 1; k >= 0; k--)
        PUSH32(g_esp, args[k]);
    PUSH32(g_esp, 0u);
    g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx;
    fn();
    r = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
    return r;
}

/* the host's P on the guest: the one network player of the race */
static uint32_t other_player(void)
{
    uint32_t np = MEM32(NPEERS), k;
    for (k = 0; k < np && k < 8u; k++)
        if (ok_va(MEM32(PEERS + 4u * k)))
            return MEM32(PEERS + 4u * k);
    return 0;
}

/* The event's own rivals as the career chooses them (the host, at its pick):
 * sub_0005F250 with the career's context 0x463E10 (+0x118 = [0x463F28] the
 * event's record, +0x12C = 0x463F3C its stages) and stage 0: the rival count
 * at [0x4D499C], each rival's car key at the context's +0x80 + 8 x (1 + k)
 * and its colour at +0xC0 + 4 x (1 + k) (slot 0 the player). The career's
 * request block (0x4D48F8) it fills is not the online race's. */
#define CAREER_CTX 0x00463E10u
int bo3_sync_rivals(uint64_t stage_key, uint64_t *keys, uint8_t *colours, int max)
{
    uint32_t rec = bo3_sr7_record(stage_key), old_ev = MEM32(0x00463F28u), old_st = MEM32(0x00463F3Cu), start;
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    int n, k;
    if (!rec)
        return 0;
    MEM32(0x00463F28u) = rec;
    MEM32(0x00463F3Cu) = MEM32(rec + 0x34u);
    PUSH32(g_esp, 0u);              /* stage 0 */
    PUSH32(g_esp, 0u);
    g_ebx = CAREER_CTX;
    sub_0005F250();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
    n = (int)MEM32(0x004D499Cu);
    start = MEM32(CAREER_CTX + 0x14u);
    if (n > max)
        n = max;
    if (n < 0 || start > 4u)
        n = 0;
    for (k = 0; k < n; k++) {
        keys[k] = (uint64_t)MEM32(CAREER_CTX + 0x80u + 8u * (start + (uint32_t)k)) |
                  (uint64_t)MEM32(CAREER_CTX + 0x84u + 8u * (start + (uint32_t)k)) << 32;
        colours[k] = (uint8_t)MEM32(CAREER_CTX + 0xC0u + 4u * (start + (uint32_t)k));
    }
    MEM32(0x00463F28u) = old_ev;
    MEM32(0x00463F3Cu) = old_st;
    xnet_hle_log("[SYNC] the event's rivals (record %08x, the career's %u, from slot %u): %d%s", rec,
                 MEM32(0x004D499Cu), start, n, n ? ":" : "");
    for (k = 0; k < n; k++)
        xnet_hle_log("[SYNC]   rival %d: car %08X:%08X colour %u", k, (uint32_t)keys[k], (uint32_t)(keys[k] >> 32), colours[k]);
    return n;
}

/* bo3_coop_racers, after the title's list: the guest's proxies. On the host
 * the rivals are the AI cars bo3_coop_racers appends (bo3_coopwt_ai). */
void bo3_sync_racers(uint32_t world, uint32_t desc, int host, int rivals, const uint64_t *keys, const uint8_t *colours)
{
    uint32_t c, nnet, k;
    s_role = 0;
    s_npx = 0;
    memset((void *)s_rx_seq, 0, sizeof s_rx_seq);
    memset((void *)s_rx_done, 0, sizeof s_rx_done);
    bo3_res_begin(host ? 1 : 2);        /* phase 4 (coopresult.c); off without the switch */
    if (!bo3_sync_on())
        return;
    /* phase 3's events: a new race, new ids (the network thread drops the
     * old race's from now on) */
    /* a retry (phase 6, coopause.c) is a new race on the same pick: the
     * attempt in the high byte, so the last attempt's events are old */
    s_race_id = (bo3_coopwt_race() & 0xFFu) | (bo3_pause_attempt() & 0xFFu) << 8;
    s_out_next = 1;
    s_out_acked = 0;
    s_peer_ack = 0;
    s_in_next = 1;
    s_ev_seen = s_ev_in_n;
    s_ack_changed = 0;
    memset(s_hit_last, 0, sizeof s_hit_last);
    bo3_pause_begin(host ? 1 : 2);      /* phase 6: the pause and the retry (coopause.c) */
    memset(s_hand, 0, sizeof s_hand);
    memset(s_hand_ev, 0, sizeof s_hand_ev);
    memset(s_hand_far, 0, sizeof s_hand_far);
    memset(s_hand_crash, 0, sizeof s_hand_crash);
    memset(s_hold, 0, sizeof s_hold);
    if (host) {
        s_role = 1;
        s_named_host = 0;
        bo3_pace_start();               /* phase 6: the rivals pace the leading human (coopace.c) */
        xnet_hle_log("[SYNC] host: %d rivals of ours, records to the guest", rivals);
        return;
    }
    s_role = 2;
    {
        const char *e = getenv("TAKEDAWN_COOP_SYNC_TAIL");
        s_tail_on = !(e && *e == '0');
    }
    s_host_p = other_player();
    c = MEM32(world + 0x12B79Cu);                   /* region: not an address (world offsets) */
    nnet = MEM32(world + 0x12B7C8u);                /* region: not an address (world offsets) */
    if (!s_host_p || c != MEM32(NPEERS)) {
        xnet_hle_log("[SYNC] guest: no proxies (the host %08x, racers %u, peers %u)", s_host_p, c, MEM32(NPEERS));
        return;
    }
    for (k = 0; k < (uint32_t)rivals && k < MAXR && c < 6u && nnet < 5u; k++, c++, nnet++) {
        uint32_t drv = world + 0x13BDC0u + nnet * 0x1AB0u;   /* region: not an address (world offsets) */
        if (!s_px[k].pp)
            s_px[k].pp = title_alloc(P_SIZE);
        if (!s_px[k].pp)
            break;
        MEM32(world + 0x12B7A8u + 4u * c) = drv;    /* region: not an address (world offsets) */
        MEM8(drv + 0x19BCu) = (uint8_t)c;
        memcpy((void *)XBOX_PTR(s_px[k].pp), (const void *)XBOX_PTR(s_host_p), P_SIZE);
        MEM8(s_px[k].pp + P_REC) &= 0xFEu;
        MEM32(s_px[k].pp + 0x5DCu) = 0xFFFFFFFFu;
        MEM32(s_px[k].pp + 0x3B6Cu) = 0;
        MEM32(s_px[k].pp + 0x4D70u) = 0;
        MEM32(s_px[k].pp + 0x4DA4u) = 0;
        MEM32(s_px[k].pp + 0x6F0u) = drv;
        MEM32(s_px[k].pp + 0x6F4u) = 0;             /* 0x110780 sets it: the proxy's vehicle */
        MEM32(PEERS + 4u * c) = s_px[k].pp;         /* 0x572CB8 stays */
        s_px[k].drv = drv;
        s_px[k].racer = (int)c;
        s_px[k].named = 0;
        s_px[k].tail_logged = 0;
        s_npx++;
    }
    MEM32(world + 0x12B7C8u) = nnet;                /* region: not an address (world offsets) */
    MEM32(world + 0x12B79Cu) = c;                   /* region: not an address (world offsets) */
    /* the race setup (sub_00017570, after this) gives the network drivers
     * 0 .. desc+0xB0 their cars from desc+0x48 + 8i (keys) and +0x94 + 4i
     * (colours): the proxies get the rivals' */
    if (ok_va(desc) && keys) {
        uint32_t base = MEM32(desc + 0xB0u);
        for (k = 0; k < (uint32_t)s_npx && base + k < 5u; k++) {
            MEM32(desc + 0x48u + 8u * (base + k)) = (uint32_t)keys[k];
            MEM32(desc + 0x4Cu + 8u * (base + k)) = (uint32_t)(keys[k] >> 32);
            MEM8(desc + 0x94u + 4u * (base + k)) = colours[k];
        }
        MEM32(desc + 0xB0u) = base + (uint32_t)s_npx;
        xnet_hle_log("[SYNC] guest: the proxies' cars from the host's rivals (network cars %u -> %u)", base, base + (uint32_t)s_npx);
    }
    xnet_hle_log("[SYNC] guest: %d proxies, racers %d..%d, network drivers %u, bound to the host %08x",
                 s_npx, s_npx ? s_px[0].racer : -1, s_npx ? s_px[s_npx - 1].racer : -1, nnet, s_host_p);
}

/* a TKAI version 2 datagram (from the recvfrom hook, any thread) */
int bo3_sync_take(const void *buf, int len)
{
    const uint8_t *b = buf;
    int n, k;
    uint32_t seq;
    if (len < 16)
        return 1;
    if (b[6] == 4 || b[6] == 5)
        return bo3_res_take(buf, len);  /* phase 4: results (coopresult.c) */
    if (b[6] == 3) {
        /* events: 8 the sender's cumulative ack, 12 the race id; each 8 bytes:
         * id 4, type, attacker, victim (racer indexes, the same on both copies) */
        uint32_t ack;
        uint16_t race;
        if (s_role == 0)
            return 1;
        memcpy(&ack, b + 8, 4);
        memcpy(&race, b + 12, 2);
        if (race != (uint16_t)s_race_id) {
            s_ev_old++;
            return 1;
        }
        if ((int32_t)(ack - s_peer_ack) > 0)
            s_peer_ack = ack;
        n = b[5];
        for (k = 0; k < n && 16 + (k + 1) * 8 <= len; k++) {
            const uint8_t *e = b + 16 + k * 8;
            uint32_t id, slot = s_ev_in_n % EV_IN;
            memcpy(&id, e, 4);
            s_ev_in[slot][0] = e[4];
            s_ev_in[slot][1] = e[5];
            s_ev_in[slot][2] = e[6];
            s_ev_in_id[slot] = id;
            s_ev_in_n++;
        }
        return 1;
    }
    n = b[5];
    memcpy(&seq, b + 8, 4);
    for (k = 0; k < n && 16 + (k + 1) * 52 <= len; k++) {
        const uint8_t *r = b + 16 + k * 52;
        int racer = r[0];
        if (racer < 2 || racer > 5 || (int32_t)(seq - s_rx_seq[racer]) <= 0)
            continue;
        memcpy(s_rx[racer], r + 4, REC_LEN);
        s_rx_seq[racer] = seq;
    }
    s_got++;
    return 1;
}

/* the 3 control bytes as 0x1185D7 packs a player's (the AI vehicle has the
 * same fields; the title packs them for player cars only) */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void pack_ctl(uint32_t veh, uint32_t out)
{
    float thr = MEMF(veh + 0x1414u) * MEMF(0x003B2144u), brk = MEMF(veh + 0x1404u) * MEMF(0x003B1A28u);
    float str = MEMF(veh + 0x1408u) * MEMF(0x003B1A2Cu);
    MEM8(out) = (uint8_t)(((int)clampf(thr, 0.f, 31.f) & 0x1F) | (((int)clampf(brk, 0.f, 7.f) & 7) << 5));
    MEM8(out + 1u) = (uint8_t)(int8_t)(int)clampf(str, -127.f, 127.f);
    MEM8(out + 2u) = (uint8_t)(MEM8(veh + 0x13FCu) ? 8u : 0u);
}

static void host_send(void)
{
    static uint32_t seq;
    uint8_t d[16 + MAXR * 52];
    uint32_t nr = MEM32(NRACERS), i, rec, st, ctl;
    uint16_t stamp;
    int n = 0;
    if (!s_scratch && !(s_scratch = title_alloc(0x100u)))
        return;
    rec = s_scratch; st = s_scratch + 0x40u; ctl = s_scratch + 0x80u;
    stamp = (uint16_t)((MEM32(FRAME) == 0xFFFFu ? 0u : MEM32(FRAME)) - MEM32(RACE_T0));
    memset(d, 0, sizeof d);
    memcpy(d, "TKAI", 4);
    d[4] = 2;
    seq++;
    memcpy(d + 8, &seq, 4);
    memcpy(d + 12, &stamp, 2);
    for (i = 2; i < nr && i < 6u && n < MAXR; i++) {
        uint32_t drv = MEM32(RACERS + 4u * i), veh, args[6];
        if (!ok_va(drv) || MEM32(drv + 0x1920u) != 1u || !ok_va(veh = MEM32(drv + 0x2440u)))
            continue;
        memset((void *)XBOX_PTR(s_scratch), 0, 0xC0u);
        pack_ctl(veh, ctl);
        /* the state block as 0x102400 fills it for the player's car */
        MEM32(st + 0x00u) = i;
        MEMF(st + 0x04u) = MEMF(drv + 0x16C4u) * MEMF(0x003B19E4u);
        MEM8(st + 0x08u) = MEM8(drv + 0x1172u) ? 1u : MEM8(drv + 0x1171u) ? 2u : 0u;
        MEM32(st + 0x10u) = MEM32(veh + 0x1524u);
        MEM8(st + 0x14u) = MEM8(veh + 0x210u);
        MEM8(st + 0x15u) = MEM8(veh + 0x1528u);
        MEM8(st + 0x16u) = MEM8(veh + 0x1446u);
        crash_note((int)i, MEM8(veh + 0x210u), MEM32(veh + 0x1524u) & 0xFFu, 0xFFu, 0xFFu);
        if (!(s_named_host & (1u << i))) {
            char a[16];
            int j;
            s_named_host |= 1u << i;
            for (j = 0; j < 15 && MEM16(drv + 0x1984u + 2u * (uint32_t)j); j++)
                a[j] = (char)(MEM16(drv + 0x1984u + 2u * (uint32_t)j) < 128 ? MEM16(drv + 0x1984u + 2u * (uint32_t)j) : '?');
            a[j] = 0;
            xnet_hle_log("[SYNC] host: racer %u is '%s'", i, a);
        }
        args[0] = rec; args[1] = veh + 0xB0u; args[2] = veh + 0xD0u; args[3] = ctl; args[4] = st; args[5] = stamp;
        call_regs(sub_00103CB0, drv + 0x10u, 0, 0, args, 6);
        d[16 + n * 52] = (uint8_t)i;
        memcpy(d + 16 + n * 52 + 4, (const void *)XBOX_PTR(rec), REC_LEN);
        n++;
    }
    d[5] = (uint8_t)n;
    if (n && bo3_link_send(d, 16 + n * 52))
        s_sent++;
}

static void guest_apply(void)
{
    int k;
    uint16_t stamp = (uint16_t)((MEM32(FRAME) == 0xFFFFu ? 0u : MEM32(FRAME)) - MEM32(RACE_T0));
    for (k = 0; k < s_npx; k++) {
        int r = s_px[k].racer;
        uint32_t pp = s_px[k].pp, seq = s_rx_seq[r];
        if (MEM32(PEERS + 4u * (uint32_t)r) != pp)
            continue;                               /* the race is over */
        if (MEM32(s_px[k].drv + 0x1A98u) != s_host_p)
            MEM32(s_px[k].drv + 0x1A98u) = s_host_p;
        {
            uint32_t veh = MEM32(pp + 0x6F4u), drv = s_px[k].drv;
            if (ok_va(veh))
                crash_note(r, MEM8(veh + 0x210u), MEM32(veh + 0x1524u) & 0xFFu, MEM8(drv + 0x1A24u),
                           MEM32(drv + 0x1A28u) & 0xFFu);
        }
        if (!s_px[k].named && MEM32(P1_PHASE) >= 1u) {
            /* the rival's name as the host's race setup gives its AI racer r
             * (0x1AA400: the roster [[0x4D564C] + 0xC] + 0xBF0, index r minus
             * the host's one player; the same table on both copies); the
             * race setup named the proxy after the host (its P) */
            uint32_t ro = MEM32(0x004D564Cu), tab = ok_data(ro) ? MEM32(ro + 0xCu) : 0, name;
            int i;
            s_px[k].named = 1;
            if (ok_data(tab) && ok_data(name = MEM32(tab + 4u * (uint32_t)(r - 1) + 0xBF0u))) {
                for (i = 0; i < 15 && MEM16(name + 2u * (uint32_t)i); i++)
                    MEM16(s_px[k].drv + 0x1984u + 2u * (uint32_t)i) = MEM16(name + 2u * (uint32_t)i);
                MEM16(s_px[k].drv + 0x1984u + 2u * (uint32_t)i) = 0;
                {
                    char a[16];
                    int j;
                    for (j = 0; j < i; j++)
                        a[j] = (char)(MEM16(name + 2u * (uint32_t)j) < 128 ? MEM16(name + 2u * (uint32_t)j) : '?');
                    a[i] = 0;
                    xnet_hle_log("[SYNC] guest: racer %d named '%s'", r, a);
                }
            } else
                xnet_hle_log("[SYNC] guest: racer %d: no roster name (roster %08x, table %08x)", r, ro, tab);
        }
        if (s_tail_on)
            continue;                               /* the record goes in at the title's peer tick (bo3_sync_peer_tick) */
        if (!seq || seq == s_rx_done[r])
            continue;
        s_rx_done[r] = seq;
        memcpy((void *)XBOX_PTR(pp + P_REC), s_rx[r], REC_LEN);
        MEM8(pp + P_REC) |= 1u;
        call_regs(sub_00100F10, stamp, pp, 0, NULL, 0);
        s_applied++;
    }
}

/* Rival accuracy: the title's per-peer tick 0x101FF0 (eax P, from the
 * session tick 0xFCC5C, every frame) for the other human: 0x100CB0 (the
 * link's upkeep: sends), then, racing, t = 0x101450 (the race clock), d =
 * t - P+0x5E0 - [0x3EC0E8], 0x100F10 (t, P: the record, when one came) every
 * frame, r = 0x101260 (edx d, ebx P), if r: 0x101AF0 (eax r, ecx P; through
 * 0x100080 (eax r, cx P+0x5DC) when P+0x5DC is set) and 0x1013E0 (eax r, ebx
 * P), then 0x101D10 (P). The proxies get the same, right after the host's P
 * and at the same point of the frame, but 0x100CB0 (a proxy has no link of
 * its own). Wrapped in recomp_manual_pal.c. TAKEDAWN_COOP_SYNC_TAIL=0: the
 * proxies as before (0x100F10 only, when a record comes, at the flip). */
extern void sub_00101260(void);
extern void sub_00100080(void);
extern void sub_00101AF0(void);
extern void sub_001013E0(void);
extern void sub_00101D10(void);

static void proxy_tail(int k)
{
    int r = s_px[k].racer;
    uint32_t P = s_px[k].pp, seq = s_rx_seq[r], t, d, rr, x;
    if (MEM32(PEERS + 4u * (uint32_t)r) != P)
        return;
    MEM32(P + 0x10u) = (MEM32(FRAME) & 0xFFFFu) == 0xFFFFu ? 0u : MEM32(FRAME) & 0xFFFFu;   /* as 0x101FF0 */
    if (!s_px[k].tail_logged && MEM32(P1_PHASE) == 2u) {
        s_px[k].tail_logged = 1;
        xnet_hle_log("[SYNC] guest: racer %d's tail: P %08x +5D4 %u +5D5 %u +5DC %08x +5E0 %04x; the host's P %u %u %08x %04x; "
                     "car %08x", r, P, MEM8(P + 0x5D4u), MEM8(P + 0x5D5u), MEM32(P + 0x5DCu), MEM16(P + 0x5E0u),
                     MEM8(s_host_p + 0x5D4u), MEM8(s_host_p + 0x5D5u), MEM32(s_host_p + 0x5DCu), MEM16(s_host_p + 0x5E0u),
                     MEM32(P + 0x6F4u));
    }
    if (seq && seq != s_rx_done[r]) {
        s_rx_done[r] = seq;
        memcpy((void *)XBOX_PTR(P + P_REC), s_rx[r], REC_LEN);
        MEM8(P + P_REC) |= 1u;
        s_applied++;
    }
    /* the link's state (+0x5D4 up, +0x5D5 going) is the host P's: p4c, a
     * proxy's own copy of them kept it from racing */
    if (MEM8(s_host_p + 0x5D4u) && !MEM8(s_host_p + 0x5D5u) && MEM32(P + 0x6F4u) && MEM32(RACE_T0) != 0xFFFFFFFFu) {
        uint32_t f = MEM32(FRAME);
        if ((f & 0xFFFFu) == 0xFFFFu)
            f = 0;
        t = f - MEM32(RACE_T0);                                 /* 0x101450 */
        if ((t & 0xFFFFu) == 0xFFFFu)
            t &= 0xFFFF0000u;
        d = (uint16_t)(t - MEM16(P + 0x5E0u));
        d -= MEM32(0x003EC0E8u);
        if ((d & 0xFFFFu) == 0xFFFFu)
            d = 0;
        call_all(sub_00100F10, t, 0, P, 0, NULL, 0);
        rr = call_all(sub_00101260, 0, P, 0, d, NULL, 0);
        if (rr) {
            x = MEM32(P + 0x5DCu);
            if (x == 0xFFFFFFFFu || (call_all(sub_00100080, rr, 0, x & 0xFFFFu, 0, NULL, 0) & 0xFFu))
                call_all(sub_00101AF0, rr, 0, P, 0, NULL, 0);
            call_all(sub_001013E0, rr, P, 0, 0, NULL, 0);
        }
    }
    {
        uint32_t a = P;
        call_all(sub_00101D10, 0, 0, 0, 0, &a, 1);
    }
}

static void hand_hold(int k);

void bo3_sync_peer_tick(void (*gen)(void))
{
    uint32_t P = g_eax;
    int k;
    gen();
    if (s_role != 2 || !s_tail_on || P != s_host_p)
        return;
    for (k = 0; k < s_npx; k++) {
        proxy_tail(k);
        hand_hold(k);
    }
}

/* 0-4 the title's event types (0x102B70); 5 ours: a Road Rage takedown of the
 * other human that the victim's copy counted (bo3_sync_rr_takedown); 6, 7 the
 * contact hand-off's (EV_HAND, EV_CRASH) */
#define EV_RR_PARTNER 5
#define EV_HAND  6                  /* host -> guest: att = rival racer, vic = 1 the guest judges its contacts, 0 back */
#define EV_CRASH 7                  /* guest -> host: att = the guest's racer, vic = the rival the guest crashed */
static const char *const k_ev_name[8] = { "takedown", "slam", "slam (2)", "shunt", "contact", "road rage partner takedown",
                                          "hand-off", "handed crash" };
static void rr_partner_apply(int att, int vic);

static unsigned long long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}

/* an event for the other copy (the flip's thread) */
static uint32_t ev_push(int type, int att, int vic)
{
    sync_ev *e;
    if (type < 0 || type > 7 || att < 0 || att > 5 || vic < 0 || vic > 5)
        return 0;
    if (type && type < 5) {
        unsigned long long now = mono_ms();
        if (now - s_hit_last[type][att][vic] < 250)
            return 0;
        s_hit_last[type][att][vic] = now;
    }
    if (s_out_next - s_out_acked > EV_Q) {
        xnet_hle_log("[SYNC] %s: event queue full (%u unacked): %s %d -> %d dropped", s_role == 1 ? "host" : "guest",
                     s_out_next - s_out_acked - 1u, k_ev_name[type], att, vic);
        return 0;
    }
    e = &s_out[s_out_next % EV_Q];
    e->id = s_out_next++;
    e->type = (uint8_t)type;
    e->att = (uint8_t)att;
    e->vic = (uint8_t)vic;
    e->t = mono_ms();
    e->late = 0;
    xnet_hle_log("[SYNC] %s: event %u out: %s, racer %d on racer %d; frame %u", s_role == 1 ? "host" : "guest",
                 e->id, k_ev_name[type], att, vic, MEM32(FRAME));
    return e->id;
}

/* the network player record (P) whose racer (P + 0x6F0) is racer idx on this
 * copy, when the other copy owns it: the guest's host P and proxies, the
 * host's guest P; 0 for a racer this copy owns */
static uint32_t remote_p(int idx)
{
    int k;
    if (s_role == 1)
        return idx == 1 ? other_player() : 0;
    if (idx == 0)
        return s_host_p;
    for (k = 0; k < s_npx; k++)
        if (s_px[k].racer == idx)
            return MEM32(PEERS + 4u * (uint32_t)idx) == s_px[k].pp ? s_px[k].pp : 0;
    return 0;
}

static void hand_apply(int type, int att, int vic);

/* an event from the other copy, through the title's 0x102B70(P, the decoded
 * state): +0x2C type, +0x28 racer, +0x24 "P's racer did it"; the event bytes
 * +0x17..+0x1A none; +0xC keeps P + 0x4D9D. One side of the pair is always
 * P's racer: the victim's P when the other copy owns the victim (a verdict),
 * else the attacker's (a hit on a car of ours) */
static void ev_apply(int type, int att, int vic)
{
    uint32_t P, st, args[2], nr = MEM32(NRACERS), V, before = 0, after = 0;
    int didit, racer;
    if (type == EV_HAND || type == EV_CRASH) {
        hand_apply(type, att, vic);
        return;
    }
    if (att < 0 || vic < 0 || (uint32_t)att >= nr || (uint32_t)vic >= nr || att == vic || type > EV_RR_PARTNER)
        return;
    if (type == EV_RR_PARTNER) {
        rr_partner_apply(att, vic);
        return;
    }
    if ((P = remote_p(vic)) != 0) {
        didit = 0;
        racer = att;
    } else if ((P = remote_p(att)) != 0) {
        didit = 1;
        racer = vic;
    } else {
        xnet_hle_log("[SYNC] %s: %s %d -> %d: neither racer is the other copy's here", s_role == 1 ? "host" : "guest",
                     k_ev_name[type], att, vic);
        return;
    }
    if (!s_scratch && !(s_scratch = title_alloc(0x100u)))
        return;
    V = MEM32(RACERS + 4u * (uint32_t)vic);
    if (type == 0 && ok_va(V))
        before = MEM8(V + 0x15D6u) ? MEM32(V + 0x15DCu) : 0;
    st = s_scratch + 0xC0u;
    memset((void *)XBOX_PTR(st), 0, 0x40u);
    MEM8(st + 0x0Cu) = MEM8(P + 0x4D9Du);
    MEM8(st + 0x24u) = (uint8_t)didit;
    MEM32(st + 0x28u) = (uint32_t)racer;
    MEM32(st + 0x2Cu) = (uint32_t)type;
    args[0] = P;
    args[1] = st;
    call_regs(sub_00102B70, 0, 0, 0, args, 2);
    s_ev_applied++;
    if (type == 0 && ok_va(V)) {
        uint32_t A = MEM32(RACERS + 4u * (uint32_t)att);
        after = MEM8(V + 0x15D6u) ? MEM32(V + 0x15DCu) : 0;
        if (before == A && (att <= 1 && vic <= 1)) {
            /* two humans: the title's record flag (0x1906D0 / 0x190700 ->
             * 0x102B70) got there first; 0x199160 refused the second one */
            s_td_agreed++;
            xnet_hle_log("[SYNC] %s: takedown racer %d on racer %d already credited by the title's record; frame %u",
                         s_role == 1 ? "host" : "guest", att, vic, MEM32(FRAME));
        } else if (after == A && before != A) {
            s_td_agreed++;
            xnet_hle_log("[SYNC] %s: takedown applied: racer %d on racer %d (the owner's verdict); frame %u",
                         s_role == 1 ? "host" : "guest", att, vic, MEM32(FRAME));
        } else {
            s_td_refused++;
            xnet_hle_log("[SYNC] %s: takedown racer %d on racer %d NOT applied: racer %d already taken down by %08x "
                         "(racer %08x); frame %u", s_role == 1 ? "host" : "guest", att, vic, vic, before, A, MEM32(FRAME));
        }
    } else if (type)
        xnet_hle_log("[SYNC] %s: %s applied: racer %d on racer %d; frame %u", s_role == 1 ? "host" : "guest",
                     k_ev_name[type], att, vic, MEM32(FRAME));
}

/* the guest: the title's hit bits about racers 2..5 on its host peer (it sets
 * them for every peer, but its record only carries the receiver's own racer):
 * 0x4D93[i] "I did it to racer i", 0x4D8D[i] "racer i did it to me"; bit 0
 * (takedown) is carried by bo3_sync_takedown instead */
static void guest_hits(void)
{
    int i, b, t;
    for (i = 2; i < 6; i++)
        for (b = 0; b < 2; b++) {
            uint32_t at = s_host_p + (b ? 0x4D8Du : 0x4D93u) + (uint32_t)i;
            uint8_t v = MEM8(at);
            if (!v)
                continue;
            MEM8(at) = 0;
            for (t = 1; t < 5; t++)
                if (v & (1u << t))
                    ev_push(t, b ? i : 1, b ? 1 : i);
        }
}

/* phase 6 (coopause.c): the pause's events ride the same acked channel,
 * types from BO3_PAUSE_EV0 up; one byte of argument (in the attacker's place) */
static const char *ev_name(int type)
{
    if (type >= BO3_PAUSE_EV0)
        return bo3_pause_ev_name(type);
    return type >= 0 && type < (int)(sizeof k_ev_name / sizeof k_ev_name[0]) ? k_ev_name[type] : "?";
}

int bo3_sync_role(void) { return s_role; }

uint32_t bo3_sync_ctl_push(int type, int arg)
{
    sync_ev *e;
    if (s_role == 0 || type < BO3_PAUSE_EV0 || type > 255)
        return 0;
    if (s_out_next - s_out_acked > EV_Q) {
        xnet_hle_log("[SYNC] %s: event queue full (%u unacked): %s dropped", s_role == 1 ? "host" : "guest",
                     s_out_next - s_out_acked - 1u, ev_name(type));
        return 0;
    }
    e = &s_out[s_out_next % EV_Q];
    e->id = s_out_next++;
    e->type = (uint8_t)type;
    e->att = (uint8_t)arg;
    e->vic = 0;
    e->t = mono_ms();
    e->late = 0;
    return e->id;
}

int bo3_sync_ctl_acked(uint32_t id)
{
    return id && (int32_t)(s_out_acked - id) >= 0;
}

/* both copies, every flip: the acks, the events in, then (every SEND_MS) the
 * unacked events out with our ack */
static void ev_flip(void)
{
    static unsigned long long next, next_late;
    unsigned long long now = mono_ms();
    uint32_t pa = s_peer_ack, id;
    if ((int32_t)(pa - s_out_acked) > 0 && (int32_t)(pa - s_out_next) < 0)
        s_out_acked = pa;
    while (s_ev_seen != s_ev_in_n) {
        uint32_t slot = s_ev_seen % EV_IN;
        s_ev_seen++;
        if (s_ev_in_n - s_ev_seen >= EV_IN)
            continue;                               /* overrun: resent anyway */
        if (s_ev_in_id[slot] != s_in_next)
            continue;                               /* a copy, or after a gap: resent */
        s_in_next++;
        s_ack_changed = now;
        if (s_ev_in[slot][0] >= BO3_PAUSE_EV0)
            bo3_pause_event(s_ev_in[slot][0], s_ev_in[slot][1]);
        else
            ev_apply(s_ev_in[slot][0], s_ev_in[slot][1], s_ev_in[slot][2]);
    }
    if (now >= next_late) {
        next_late = now + 1000;
        for (id = s_out_acked + 1u; id != s_out_next; id++) {
            sync_ev *e = &s_out[id % EV_Q];
            if (!e->late && now - e->t > 3000) {
                e->late = 1;
                xnet_hle_log("[SYNC] %s: event %u (%s %d -> %d) unacked for %llu ms (the link?)",
                             s_role == 1 ? "host" : "guest", id, ev_name(e->type), e->att, e->vic, now - e->t);
            }
        }
    }
    if (now < next)
        return;
    next = now + SEND_MS;
    if (s_out_next - s_out_acked > 1u || now - s_ack_changed < 1000) {
        uint8_t d[16 + EV_MAX * 8];
        uint32_t ack = s_in_next - 1u;
        uint16_t race = (uint16_t)s_race_id;
        int n = 0;
        memset(d, 0, sizeof d);
        memcpy(d, "TKAI", 4);
        d[4] = 2;
        d[6] = 3;
        memcpy(d + 8, &ack, 4);
        memcpy(d + 12, &race, 2);
        for (id = s_out_acked + 1u; id != s_out_next && n < EV_MAX; id++, n++) {
            const sync_ev *e = &s_out[id % EV_Q];
            uint8_t *o = d + 16 + n * 8;
            memcpy(o, &e->id, 4);
            o[4] = e->type;
            o[5] = e->att;
            o[6] = e->vic;
        }
        d[5] = (uint8_t)n;
        if (bo3_link_send(d, 16 + (n ? n : 1) * 8))
            s_ev_sent++;
    }
}

/* the title's Score::Takedown 0x199160 (esi the attacker's score S, edi the
 * victim racer; al 1 when it credited), wrapped (recomp_manual_pal.c). From
 * 0x197340 (a credit this copy judged, return 0x1973C6) on a racer the other
 * copy owns (kind 2): skipped, as the title skips a racer already taken
 * down, unless it is the crasher's aftertouch (0x197730's third block: a
 * local human, judged by its own copy in the title, which sees it alone). A
 * credit this copy judged on its own racer goes to the other copy, the two
 * humans included: the title's record flag for them (0x1906D0 / 0x190700)
 * rides one record only (0x102B20 clears it after the send), and while the
 * victim's car is crashed on the receiving copy that record goes to the
 * crash replay ring (0x1011E0, P+0x176C), which 0x101260 drops unapplied
 * when the replay's sequence steps past it (td4: the host never credited).
 * Whichever reaches the other copy first is credited by 0x199160; it
 * refuses the second (the victim's +0x15D6). */
static uint32_t s_score[6];   /* each racer's score S seen at a credit (run 3: S+0x68 on both copies) */

void bo3_sync_takedown(void (*gen)(void))
{
    uint32_t ret = MEM32(g_esp), S = g_esi, V = g_edi, A;
    int ai, vi, after, handed;
    if (s_role != 0 && ok_va(S) && ok_va(A = MEM32(S + 0xC8u)) && (ai = (int8_t)MEM8(A + 0x19BCu)) >= 0 && ai < 6)
        s_score[ai] = S;
    if (s_role == 0 || ret != 0x001973C6u || !ok_va(S) || !ok_va(V) || !ok_va(A = MEM32(S + 0xC8u))) {
        bo3_trace_call(3, gen);
        return;
    }
    ai = (int8_t)MEM8(A + 0x19BCu);
    vi = (int8_t)MEM8(V + 0x19BCu);
    after = vi >= 0 && vi < 6 && MEM8(S + 0x4F0u + (uint32_t)vi) && MEM32(A + 0x1920u) == 0u;
    /* the contact hand-off: a rival's crash the guest judged is the guest's to
     * credit (its copy saw the contact); the host's own judge leaves it */
    handed = vi >= 2 && vi < 6 && s_hand_crash[vi];
    if ((MEM32(V + 0x1920u) == 2u && !after && !(s_role == 2 && handed)) ||
        (s_role == 1 && handed && MEM32(V + 0x1920u) == 1u && !after)) {
        g_eax &= ~0xFFu;
        g_esp += 4u;                                /* its ret: not credited here */
        s_td_skipped++;
        xnet_hle_log("[SYNC] %s: takedown racer %d on racer %d judged by the owner of racer %d, not here; frame %u",
                     s_role == 1 ? "host" : "guest", ai, vi, vi, MEM32(FRAME));
        return;
    }
    bo3_trace_call(3, gen);
    if (g_eax & 0xFFu) {
        s_td_judged++;
        xnet_hle_log("[SYNC] %s: takedown racer %d on racer %d judged here%s; frame %u", s_role == 1 ? "host" : "guest",
                     ai, vi, after ? " (aftertouch)" : "", MEM32(FRAME));
        ev_push(0, ai, vi);
    }
}

/* the host: a hit by one of its AI on the guest's car (the title raises its
 * flags for a local human and a network racer only). kind 1 slam (0x197EE0:
 * ecx the attacker's car, edi the victim's, al the slam's kind), 3 shunt
 * (0x198020: eax the attacker's car, ebx the victim's), 4 contact (0x1981A0:
 * ecx the attacker racer, eax the victim racer); al 1 when it counted */
static void sync_hit(int which, void (*gen)(void))
{
    uint32_t A = 0, V = 0, slam2 = g_eax & 0xFFu;
    if (s_role == 1) {
        if (which == 1 && ok_va(g_ecx) && ok_va(g_edi)) {
            A = MEM32(g_ecx + 0x13F4u);
            V = MEM32(g_edi + 0x13F4u);
        } else if (which == 3 && ok_va(g_eax) && ok_va(g_ebx)) {
            A = MEM32(g_eax + 0x13F4u);
            V = MEM32(g_ebx + 0x13F4u);
        } else if (which == 4) {
            A = g_ecx;
            V = g_eax;
        }
    }
    if (which == 4)
        bo3_trace_call(1, gen);
    else
        gen();
    if (s_role == 1 && (g_eax & 0xFFu) && ok_va(A) && ok_va(V) && MEM32(A + 0x1920u) == 1u && MEM32(V + 0x1920u) == 2u)
        ev_push(which == 1 ? (slam2 ? 2 : 1) : which, (int8_t)MEM8(A + 0x19BCu), (int8_t)MEM8(V + 0x19BCu));
}

/* Road Rage's takedown (the RR mode object's +0x5C, 0x25F30: ecx the mode,
 * [esp+4] the victim racer, [esp+8] the attacker), wrapped
 * (recomp_manual_pal.c). After the Race part (0x274E0, boost) it counts a
 * takedown for Road Rage through 0x261C0 (eax the victim, ecx the mode, the
 * attacker pushed) only for a victim of kind 1 (AI) and an attacker of kind 0
 * (a local human). 0x261C0 has two halves: the victim's (its in-race count
 * +0x16C8 down, the cars-alive count 0x73A4B4 down: the AI racer update then
 * takes it out of the race at 0x170B78 -> 0x171760 and the spawner 0x25910
 * brings it back ahead of its human) and the attacker's (+0x113C, then, for
 * the local human that did it, the points, the bronze / silver / gold steps
 * and their banners 0x19A1B0). In co-op the guest's takedown of a rival
 * misses both: on the host the guest is kind 2, on the guest the rival
 * (a proxy) is. So, as the title does for a split-screen human:
 * - host, an AI taken down by the guest: 0x261C0 as is (the AI's halves are
 *   the host's, it owns the AI; +0x113C on the guest's racer here; the HUD
 *   loop finds no local human and does nothing);
 * - guest, a proxy taken down by the guest: 0x261C0 for the attacker's
 *   half, the proxy's +0x16C8 / +0x16C4 and 0x73A4B4 kept as they were (the
 *   host runs the victim's half on the AI itself for this same takedown).
 * Called once per takedown on each copy: the judge's 0x199160 on one, the
 * verdict's (0x102B70 -> 0x199160) on the other.
 *
 * Two humans (Tanguy, 2026-12-06: a partner takedown counts, as the title
 * has it). 0x25F30's other branch: a human victim (kind 0) whose damage meter
 * +0x16C4 (1.0 full at the RR start 0x25FB0, worn by 0x23D30) is below 0.3
 * -> 0x261C0 with the attacker: the victim is wrecked (+0x16C8 to 0, at
 * 0 the mode's +0x4C: 0x18E350(4 / 5), [0x60ED34] = 5) and the attacker
 * counts. Only the victim's copy has the meter and runs that branch (there
 * the attacker, the other human, is kind 2, which the branch does not ask
 * about): it counts on the attacker's racer there, then sends
 * EV_RR_PARTNER; the attacker's copy runs 0x261C0's attacker half for its
 * own human (rr_partner_apply), the victim's half being the victim's copy's.
 * Whichever copy judged the takedown (the victim's, or the attacker's
 * aftertouch through the verdict), 0x25F30 runs once on the victim's copy. */
extern void sub_000261C0(void);
static long s_rr_counted, s_rr_partner;

#define STAGE     0x004D5690u       /* the stage; + 0x1B8 its mode object */
#define RR_MODE   0x004D4F48u       /* the career's Road Rage object */

/* 0x261C0's attacker half only: the victim's +0x16C8 at 0 for the call (no
 * wreck, no alive count), then the victim's +0x16C8 / +0x16C4 and 0x73A4B4
 * put back: the victim's half belongs to the copy that owns it */
static void rr_attacker_half(uint32_t mode, uint32_t V, uint32_t A)
{
    uint32_t in_race = MEM32(V + 0x16C8u), meter = MEM32(V + 0x16C4u), alive = MEM32(ALIVE), args[1];
    args[0] = A;
    MEM32(V + 0x16C8u) = 0;
    call_regs(sub_000261C0, V, mode, 0, args, 1);
    MEM32(V + 0x16C8u) = in_race;
    MEM32(V + 0x16C4u) = meter;
    MEM32(ALIVE) = alive;
}

void bo3_sync_rr_takedown(void (*gen)(void))
{
    uint32_t mode = g_ecx, V = MEM32(g_esp + 4u), A = MEM32(g_esp + 8u), args[1];
    int vi, ai, partner = 0;
    if (s_role != 0 && ok_va(V) && ok_va(A) && MEM32(V + 0x1920u) == 0u && MEM32(A + 0x1920u) == 2u
        && (int8_t)MEM8(A + 0x19BCu) <= 1 && MEMF(V + 0x16C4u) < 0.3f)
        partner = 1;                                /* 0x25F95's test, before 0x261C0 wears the meter */
    gen();
    if (s_role == 0 || !ok_va(mode) || !ok_va(V) || !ok_va(A))
        return;
    vi = (int8_t)MEM8(V + 0x19BCu);
    ai = (int8_t)MEM8(A + 0x19BCu);
    args[0] = A;
    if (partner) {
        s_rr_partner++;
        xnet_hle_log("[SYNC] %s: road rage takedown racer %d on racer %d (the other human) counted here (0x261C0: "
                     "racer %d meter %.2f in race %d); frame %u", s_role == 1 ? "host" : "guest", ai, vi, vi,
                     (double)MEMF(V + 0x16C4u), (int)MEM32(V + 0x16C8u), MEM32(FRAME));
        ev_push(EV_RR_PARTNER, ai, vi);
    } else if (s_role == 1 && MEM32(V + 0x1920u) == 1u && MEM32(A + 0x1920u) == 2u && ai == 1) {
        call_regs(sub_000261C0, V, mode, 0, args, 1);
        s_rr_counted++;
        xnet_hle_log("[SYNC] host: road rage takedown racer %d on racer %d counted (0x261C0: racer %d in race %d, "
                     "alive %d; racer %d count %u); frame %u", ai, vi, vi, (int)MEM32(V + 0x16C8u), (int)MEM32(ALIVE),
                     ai, MEM32(A + 0x113Cu), MEM32(FRAME));
    } else if (s_role == 2 && MEM32(V + 0x1920u) == 2u && MEM32(A + 0x1920u) == 0u && vi >= 2 && remote_p(vi) != 0) {
        rr_attacker_half(mode, V, A);               /* the victim's half: the host's */
        s_rr_counted++;
        xnet_hle_log("[SYNC] guest: road rage takedown racer %d on racer %d counted (0x261C0: racer %d count %u, "
                     "takedowns %u, step %d); frame %u", ai, vi, ai, MEM32(A + 0x113Cu), MEM32(A + 0x1138u),
                     (int)MEM32(A + 0x1144u), MEM32(FRAME));
    }
}

/* EV_RR_PARTNER in: the other copy's human was wrecked by a takedown of ours
 * in Road Rage, counted there; the attacker half here, for our human */
static void rr_partner_apply(int att, int vic)
{
    uint32_t mode = ok_va(MEM32(STAGE)) ? MEM32(MEM32(STAGE) + 0x1B8u) : 0;
    uint32_t A = MEM32(RACERS + 4u * (uint32_t)att), V = MEM32(RACERS + 4u * (uint32_t)vic);
    if (mode != RR_MODE || !ok_va(A) || !ok_va(V) || MEM32(A + 0x1920u) != 0u || MEM32(V + 0x1920u) != 2u) {
        xnet_hle_log("[SYNC] %s: road rage partner takedown racer %d on racer %d not counted (mode %08x, kinds %d / %d)",
                     s_role == 1 ? "host" : "guest", att, vic, mode, ok_va(A) ? (int)MEM32(A + 0x1920u) : -1,
                     ok_va(V) ? (int)MEM32(V + 0x1920u) : -1);
        return;
    }
    rr_attacker_half(mode, V, A);
    s_rr_partner++;
    xnet_hle_log("[SYNC] %s: road rage partner takedown racer %d on racer %d counted (the victim's copy's; racer %d "
                 "count %u, takedowns %u, step %d); frame %u", s_role == 1 ? "host" : "guest", att, vic, att,
                 MEM32(A + 0x113Cu), MEM32(A + 0x1138u), (int)MEM32(A + 0x1144u), MEM32(FRAME));
}

void bo3_sync_slam(void (*gen)(void)) { sync_hit(1, gen); }
void bo3_sync_shunt(void (*gen)(void)) { sync_hit(3, gen); }
void bo3_sync_contact(void (*gen)(void)) { sync_hit(4, gen); }

/* ---- phase 6: the contact hand-off (README "Phase 6: contact hand-off") ----
 *
 * The title decides a car-on-car crash in 0x112550 (the contact pair at
 * [esp+4]: +0x24 / +0x28 the two collision objects, [obj+0xC] the car): car
 * a crashes (0x10DFD0, the pair in edi) when the collision table 0x39B170
 * [class a * 7 + class b] says so, class from 0x10FF20 (0 a car this copy
 * runs, 1 a network car). Row 1 is all zero: a car crashes only on the copy
 * that owns it, against that copy's view of the other car, as the title has
 * it for two humans. For a rival (the host's) and the guest's car, that is the
 * host against a delayed copy of the guest, while the guest sees the contact
 * on time. The hand-off gives that one pair's verdict to the guest while the
 * rival is near the guest's car and away from the host's: the host reads its
 * table entry (rival a, guest b) as 0, the guest reads its entry (proxy a,
 * guest b) as the title's local-on-local one, so the title's own 0x112550
 * crashes the proxy on the guest (0x10DFD0 -> 0x10E050, the judge 0x197730);
 * the guest sends EV_CRASH and the host crashes its AI with the title's
 * 0x10DFD0 (as a track trigger does, no pair). Until the host's records carry
 * that crash (or 1.5 s), the guest keeps its own (the record's "new" flag
 * +0x1A94 dropped while the record says not crashed), so 0x10F6A0 does not
 * reset it. The takedown credit for such a crash is the guest's (its judge;
 * bo3_sync_takedown), the verdict to the host as phase 3's. The host hands
 * off (EV_HAND 1) when the guest's car is within s_hand_in of the rival and
 * the host's is not; back (EV_HAND 0) when the guest's car is beyond
 * s_hand_out, or the host's within s_hand_in, for 0.5 s, the rival not in a
 * handed crash; the host judges again once the guest has acked it. Switch
 * TAKEDAWN_COOP_HANDOFF=1 (or =in,out in units; off by default until runs
 * measure it). */
extern void sub_0010FF20(void);
extern void sub_0010DFD0(void);     /* the title's crash entry (README "SR4") */
#define CRASH_MGR 0x0064AFF8u
#define CAR_TABLE 0x0064B69Cu
#define COLL_TAB  0x0039B170u

static int hand_on(void)
{
    if (s_hand_on < 0) {
        const char *e = getenv("TAKEDAWN_COOP_HANDOFF");
        s_hand_on = e && *e && *e != '0';
        if (s_hand_on && strchr(e, ',')) {
            float a = (float)atof(e), b = (float)atof(strchr(e, ',') + 1);
            if (a > 1.f && b > a) {
                s_hand_in = a;
                s_hand_out = b;
            }
        }
    }
    return s_hand_on && s_role != 0;
}

static uint32_t racer_car(int idx)
{
    uint32_t c = MEM32(CAR_TABLE + 0x30u * (uint32_t)idx);
    return idx >= 0 && idx < 6 && (uint32_t)idx < MEM32(NRACERS) && ok_va(c) ? c : 0;
}

static float car_d2(uint32_t a, uint32_t b)
{
    uint32_t ma = MEM32(a + 0x204u), mb = MEM32(b + 0x204u);
    float dx, dy, dz;
    if (!ok_va(ma) || !ok_va(mb))
        return 1e30f;
    dx = MEMF(ma + 0x30u) - MEMF(mb + 0x30u);
    dy = MEMF(ma + 0x34u) - MEMF(mb + 0x34u);
    dz = MEMF(ma + 0x38u) - MEMF(mb + 0x38u);
    return dx * dx + dy * dy + dz * dz;
}

/* the title's class of a collision object (0x10FF20, ecx the object) */
static int coll_class(uint32_t obj)
{
    return (int)call_all(sub_0010FF20, 0, 0, obj, 0, NULL, 0);
}

/* a car's racer index, -1 when it has none */
static int car_racer(uint32_t car)
{
    int i;
    for (i = 0; i < 6 && (uint32_t)i < MEM32(NRACERS); i++)
        if (racer_car(i) == car)
            return i;
    return -1;
}

/* the title's crash of a car of ours, as a track trigger has it (no info,
 * no pair): 0x10DFD0(crash manager, car, racer) */
static void crash_car(uint32_t car, int idx)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    PUSH32(g_esp, (uint32_t)idx);
    PUSH32(g_esp, car);
    PUSH32(g_esp, CRASH_MGR);
    PUSH32(g_esp, 0u);
    g_esi = 0;
    g_edi = 0;
    sub_0010DFD0();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
}

/* 0x112550, wrapped (recomp_manual_pal.c): the pair's table entry as the
 * hand-off has it, for this call only */
void bo3_sync_car_contact(void (*gen)(void))
{
    uint32_t pair = MEM32(g_esp + 4u), oa, ob, ca, cb, rival_car, at = 0;
    int ra, rb, rival, cla, clb, was = 0;
    uint8_t keep = 0;
    if (!hand_on() || !ok_va(pair) || !ok_va(oa = MEM32(pair + 0x24u)) || !ok_va(ob = MEM32(pair + 0x28u)) ||
        !ok_va(ca = MEM32(oa + 0xCu)) || !ok_va(cb = MEM32(ob + 0xCu))) {
        gen();
        return;
    }
    ra = car_racer(ca);
    rb = car_racer(cb);
    if (!((ra == 1 && rb >= 2) || (rb == 1 && ra >= 2)) || !s_hand[ra == 1 ? rb : ra]) {
        gen();
        return;
    }
    rival = ra == 1 ? rb : ra;
    rival_car = ra == 1 ? cb : ca;
    cla = coll_class(ra == 1 ? ob : oa);            /* the rival's class here */
    clb = coll_class(ra == 1 ? oa : ob);            /* the guest's car's */
    if (cla < 0 || cla > 6 || clb < 0 || clb > 6) {
        gen();
        return;
    }
    at = COLL_TAB + (uint32_t)(cla * 7 + clb);      /* "the rival crashes from the guest's car" */
    keep = MEM8(at);
    if (s_role == 1)
        MEM8(at) = 0;                               /* the guest has the word */
    else if (s_hand[rival] == 1)
        MEM8(at) = MEM8(COLL_TAB + (uint32_t)(clb * 7 + clb));   /* as if the proxy were ours */
    was = MEM8(rival_car + 0x210u);
    gen();
    MEM8(at) = keep;
    if (s_role == 2 && !was && MEM8(rival_car + 0x210u)) {
        s_hand_crash[rival] = 1;
        s_hold[rival] = mono_ms() ? mono_ms() : 1;
        s_hand_crashes++;
        xnet_hle_log("[SYNC] guest: racer %d crashed by the guest's car here (hand-off); frame %u", rival, MEM32(FRAME));
        ev_push(EV_CRASH, 1, rival);
    }
}

static void hand_apply(int type, int att, int vic)
{
    uint32_t car;
    if (type == EV_HAND && s_role == 2 && att >= 2 && att < 6) {
        s_hand[att] = vic ? 1 : 0;
        s_hand_n += vic ? 1 : 0;
        xnet_hle_log("[SYNC] guest: racer %d's contacts with our car %s; frame %u", att,
                     vic ? "judged here (hand-off)" : "back to the host", MEM32(FRAME));
    } else if (type == EV_CRASH && s_role == 1 && att == 1 && vic >= 2 && vic < 6 && (car = racer_car(vic)) != 0) {
        if (MEM8(car + 0x210u)) {
            xnet_hle_log("[SYNC] host: racer %d already crashed here (hand-off crash from the guest); frame %u", vic,
                         MEM32(FRAME));
            return;
        }
        s_hand_crash[vic] = 1;
        crash_car(car, vic);
        xnet_hle_log("[SYNC] host: racer %d crashed as the guest judged it (hand-off), crashed %u; frame %u", vic,
                     MEM8(car + 0x210u), MEM32(FRAME));
    }
}

/* every flip: the host hands off and back; both end a handed crash with the
 * car's crash */
static void hand_flip(void)
{
    unsigned long long now = mono_ms();
    uint32_t gc = racer_car(1), hc = racer_car(0), car;
    int k;
    if (!hand_on() || !gc || !hc)
        return;
    for (k = 2; k < 6 && (uint32_t)k < MEM32(NRACERS); k++) {
        if (!(car = racer_car(k)))
            continue;
        if (s_hand_crash[k] && !MEM8(car + 0x210u) && !(s_role == 2 && s_hold[k])) {
            s_hand_crash[k] = 0;                    /* the car is back on the road */
        }
        if (s_role != 1)
            continue;
        {
            float dg = car_d2(car, gc), dh = car_d2(car, hc), in2 = s_hand_in * s_hand_in, out2 = s_hand_out * s_hand_out;
            int crashed = MEM8(car + 0x210u) || MEM8(gc + 0x210u);
            if (s_hand[k] == 0) {
                if (dg < in2 && dh > in2 && !crashed && MEM32(P1_PHASE) == 2u) {
                    if ((s_hand_ev[k] = ev_push(EV_HAND, k, 1)) != 0) {
                        s_hand[k] = 1;              /* the host leaves it from now */
                        s_hand_far[k] = 0;
                        s_hand_n++;
                    }
                }
            } else if (s_hand[k] == 1) {
                if ((dg > out2 || dh < in2 || MEM32(P1_PHASE) != 2u) && !s_hand_crash[k]) {
                    if (!s_hand_far[k])
                        s_hand_far[k] = now;
                    else if (now - s_hand_far[k] >= 500 && (s_hand_ev[k] = ev_push(EV_HAND, k, 0)) != 0)
                        s_hand[k] = 2;
                } else
                    s_hand_far[k] = 0;
            } else if ((int32_t)(s_out_acked - s_hand_ev[k]) >= 0) {
                s_hand[k] = 0;                      /* the guest has it: the host judges again */
            }
        }
    }
}

/* the guest, after the title's per-peer tail took a proxy's record: while a
 * crash the guest judged is not in the host's records yet, the record is not
 * "new" (0x10F6A0 would reset the crashed proxy on it) */
static void hand_hold(int k)
{
    int r = s_px[k].racer;
    uint32_t drv = s_px[k].drv;
    unsigned long long now;
    if (r < 2 || r > 5 || !s_hold[r])
        return;
    now = mono_ms();
    if (MEM8(drv + 0x1A24u)) {
        s_hold[r] = 0;                              /* the host's crash: the title follows it */
        xnet_hle_log("[SYNC] guest: racer %d's crash in the host's records; frame %u", r, MEM32(FRAME));
    } else if (now - s_hold[r] > 1500) {
        s_hold[r] = 0;
        s_hand_timeouts++;
        xnet_hle_log("[SYNC] guest: racer %d's crash never came from the host (1.5 s): the title's reset; frame %u", r,
                     MEM32(FRAME));
    } else if (MEM8(drv + 0x1A94u)) {
        MEM8(drv + 0x1A94u) = 0;
        s_hand_held++;
    }
}

/* Test switch TAKEDAWN_COOP_TEST_TD=s (not in release builds), phase 3's
 * forced run: from s seconds into the race, the first car near enough for the
 * title's judge (0x197730: within 160 units) gets the title's "last hit by"
 * (0x197A20) and the title's crash (0x10DFD0), once. On the host: the
 * nearest AI, hit by the guest's car (the host judges, the guest gets the
 * verdict: count, boost, banner). On the guest: its own car, hit by the
 * nearest proxy (the guest judges, the host gets the verdict).
 * "<s>h", on either copy: its own car, hit by the other human's car (the
 * victim's copy judges). "<s>hw": the same with its own Road Rage damage
 * meter (+0x16C4) worn to 0.2 first, so that 0x25F30's human-victim test
 * (meter < 0.3) holds: the partner takedown that counts in Road Rage (and
 * wrecks the victim, as in the title). */
#if SYNC_BUILT && !defined(BO3_RELEASE_BUILD)
extern void sub_00197A20(void);
extern void sub_0010DFD0(void);
static void test_td(void)
{
    static int secs = -2, humans, worn;
    static unsigned long long t0;
    static uint32_t race_done = 0xFFFFFFFFu, t0_race = 0xFFFFFFFFu;
    uint32_t nr = MEM32(NRACERS), me, i, best = 0, A, V, car;
    float bd = 120.f * 120.f;
    if (secs == -2) {
        const char *e = getenv("TAKEDAWN_COOP_TEST_TD");
        secs = e && *e ? atoi(e) : -1;
        humans = e && strchr(e, 'h') != NULL;      /* "20h": our car hit by the other human's (run 4) */
        worn = e && strchr(e, 'w') != NULL;        /* "20hw": Road Rage, our meter worn first */
    }
    if (secs < 0 || race_done == s_race_id || MEM32(P1_PHASE) != 2u)
        return;
    if (t0_race != s_race_id) {
        t0_race = s_race_id;                        /* racing from now */
        t0 = mono_ms();
        return;
    }
    if (mono_ms() - t0 < (unsigned long long)secs * 1000ull)
        return;
    me = humans && s_role == 1 ? 0u : 1u;          /* the guest's car on both copies; "h": our own */
    for (i = 0; i < nr && i < 6u; i++) {
        uint32_t R = MEM32(RACERS + 4u * i), G = MEM32(RACERS + 4u * me);
        float dx, dy, dz, d;
        if (i == me || !ok_va(R) || !ok_va(G))
            continue;
        if (humans ? i != 1u - me
                   : s_role == 1 ? MEM32(R + 0x1920u) != 1u : remote_p((int)i) == 0 || i == 0u)
            continue;                               /* the host: its AI; the guest: proxies (or the host's car) */
        dx = MEMF(R + 0x40u) - MEMF(G + 0x40u);
        dy = MEMF(R + 0x44u) - MEMF(G + 0x44u);
        dz = MEMF(R + 0x48u) - MEMF(G + 0x48u);
        d = dx * dx + dy * dy + dz * dz;
        if (d < bd && !MEM8(R + 0x18FAu)) {
            bd = d;
            best = i;
        }
    }
    if (!best && !(humans && bd < 120.f * 120.f))
        return;
    race_done = s_race_id;
    A = MEM32(RACERS + 4u * (s_role == 1 && !humans ? me : best));
    V = MEM32(RACERS + 4u * (s_role == 1 && !humans ? best : me));
    /* the AI's car (racer + 0x2440); the guest's own: player car [R + 0x27D0]
     * (0x6681A0 + i x 0x4AD0, as 0x197730 finds it) */
    car = s_role == 1 && !humans ? MEM32(V + 0x2440u) : 0x006681A0u + MEM32(V + 0x27D0u) * 0x4AD0u;
    if (!ok_va(car)) {
        xnet_hle_log("[SYNC] test takedown: racer %u has no car", s_role == 1 && !humans ? best : me);
        return;
    }
    if (worn && humans && MEMF(V + 0x16C4u) > 0.2f) {
        xnet_hle_log("[SYNC] test takedown: racer %d's road rage meter %.2f -> 0.20", (int8_t)MEM8(V + 0x19BCu),
                     (double)MEMF(V + 0x16C4u));
        MEMF(V + 0x16C4u) = 0.2f;
    }
    xnet_hle_log("[SYNC] test takedown: racer %d hits racer %d (%.0f units), then its crash; frame %u",
                 (int8_t)MEM8(A + 0x19BCu), (int8_t)MEM8(V + 0x19BCu), (double)__builtin_sqrtf(bd), MEM32(FRAME));
    {
        uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
        PUSH32(g_esp, 0u);
        g_ecx = A + 0x10D0u;                        /* the attacker's S */
        g_eax = V;
        sub_00197A20();
        g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
        PUSH32(g_esp, (uint32_t)(int8_t)MEM8(V + 0x19BCu));
        PUSH32(g_esp, car);
        PUSH32(g_esp, 0x0064AFF8u);                 /* the crash manager */
        PUSH32(g_esp, 0u);
        g_esi = 0;                                  /* no crash info */
        g_edi = 0;                                  /* no collision pair */
        sub_0010DFD0();
        g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
    }
}
#else
static void test_td(void) {}
#endif

static void rx_log(void);

void bo3_sync_flip(void)
{
    static unsigned long long next, next_log;
    unsigned long long now;
    struct timespec ts;
    if (s_role == 0 || !g_xbox_mem_offset)
        return;
    if (s_role == 2 && s_npx) {
        guest_apply();
        guest_hits();
    }
    ev_flip();
    hand_flip();
    test_td();
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
    if (s_role == 1 && MEM32(P1_PHASE) >= 1u && MEM32(P1_PHASE) <= 3u && now >= next) {
        next = now + SEND_MS;
        host_send();
    }
    if (now >= next_log) {
        next_log = now + 5000;
        rx_log();
        if (s_sent || s_got || s_applied || s_ev_sent) {
            int k;
            char line[400];
            int o = snprintf(line, sizeof line, "[SYNC] %s: sent %ld, got %ld, applied %ld; events out %u acked %u, in %u, "
                             "datagrams %ld, old race %ld; takedowns judged %ld, left to the owner %ld, verdicts applied %ld "
                             "refused %ld, road rage counted %ld, partner %ld", s_role == 1 ? "host" : "guest", s_sent, s_got, s_applied,
                             s_out_next - 1u, s_out_acked, s_in_next - 1u, s_ev_sent, s_ev_old, s_td_judged, s_td_skipped,
                             s_td_agreed, s_td_refused, s_rr_counted, s_rr_partner);
            for (k = 0; k < 6 && o < (int)sizeof line - 20; k++) {
                uint32_t S = s_score[k], A = ok_va(S) ? MEM32(S + 0xC8u) : 0;
                if (ok_va(A) && (int8_t)MEM8(A + 0x19BCu) == k)
                    o += snprintf(line + o, sizeof line - (size_t)o, "%s %d:%u", o && strstr(line, "; takedowns of") ? "" : "; takedowns of",
                                  k, MEM32(S + 0x68u));
            }
            for (k = 0; k < s_npx && o < (int)sizeof line - 60; k++) {
                uint32_t veh = MEM32(s_px[k].pp + 0x6F4u), m = ok_va(veh) ? MEM32(veh + 0x204u) : 0;
                if (ok_va(m))
                    o += snprintf(line + o, sizeof line - (size_t)o, "; racer %d at %.0f %.0f %.0f%s%s", s_px[k].racer,
                                  (double)MEMF(m + 0x30u), (double)MEMF(m + 0x34u), (double)MEMF(m + 0x38u),
                                  MEM8(s_px[k].drv + 0x1AA0u) ? " near" : "", MEM8(veh + 0x210u) ? " crashed" : "");
            }
            xnet_hle_log("%s", line);
        }
    }
}

/* Rival accuracy (TAKEDAWN_COOP_RXSTATS=1, tests): how often each car's
 * record goes out and comes in, the title's human car beside our rivals,
 * logged every 5 s. Host: the title's own records (48-byte sends on the race
 * socket, one per peer per send) and ours (TKAI kind 0, one per rival).
 * Guest: every 0x100F10 call per P (the title's per-frame call for the human,
 * ours for each proxy): calls, new records (the P+0x938 flag), the frames
 * between new records (mean, max) and the record's age when applied. */
static int rx_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("TAKEDAWN_COOP_RXSTATS");
        on = e && *e && *e != '0';
    }
    return on;
}

static struct { uint32_t P, calls, fresh, last_f, gap_sum, gap_max, gaps; } s_rxs[8];
static unsigned long s_tx_title, s_tx_frames0;

void bo3_sync_rx_note(uint32_t P)
{
    int k;
    uint32_t f = MEM32(FRAME);
    if (!rx_on() || s_role == 0)
        return;
    for (k = 0; k < 8 && s_rxs[k].P && s_rxs[k].P != P; k++)
        ;
    if (k == 8)
        return;
    s_rxs[k].P = P;
    s_rxs[k].calls++;
    if (MEM8(P + P_REC) & 1u) {
        if (s_rxs[k].fresh) {
            uint32_t g = f - s_rxs[k].last_f;
            s_rxs[k].gap_sum += g;
            s_rxs[k].gaps++;
            if (g > s_rxs[k].gap_max)
                s_rxs[k].gap_max = g;
        }
        s_rxs[k].fresh++;
        s_rxs[k].last_f = f;
    }
}

void bo3_sync_tx_note(int len)
{
    if (rx_on() && s_role == 1 && len == 48)
        s_tx_title++;
}

static void rx_log(void)
{
    static uint32_t f0;
    static unsigned long sent0;
    char line[600];
    int o, k;
    uint32_t f = MEM32(FRAME);
    if (!rx_on() || s_role == 0)
        return;
    o = snprintf(line, sizeof line, "[RXSTATS] %s: %u frames;", s_role == 1 ? "host" : "guest", f - f0);
    if (s_role == 1)
        o += snprintf(line + o, sizeof line - (size_t)o, " title records out %lu, ours (datagrams, every rival) %ld",
                      s_tx_title - s_tx_frames0, s_sent - (long)sent0);
    for (k = 0; k < 8 && s_rxs[k].P && o < (int)sizeof line - 90; k++) {
        int r = -1, j;
        for (j = 0; j < s_npx; j++)
            if (s_px[j].pp == s_rxs[k].P)
                r = s_px[j].racer;
        o += snprintf(line + o, sizeof line - (size_t)o, " | P %08x%s%d: calls %u new %u gap %.1f max %u", s_rxs[k].P,
                      r >= 0 ? " rival " : " title racer ", r >= 0 ? r : (int)(int8_t)MEM8(MEM32(s_rxs[k].P + 0x6F0u) + 0x19BCu),
                      s_rxs[k].calls, s_rxs[k].fresh, s_rxs[k].gaps ? (double)s_rxs[k].gap_sum / s_rxs[k].gaps : 0.0,
                      s_rxs[k].gap_max);
        s_rxs[k].calls = s_rxs[k].fresh = s_rxs[k].gap_sum = s_rxs[k].gap_max = s_rxs[k].gaps = 0;
    }
    xnet_hle_log("%s", line);
    f0 = f;
    s_tx_frames0 = s_tx_title;
    sent0 = (unsigned long)s_sent;
}
