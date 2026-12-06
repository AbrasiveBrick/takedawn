/*
 * coopsync.c - World Tour co-op, plan phase 2: the host's rivals on both
 * copies (synced rivals). PAL. During development behind TAKEDAWN_COOP_SYNC=1
 * (the plan's switch); a co-op race on the career base only.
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
static struct { uint32_t drv, pp; int racer, named; } s_px[MAXR];
static int s_npx;
/* the guest's newest record of each racer (from the network thread maybe) */
static volatile uint32_t s_rx_seq[6], s_rx_done[6];
static uint8_t s_rx[6][REC_LEN];
static volatile long s_sent, s_got, s_applied;
static uint32_t s_crash_log[6];
/* phase 3: the guest's takedown / slam / contact events about the host's
 * rivals (the title's per-racer bits on its host peer, which its own record
 * never carries: 0x104600 encodes only the receiver's own racer), carried to
 * the host and applied there by the title's own 0x102B70 */
#define EV_MAX 16
static struct { uint32_t id; uint8_t racer, type, didit; int sends; } s_ev[EV_MAX];
static uint32_t s_ev_id;
static volatile uint32_t s_ev_in_id[64];
static volatile uint8_t s_ev_in[64][3];
static volatile uint32_t s_ev_in_n;
static uint32_t s_ev_done[64];
static int s_ev_ndone;
static volatile long s_ev_sent, s_ev_applied;
extern void sub_00102B70(void);
extern int bo3_res_take(const void *buf, int len);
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

int bo3_sync_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("TAKEDAWN_COOP_SYNC");
        s_on = SYNC_BUILT && e && *e && *e != '0';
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
    if (host) {
        s_role = 1;
        s_named_host = 0;
        xnet_hle_log("[SYNC] host: %d rivals of ours, records to the guest", rivals);
        return;
    }
    s_role = 2;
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
        /* events (version 2, kind 3): id 4, racer, type, did-it each */
        n = b[5];
        for (k = 0; k < n && 16 + (k + 1) * 8 <= len; k++) {
            const uint8_t *e = b + 16 + k * 8;
            uint32_t id, slot = s_ev_in_n % 64u;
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
        if (!seq || seq == s_rx_done[r])
            continue;
        s_rx_done[r] = seq;
        memcpy((void *)XBOX_PTR(pp + P_REC), s_rx[r], REC_LEN);
        MEM8(pp + P_REC) |= 1u;
        call_regs(sub_00100F10, stamp, pp, 0, NULL, 0);
        s_applied++;
    }
}

/* the guest: the title's bits about racers 2..5 on its host peer, taken
 * (and cleared) into events; each goes in the next 5 event datagrams */
static void guest_events(void)
{
    static const uint8_t type_of[5] = { 0, 1, 2, 3, 4 };    /* bit k: type k (README "SR5") */
    uint8_t d[16 + EV_MAX * 8];
    int i, b, k, n = 0;
    for (i = 2; i < 6; i++) {
        for (b = 0; b < 2; b++) {
            uint32_t at = s_host_p + (b ? 0x4D8Du : 0x4D93u) + (uint32_t)i;   /* 0x4D93 I did it to i; 0x4D8D i did it to me */
            uint8_t v = MEM8(at);
            int t;
            if (!v)
                continue;
            MEM8(at) = 0;
            for (t = 0; t < 5; t++)
                if (v & (1u << t)) {
                    for (k = 0; k < EV_MAX && s_ev[k].sends > 0; k++)
                        ;
                    if (k == EV_MAX)
                        continue;
                    s_ev[k].id = ++s_ev_id;
                    s_ev[k].racer = (uint8_t)i;
                    s_ev[k].type = type_of[t];
                    s_ev[k].didit = (uint8_t)(b ? 0 : 1);
                    s_ev[k].sends = 5;
                    xnet_hle_log("[SYNC] guest: event %u: type %u, racer %d, %s", s_ev[k].id, s_ev[k].type, i,
                                 b ? "it did it to me" : "I did it to it");
                }
        }
    }
    memset(d, 0, sizeof d);
    memcpy(d, "TKAI", 4);
    d[4] = 2;
    d[6] = 3;
    for (k = 0; k < EV_MAX; k++)
        if (s_ev[k].sends > 0) {
            uint8_t *e = d + 16 + n * 8;
            memcpy(e, &s_ev[k].id, 4);
            e[4] = s_ev[k].racer;
            e[5] = s_ev[k].type;
            e[6] = s_ev[k].didit;
            s_ev[k].sends--;
            n++;
        }
    d[5] = (uint8_t)n;
    if (n && bo3_link_send(d, 16 + n * 8))
        s_ev_sent++;
}

/* the host: each new event through the title's 0x102B70(P = the guest, the
 * decoded state): +0x2C type, +0x28 racer, +0x24 the guest did it; the
 * event bytes +0x17..+0x1A none; +0xC keeps P + 0x4D9D */
static void host_events(void)
{
    static uint32_t seen_n;
    uint32_t P = other_player();
    while (seen_n != s_ev_in_n) {
        uint32_t slot = seen_n % 64u, id = s_ev_in_id[slot], st, args[2];
        int k, dup = 0;
        uint8_t racer = s_ev_in[slot][0], type = s_ev_in[slot][1], didit = s_ev_in[slot][2];
        seen_n++;
        for (k = 0; k < s_ev_ndone; k++)
            dup |= s_ev_done[k] == id;
        if (dup || !P || racer < 2 || racer > 5 || type > 4)
            continue;
        s_ev_done[s_ev_ndone % 64] = id;
        if (s_ev_ndone < 64)
            s_ev_ndone++;
        if (!s_scratch && !(s_scratch = title_alloc(0x100u)))
            return;
        st = s_scratch + 0xC0u;
        memset((void *)XBOX_PTR(st), 0, 0x40u);
        MEM8(st + 0x0Cu) = MEM8(P + 0x4D9Du);
        MEM8(st + 0x24u) = didit;
        MEM32(st + 0x28u) = racer;
        MEM32(st + 0x2Cu) = type;
        args[0] = P;
        args[1] = st;
        call_regs(sub_00102B70, 0, 0, 0, args, 2);
        s_ev_applied++;
        xnet_hle_log("[SYNC] host: event %u applied: type %u, racer %u, %s", id, type, racer,
                     didit ? "the guest did it to it" : "it did it to the guest");
    }
}

void bo3_sync_flip(void)
{
    static unsigned long long next, next_log;
    unsigned long long now;
    struct timespec ts;
    if (s_role == 0 || !g_xbox_mem_offset)
        return;
    if (s_role == 2 && s_npx) {
        guest_apply();
        guest_events();
    }
    if (s_role == 1)
        host_events();
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
    if (s_role == 1 && MEM32(P1_PHASE) >= 1u && MEM32(P1_PHASE) <= 3u && now >= next) {
        next = now + SEND_MS;
        host_send();
    }
    if (now >= next_log) {
        next_log = now + 5000;
        if (s_sent || s_got || s_applied) {
            int k;
            char line[300];
            int o = snprintf(line, sizeof line, "[SYNC] %s: sent %ld, got %ld, applied %ld, events sent %ld applied %ld",
                             s_role == 1 ? "host" : "guest", s_sent, s_got, s_applied, s_ev_sent, s_ev_applied);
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
