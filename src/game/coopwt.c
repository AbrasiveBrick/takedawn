/*
 * coopwt.c - World Tour co-op in the running game (coopwt.h).
 */
#include "coopwt.h"
#include "coop.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>

#include "platform/recomp_patch.h"
#include "recomp_types.h"
#include "region.h"
#include "xnet_hle.h"

extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
extern ptrdiff_t g_xbox_mem_offset;

extern void BO3_SUB(sub_0001BE60, sub_0001BF80, sub_0001BF70)(void);   /* CB3Profile::Evaluate (eax the profile) */

#define CW_M8(va)  (*(uint8_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(va)))
#define CW_M16(va) (*(uint16_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(va)))
#define CW_M32(va) (*(uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(va)))

#define CW_PROFILE_PTR BO3_VA(0x0044CFBCu, 0x0044D2DCu, 0x0044D37Cu)
#define CW_OPEN        BO3_VA(0x0044D01Fu, 0x0044D33Fu, 0x0044D3DFu)   /* 0x49 bytes: a race event is open */
#define CW_CAR1        BO3_VA(0x0073A1D0u, 0x0073A4E0u, 0x0073A580u)   /* player 1's car */
#define CW_RACE_EVENTS 0x49
#define CW_P_PENDING   0x380u       /* the profile's pending medal: event */
#define CW_P_PMEDAL    0x384u       /*   the medal */
#define CW_P_PKIND     0x385u       /*   1 the race table, 0 the crash table */
#define CW_P_MEDALS    0x386u       /* the race table's medals, -1 never played */
#define CW_CAR_PHASE   0x134Cu      /* 1 before the GO, 2 in play, 3 finished */
#define CW_CAR_PLACE   0x10D0u      /* int16, 1 = first */
#define CW_CAR_TAKEDOWNS 0x113Cu    /* the takedowns the HUD shows (its takedown handler, PAL sub_000261C0) */
#define CW_CAR_TIME    0x10DCu      /* float: the race time, s */
#define CW_RR_SECS     180          /* a career Road Rage's clock (3:00) */
#define CW_AI          4            /* rivals in a co-op race */

#define CW_LOG(...) do { char _m[300]; snprintf(_m, sizeof _m, __VA_ARGS__); \
    fprintf(stderr, "[COOP] %s\n", _m); xnet_hle_log("[COOP] %s", _m); } while (0)

static coop_event_info s_tab[COOP_MAX_EVENTS];
static int s_ntab = -1;
static int s_on, s_host, s_creating, s_create_event = -1;
static coop_peer s_peer;
static uint32_t s_partner;
static int s_started, s_finished;

static unsigned long long cw_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}
static unsigned long long cw_clock(void *ctx) { (void)ctx; return cw_ms(); }

/* ---- the event table: the disc's Data/PrgData.bin ----
 * 8 groups at 0x28 (offset, count, 0x18 bytes each); a group's records are
 * 0x40 bytes with the event at +0x28: id, id2, type, stage list (file
 * offset), stage count. A stage is 0x20 bytes: the track key (lo, hi), a text
 * key, its number, the career mode. Type 1 is Race (mode 0), 7 Road Rage
 * (mode 3); a Road Rage's takedown targets are in Data/stagehed.bin: records
 * of 0x3E0 bytes, the stage's text key at +0x398, then three floats, gold,
 * silver and bronze, at +0x3A0 (as the title's end of a career Road Rage
 * reads them, PAL sub_00024510, from the current stage's record). */
#define BO3_GAME_DIR "Burnout 3 Takedown"

static FILE *cw_open_data(const char *name)
{
    char p[512];
    struct dirent *e;
    DIR *d;
    FILE *f;
    snprintf(p, sizeof p, BO3_GAME_DIR "/Data/%s", name);
    f = fopen(p, "rb");
    if (f || !(d = opendir(BO3_GAME_DIR "/Data")))
        return f;
    while (!f && (e = readdir(d)) != NULL)
        if (!strcasecmp(e->d_name, name)) {
            snprintf(p, sizeof p, BO3_GAME_DIR "/Data/%s", e->d_name);
            f = fopen(p, "rb");
        }
    closedir(d);
    return f;
}

static uint32_t rd32(const uint8_t *b, size_t n, size_t at)
{
    return at + 4 <= n ? (uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16 | (uint32_t)b[at + 3] << 24 : 0xFFFFFFFFu;
}

static void cw_table(void)
{
    uint8_t *b;
    size_t n;
    int g, j, races = 0, rr = 0;
    FILE *f;
    if (s_ntab >= 0)
        return;
    s_ntab = 0;
    if (!(f = cw_open_data("PrgData.bin"))) {
        CW_LOG("no Data/PrgData.bin: co-op has no events");
        return;
    }
    uint8_t *sh = NULL;
    size_t shn = 0;
    FILE *fs;
    b = malloc(65536);
    n = b ? fread(b, 1, 65536, f) : 0;
    fclose(f);
    if ((fs = cw_open_data("stagehed.bin")) != NULL) {
        sh = malloc(1u << 20);
        shn = sh ? fread(sh, 1, 1u << 20, fs) : 0;
        fclose(fs);
    }
    for (g = 0; b && g < 8; g++) {
        uint32_t off = rd32(b, n, 0x28u + 0x18u * (uint32_t)g), cnt = rd32(b, n, 0x2Cu + 0x18u * (uint32_t)g);
        if (off >= n || cnt > 64)
            continue;
        for (j = 0; j < (int)cnt; j++) {
            size_t r = off + 0x40u * (uint32_t)j + 0x28u;
            uint32_t id = rd32(b, n, r), type = rd32(b, n, r + 8), sp = rd32(b, n, r + 12), sc = rd32(b, n, r + 16);
            coop_event_info *e;
            if (id >= CW_RACE_EVENTS || sc != 1 || sp + 0x20u > n || s_ntab >= COOP_MAX_EVENTS)
                continue;
            if (type != 1 && type != 7)
                continue;
            if (rd32(b, n, sp + 0x14) != (type == 1 ? 0u : 3u))
                continue;
            e = &s_tab[s_ntab++];
            memset(e, 0, sizeof *e);
            e->id = (uint8_t)id;
            e->type = type == 1 ? COOP_RACE : COOP_ROADRAGE;
            e->track_key = (uint64_t)rd32(b, n, sp) | (uint64_t)rd32(b, n, sp + 4) << 32;
            bo3_coop_limits_default(&e->limits);
            if (type == 7) {
                /* the stage's record in stagehed.bin: its text key at +0x398 */
                uint8_t key[8];
                size_t k;
                memcpy(key, b + sp + 8, 8);
                for (k = 0x278u + 0x398u; sh && k + 0x14u <= shn; k += 0x3E0u)
                    if (!memcmp(sh + k, key, 8)) {
                        float t[3];
                        memcpy(t, sh + k + 8, 12);  /* gold, silver, bronze */
                        if (t[0] >= 1.0f && t[0] < 1000.0f && t[1] >= 1.0f && t[2] >= 1.0f) {
                            e->limits.takedowns[2] = (uint16_t)t[0];
                            e->limits.takedowns[1] = (uint16_t)t[1];
                            e->limits.takedowns[0] = (uint16_t)t[2];
                        }
                        break;
                    }
                if (!e->limits.takedowns[0]) {
                    CW_LOG("event %u (Road Rage): no takedown targets found, left out", id);
                    s_ntab--;
                    continue;
                }
                CW_LOG("event %u (Road Rage): takedowns for gold %u, silver %u, bronze %u", id,
                       e->limits.takedowns[2], e->limits.takedowns[1], e->limits.takedowns[0]);
            }
            type == 1 ? races++ : rr++;
        }
    }
    free(b);
    free(sh);
    CW_LOG("event table: %d races, %d road rages", races, rr);
}

/* Race events, and Road Rage events with their takedown targets */
static int cw_offered(const coop_event_info *e)
{
    return e->type == COOP_RACE || (e->type == COOP_ROADRAGE && e->limits.takedowns[0]);
}

static void cw_open_bits(uint8_t out[COOP_BITMAP])
{
    int i;
    memset(out, 0, COOP_BITMAP);
    for (i = 0; i < CW_RACE_EVENTS; i++)
        if (CW_M8(CW_OPEN + (uint32_t)i))
            bo3_coop_bit_set(out, i);
}

static int cw_stored(int ev)
{
    uint32_t prof = CW_M32(CW_PROFILE_PTR);
    if (prof < 0x10000u || prof >= 0x04000000u || ev < 0 || ev >= CW_RACE_EVENTS)
        return -2;
    return (int8_t)CW_M8(prof + CW_P_MEDALS + (uint32_t)ev);
}

/* the host's first event: an open Race without gold, else any open Race */
static const coop_event_info *cw_first(const uint8_t *a, const uint8_t *b)
{
    const coop_event_info *any = NULL;
    int i;
    for (i = 0; i < s_ntab; i++) {
        const coop_event_info *e = &s_tab[i];
        if (!cw_offered(e) || !bo3_coop_bit(a, e->id) || (b && !bo3_coop_bit(b, e->id)))
            continue;
        if (cw_stored(e->id) < COOP_GOLD)
            return e;
        if (!any)
            any = e;
    }
    return any;
}

/* ---- the medal into the career ----
 * As the title's own result code does (sub_0001E0E0): a better medal becomes
 * the profile's pending one, and the evaluation stores it (sub_0001BD00) and
 * opens what it opens. Never lower than stored. */
static void cw_write(int ev, int medal)
{
    uint32_t prof = CW_M32(CW_PROFILE_PTR);
    uint32_t a = g_eax, c = g_ecx, d = g_edx, sp = g_esp, bx = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, seh = g_seh_ebp;
    int had = cw_stored(ev), now;
    if (had == -2)
        return;
    {
        int i, open = 0;
        for (i = 0; i < CW_RACE_EVENTS; i++)
            open += CW_M8(CW_OPEN + (uint32_t)i) != 0;
        CW_LOG("event %d: %d events open before the medal", ev, open);
    }
    if (bo3_coop_apply(had, medal) == had) {
        CW_LOG("event %d: the team medal %d is not better than %d", ev, medal, had);
        return;
    }
    CW_M32(prof + CW_P_PENDING) = (uint32_t)ev;
    CW_M8(prof + CW_P_PMEDAL) = (uint8_t)medal;
    CW_M8(prof + CW_P_PKIND) = 1;
    PUSH32(g_esp, 0);
    g_eax = prof;
    BO3_SUB(sub_0001BE60, sub_0001BF80, sub_0001BF70)();
    g_eax = a; g_ecx = c; g_edx = d; g_esp = sp; g_ebx = bx; g_esi = si; g_edi = di; g_ebp = bp; g_seh_ebp = seh;
    now = cw_stored(ev);
    {
        int i, open = 0;
        for (i = 0; i < CW_RACE_EVENTS; i++)
            open += CW_M8(CW_OPEN + (uint32_t)i) != 0;
        CW_LOG("event %d: medal %d -> %d (team %d), %d events open now", ev, had, now, medal, open);
    }
}

/* ---- the game ---- */

static void cw_begin(int host)
{
    uint8_t open[COOP_BITMAP];
    cw_table();
    cw_open_bits(open);
    s_on = 1;
    s_host = host;
    s_started = s_finished = 0;
    bo3_coop_begin(&s_peer, host, open, cw_clock, bo3_coop_xnet_send, &s_partner);
}

void bo3_coopwt_host_create(void)
{
    uint8_t open[COOP_BITMAP];
    const coop_event_info *e;
    cw_table();
    cw_open_bits(open);
    e = cw_first(open, NULL);
    s_on = 0;
    s_host = 1;
    s_partner = 0;
    s_creating = 1;
    s_create_event = e ? e->id : -1;
    memset(&s_peer, 0, sizeof s_peer);
    CW_LOG("WORLD TOUR CO-OP: a private game for two, on event %d", s_create_event);
}

int bo3_coopwt_on(void) { return s_on || s_creating; }

int bo3_coopwt_request(uint32_t *mode, uint32_t *lo, uint32_t *hi)
{
    const coop_event_info *e = bo3_coop_find(s_tab, s_ntab > 0 ? s_ntab : 0, s_create_event);
    if (!s_creating)
        return 0;
    s_creating = 0;
    if (!e)
        return 0;
    *mode = 0;                          /* the online race; a Road Rage's career rules are ours (cw_rr_tick) */
    *lo = (uint32_t)e->track_key;
    *hi = (uint32_t)(e->track_key >> 32);
    /* the HELLO waits for the partner (its 5 s clock with it) */
    s_on = 1;
    s_host = 1;
    s_partner = 0;
    memset(&s_peer, 0, sizeof s_peer);
    return 1;
}

int bo3_coopwt_tag(void) { return s_on && s_host; }

void bo3_coopwt_packet(uint32_t from, const uint8_t *d, int len)
{
    coop_msg m;
    int ev;
    if (!BO3_COOPWT_AVAILABLE || !bo3_coop_parse(d, len, &m))
        return;                         /* not on this disc: the host sees no HELLO, a plain race */
    if (s_on && s_host && s_peer.phase == CS_IDLE)
        return;                         /* the host has not begun: its HELLO first */
    if (!s_on) {
        if (m.type != CM_HELLO)
            return;
        s_partner = from;
        cw_begin(0);
        CW_LOG("a HELLO from the host: this is a co-op game");
    }
    if (!s_partner)
        s_partner = from;
    if (from != s_partner)
        return;
    ev = bo3_coop_recv(&s_peer, d, len);
    switch (ev) {
    case CE_READY: CW_LOG("both HELLOs through"); break;
    case CE_OLD: CW_LOG("the partner is an older Takedawn: no co-op, a plain race"); break;
    case CE_PICKED: CW_LOG("the host picked event %u (race %u)", s_peer.pick.event, s_peer.race); break;
    case CE_DONE:
    case CE_LATE:
        CW_LOG("medals: mine %d, the partner's %d, team %d", s_peer.mine, s_peer.theirs, s_peer.team);
        cw_write(s_peer.pick.event, s_peer.team);
        break;
    default: break;
    }
}

extern int bo3_vote_track_of(uint32_t lo, uint32_t hi);
#define CW_ROWS 3                   /* the vote's rows (VOTE_TRACKS) */

/* the candidates: Race events open on both careers, those without gold
 * first, one per track (the vote's rows are tracks), at most CW_ROWS */
static int cw_candidates(const coop_event_info *out[], uint8_t tracks[], int cap)
{
    int pass, i, k, n = 0;
    for (pass = 0; pass < 2 && n < cap; pass++)
        for (i = 0; i < s_ntab && n < cap; i++) {
            const coop_event_info *e = &s_tab[i];
            int t, gold, dup = 0;
            if (!cw_offered(e) || !bo3_coop_bit(s_peer.open, e->id) || !bo3_coop_bit(s_peer.popen, e->id))
                continue;
            gold = cw_stored(e->id) >= COOP_GOLD;
            if (gold != pass)
                continue;
            if ((t = bo3_vote_track_of((uint32_t)e->track_key, (uint32_t)(e->track_key >> 32))) < 0)
                continue;
            for (k = 0; k < n; k++)
                dup |= tracks[k] == (uint8_t)t;
            if (dup)
                continue;
            out[n] = e;
            tracks[n++] = (uint8_t)t;
        }
    return n;
}

int bo3_coopwt_host_frame(uint32_t scr, int players, int idle)
{
    uint32_t ids[8];
    (void)scr;
    (void)idle;
    if (!s_on || !s_host)
        return -1;
    if (s_peer.phase == CS_IDLE) {
        if (xnet_hle_vote_members(ids, 8) < 1 || players < 2)
            return 0;
        s_partner = ids[0];
        cw_begin(1);
        CW_LOG("host: the partner is here: HELLO");
    }
    if (s_peer.partner == CP_OLD)
        return -1;                      /* an older partner: the plain game and its vote */
    if (players < 2 || !s_peer.ready || s_peer.partner != CP_COOP)
        return 0;
    return 1;
}

int bo3_coopwt_pool(uint8_t *tracks, int cap)
{
    const coop_event_info *e[CW_ROWS];
    int n = cw_candidates(e, tracks, cap < CW_ROWS ? cap : CW_ROWS), k;
    for (k = 0; k < n; k++)
        CW_LOG("host: on offer, event %u (track %u%s)", e[k]->id, tracks[k], cw_stored(e[k]->id) >= COOP_GOLD ? ", gold already" : "");
    if (!n)
        CW_LOG("no Race or Road Rage event is open on both careers");
    return n;
}

#define CW_RACE_MODE BO3_VA(0x00463B00u, 0x00463E20u, 0x00463EC0u)   /* the race's mode (quickplay.c QP_RACE_MODE) */
#define CW_SC_BLOCK  0x12E0u        /* the lobby screen's request block (vote.c SC_BLOCK) */

void bo3_coopwt_voted(uint32_t scr, int track)
{
    const coop_event_info *e[CW_ROWS];
    uint8_t t[CW_ROWS];
    int n = cw_candidates(e, t, CW_ROWS), k;
    for (k = 0; k < n; k++)
        if (t[k] == (uint8_t)track) {
            uint32_t mode = 0;          /* the online race: Road Rage's rules are ours (cw_rr_tick) */
            if (bo3_coop_pick(&s_peer, e[k]))
                CW_LOG("host: event %u picked (race %u), track %d, %s", e[k]->id, s_peer.race, track,
                       e[k]->type == COOP_ROADRAGE ? "Road Rage" : "Race");
            /* the event's online mode with its track, by the same update
             * (the request block's +0x14 and the race's mode) */
            if (scr && CW_M32(scr + CW_SC_BLOCK + 0x14u) != mode) {
                CW_LOG("host: the game's mode %u -> %u", CW_M32(scr + CW_SC_BLOCK + 0x14u), mode);
                CW_M32(scr + CW_SC_BLOCK + 0x14u) = mode;
                CW_M32(CW_RACE_MODE) = mode;
            }
            return;
        }
    CW_LOG("host: track %d is no candidate's: no pick", track);
}

int bo3_coopwt_holds_start(void)
{
    return s_on && s_host && s_peer.partner == CP_COOP && !(s_peer.phase == CS_PICKED && bo3_coop_pick_ready(&s_peer));
}

/* A co-op Road Rage is the online race with the career's Road Rage rules on
 * top (the career's own mode object cannot run online: the online race's
 * mode object is what keeps the copies linked). The clock runs from the GO;
 * the takedowns are the title's own count; the line over the game says both
 * and what the medals take; when the clock is out the player's race ends
 * (the car's event phase 3, as the title's own finish sets it). */
static void cw_rr_tick(void)
{
    static int secs_cfg = -1, shown = -1;
    const coop_event_info *e = bo3_coop_find(s_tab, s_ntab > 0 ? s_ntab : 0, s_peer.pick.event);
    float t = *(float *)((uintptr_t)g_xbox_mem_offset + CW_CAR1 + CW_CAR_TIME);
    int td, left;
    char line[160];
    if (!e || e->type != COOP_ROADRAGE)
        return;
    if (secs_cfg < 0) {
        const char *v = getenv("TAKEDAWN_COOP_RR_SECS");    /* a test's shorter clock */
        secs_cfg = v && atoi(v) > 0 ? atoi(v) : CW_RR_SECS;
    }
    if (!(t >= 0.0f && t < 100000.0f))
        return;
    td = (int)CW_M32(CW_CAR1 + CW_CAR_TAKEDOWNS);
    left = secs_cfg - (int)t;
    if (left < 0)
        left = 0;
    if (left != shown) {
        shown = left;
        snprintf(line, sizeof line, "ROAD RAGE  %d:%02d   TAKEDOWNS %d   (GOLD %u  SILVER %u  BRONZE %u)", left / 60,
                 left % 60, td, e->limits.takedowns[2], e->limits.takedowns[1], e->limits.takedowns[0]);
        xnet_hle_message(line);
    }
    if (left == 0) {
        CW_LOG("Road Rage: the clock is out (%.1f s), %d takedowns: the race ends", t, td);
        CW_M32(CW_CAR1 + CW_CAR_PHASE) = 3;
        shown = -1;
    }
}

void bo3_coopwt_flip(void)
{
    uint32_t phase;
    int ev;
    if (!s_on || !g_xbox_mem_offset)
        return;
    ev = bo3_coop_tick(&s_peer);
    if (ev == CE_OLD)
        CW_LOG("no HELLO from the partner: an older Takedawn, a plain race");
    else if (ev == CE_DONE) {
        CW_LOG("medals: mine %d, the partner's %s, team %d", s_peer.mine, s_peer.fallback ? "never came" : "in",
               s_peer.team);
        cw_write(s_peer.pick.event, s_peer.team);
    }
    if (s_peer.partner != CP_COOP)
        return;
    phase = CW_M32(CW_CAR1 + CW_CAR_PHASE);
    if (phase == 2 && !s_started && s_peer.phase == CS_PICKED) {
        if (bo3_coop_race_start(&s_peer)) {
            s_started = 1;
            s_finished = 0;
            CW_LOG("racing event %u (race %u)", s_peer.pick.event, s_peer.race);
        }
    }
    if (phase == 2 && s_started && !s_finished)
        cw_rr_tick();
    if (phase == 3 && s_started && !s_finished) {
        const coop_event_info *e = bo3_coop_find(s_tab, s_ntab > 0 ? s_ntab : 0, s_peer.pick.event);
        int place = (int16_t)CW_M16(CW_CAR1 + CW_CAR_PLACE), medal;
        int td = (int)CW_M32(CW_CAR1 + CW_CAR_TAKEDOWNS);
        s_finished = 1;
        s_started = 0;
        if (e && e->type == COOP_ROADRAGE) {
            medal = bo3_coop_medal(COOP_ROADRAGE, 0, td, &e->limits);
            CW_LOG("finished: %d takedowns (gold %u, silver %u, bronze %u): medal %d", td, e->limits.takedowns[2],
                   e->limits.takedowns[1], e->limits.takedowns[0], medal);
        } else {
            medal = bo3_coop_medal(COOP_RACE, place, 0, NULL);
            CW_LOG("finished %d: medal %d", place, medal);
        }
        if (bo3_coop_finish(&s_peer, medal) == CE_DONE) {
            CW_LOG("medals: mine %d, the partner's %d, team %d", s_peer.mine, s_peer.theirs, s_peer.team);
            cw_write(s_peer.pick.event, s_peer.team);
        }
    }
}

int bo3_coopwt_ai(void)
{
    const coop_event_info *e;
    if (!s_on || s_peer.partner != CP_COOP)
        return 0;
    e = bo3_coop_find(s_tab, s_ntab > 0 ? s_ntab : 0, s_peer.pick.event);
    return e && e->type == COOP_ROADRAGE ? 3 : CW_AI;     /* a career Road Rage has 3 rivals */
}

void bo3_coopwt_end(const char *why)
{
    if (!s_on && !s_creating)
        return;
    CW_LOG("co-op ends: %s", why);
    s_on = s_creating = 0;
    s_partner = 0;
    memset(&s_peer, 0, sizeof s_peer);
}
