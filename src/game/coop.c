/*
 * coop.c - World Tour played co-op online by two players (coop.h).
 */
#include "coop.h"

#include <string.h>

/* ---- the pure rules (tests/coop) ---- */

int bo3_coop_eligible(int type)
{
    return type == COOP_RACE || type == COOP_ROADRAGE;
}

int bo3_coop_mode(int type)
{
    return type == COOP_RACE ? 0 : type == COOP_ROADRAGE ? 1 : -1;
}

int bo3_coop_bit(const uint8_t *b, int id)
{
    if (id < 0 || id >= COOP_MAX_EVENTS)
        return 0;
    return (b[id >> 3] >> (id & 7)) & 1;
}

void bo3_coop_bit_set(uint8_t *b, int id)
{
    if (id >= 0 && id < COOP_MAX_EVENTS)
        b[id >> 3] |= (uint8_t)(1u << (id & 7));
}

int bo3_coop_list(const uint8_t openA[], const uint8_t openB[], const coop_event_info table[],
                  int n, int out[], int cap)
{
    int i, k = 0;
    for (i = 0; i < n && k < cap; i++) {
        const coop_event_info *e = &table[i];
        if (bo3_coop_eligible(e->type) && bo3_coop_bit(openA, e->id) && bo3_coop_bit(openB, e->id))
            out[k++] = e->id;
    }
    return k;
}

const coop_event_info *bo3_coop_find(const coop_event_info table[], int n, int id)
{
    int i;
    for (i = 0; i < n; i++)
        if (table[i].id == id)
            return &table[i];
    return NULL;
}

void bo3_coop_limits_default(coop_limits *l)
{
    memset(l, 0, sizeof *l);
    l->place[0] = 3;
    l->place[1] = 2;
    l->place[2] = 1;
}

int bo3_coop_medal(int type, int place, int takedowns, const coop_limits *l)
{
    coop_limits def;
    int m;
    bo3_coop_limits_default(&def);
    if (!l)
        l = &def;
    if (type == COOP_RACE) {
        /* a table row without places has the defaults */
        if (!l->place[0] && !l->place[1] && !l->place[2])
            l = &def;
        if (place < 1)
            return COOP_NONE;
        for (m = COOP_GOLD; m >= COOP_BRONZE; m--)
            if (l->place[m - 1] && place <= l->place[m - 1])
                return m;
    } else if (type == COOP_ROADRAGE) {
        for (m = COOP_GOLD; m >= COOP_BRONZE; m--)
            if (l->takedowns[m - 1] && takedowns >= (int)l->takedowns[m - 1])
                return m;
    }
    return COOP_NONE;
}

static int clamp_medal(int m)
{
    return m < COOP_NONE ? COOP_NONE : m > COOP_GOLD ? COOP_GOLD : m;
}

int bo3_coop_team(int a, int b)
{
    return clamp_medal(a > b ? a : b);
}

int bo3_coop_apply(int old, int team)
{
    return bo3_coop_team(old, team);
}

/* ---- the messages ----
 *  0 VK_COOP   1 type   2..3 race id (little-endian)
 *  HELLO  4 version, 5..14 the open bitmap
 *  PICK   4 event, 5 laps, 6 mode, 8..15 track key (little-endian)
 *  MEDAL  4 event, 5 medal
 *  ACK    4 the type acked, 5 its index (RIVAL) or sequence (RESULT)
 *  RIVAL  4 index, 5 count, 6 colour, 8..15 car key
 *  RESULT 4 sequence, 5 the final bits, 6..11 the places of racers 0..5
 */

static int min_len(int type)
{
    switch (type) {
    case CM_HELLO: return 5 + COOP_BITMAP;
    case CM_PICK:  return 16;
    case CM_MEDAL: return 6;
    case CM_ACK:   return 6;
    case CM_RIVAL: return 16;
    case CM_RESULT: return 6 + COOP_RACERS;
    default:       return 0;
    }
}

void bo3_coop_pack(const coop_msg *m, uint8_t d[COOP_DATA])
{
    int i;
    memset(d, 0, COOP_DATA);
    d[0] = VK_COOP;
    d[1] = (uint8_t)m->type;
    d[2] = (uint8_t)m->race;
    d[3] = (uint8_t)(m->race >> 8);
    switch (m->type) {
    case CM_HELLO:
        d[4] = m->version;
        memcpy(d + 5, m->open, COOP_BITMAP);
        break;
    case CM_PICK:
        d[4] = m->event;
        d[5] = m->laps;
        d[6] = m->mode;
        for (i = 0; i < 8; i++)
            d[8 + i] = (uint8_t)(m->track_key >> (8 * i));
        break;
    case CM_MEDAL:
        d[4] = m->event;
        d[5] = m->medal;
        break;
    case CM_ACK:
        d[4] = m->acked;
        d[5] = m->index;
        break;
    case CM_RIVAL:
        d[4] = m->index;
        d[5] = m->count;
        d[6] = m->colour;
        for (i = 0; i < 8; i++)
            d[8 + i] = (uint8_t)(m->car_key >> (8 * i));
        break;
    case CM_RESULT:
        d[4] = m->seq;
        d[5] = m->final;
        memcpy(d + 6, m->place, COOP_RACERS);
        break;
    }
}

int bo3_coop_parse(const uint8_t *d, int len, coop_msg *m)
{
    coop_msg r;
    int i;
    if (!d || len < 2 || d[0] != VK_COOP)
        return 0;
    if (!min_len(d[1]) || len < min_len(d[1]))
        return 0;
    memset(&r, 0, sizeof r);
    r.type = d[1];
    r.race = (uint16_t)(d[2] | d[3] << 8);
    switch (r.type) {
    case CM_HELLO:
        r.version = d[4];
        if (!r.version)
            return 0;
        memcpy(r.open, d + 5, COOP_BITMAP);
        break;
    case CM_PICK:
        r.event = d[4];
        r.laps = d[5];
        r.mode = d[6];
        for (i = 0; i < 8; i++)
            r.track_key |= (uint64_t)d[8 + i] << (8 * i);
        if (!r.race || r.event >= COOP_MAX_EVENTS || r.mode > 1)
            return 0;
        break;
    case CM_MEDAL:
        r.event = d[4];
        r.medal = d[5];
        if (!r.race || r.event >= COOP_MAX_EVENTS || r.medal > COOP_GOLD)
            return 0;
        break;
    case CM_ACK:
        r.acked = d[4];
        r.index = d[5];
        if (r.acked != CM_HELLO && r.acked != CM_PICK && r.acked != CM_MEDAL && r.acked != CM_RIVAL &&
            r.acked != CM_RESULT)
            return 0;
        break;
    case CM_RIVAL:
        r.index = d[4];
        r.count = d[5];
        r.colour = d[6];
        for (i = 0; i < 8; i++)
            r.car_key |= (uint64_t)d[8 + i] << (8 * i);
        if (!r.race || r.index >= COOP_RIVALS || !r.count || r.count > COOP_RIVALS || r.index >= r.count)
            return 0;
        break;
    case CM_RESULT:
        r.seq = d[4];
        r.final = d[5];
        memcpy(r.place, d + 6, COOP_RACERS);
        if (!r.race || (r.final >> COOP_RACERS))
            return 0;
        for (i = 0; i < COOP_RACERS; i++)
            if (r.place[i] > COOP_RACERS || ((r.final >> i & 1) && !r.place[i]))
                return 0;
        break;
    }
    *m = r;
    return 1;
}

/* ---- the peer ---- */

static unsigned long long now_ms(const coop_peer *p)
{
    return p->clock ? p->clock(p->ctx) : 0;
}

static void put(coop_peer *p, const coop_msg *m)
{
    uint8_t d[COOP_DATA];
    bo3_coop_pack(m, d);
    if (p->send)
        p->send(p->ctx, d);
}

static void send_out(coop_peer *p)
{
    put(p, &p->out);
    p->out_ms = now_ms(p);
}

static void queue(coop_peer *p, const coop_msg *m)
{
    p->out = *m;
    p->out_live = 1;
    send_out(p);
}

static void ack_i(coop_peer *p, int type, uint16_t race, uint8_t index)
{
    coop_msg a;
    memset(&a, 0, sizeof a);
    a.type = CM_ACK;
    a.acked = (uint8_t)type;
    a.race = race;
    a.index = index;
    put(p, &a);
}

static void ack(coop_peer *p, int type, uint16_t race) { ack_i(p, type, race, 0); }

/* the next RIVAL of the host's, when the slot is free */
static void rival_next(coop_peer *p)
{
    coop_msg m;
    if (!p->host || p->out_live || p->riv_next >= p->nriv || !p->race)
        return;
    memset(&m, 0, sizeof m);
    m.type = CM_RIVAL;
    m.race = p->race;
    m.index = (uint8_t)p->riv_next;
    m.count = (uint8_t)p->nriv;
    m.colour = p->riv_colour[p->riv_next];
    m.car_key = p->riv_key[p->riv_next];
    queue(p, &m);
}

static void go_old(coop_peer *p)
{
    p->partner = CP_OLD;
    p->out_live = 0;
    p->ready = 0;
    p->phase = CS_IDLE;
}

static int check_ready(coop_peer *p)
{
    if (!p->ready && p->got_hello && p->hello_acked) {
        p->ready = 1;
        return CE_READY;
    }
    return CE_NONE;
}

static void new_race(coop_peer *p, const coop_msg *pick)
{
    p->nriv = p->riv_next = p->riv_got = 0;
    p->race = pick->race;
    p->pick = *pick;
    p->mine = COOP_NONE;
    p->theirs = -1;
    p->team = COOP_NONE;
    p->fallback = 0;
    p->res_live = 0;
    p->res_got = 0;
    p->res_final = 0;
    memset(p->res_place, 0, sizeof p->res_place);
    memset(&p->res, 0, sizeof p->res);
    p->phase = CS_PICKED;
}

void bo3_coop_begin(coop_peer *p, int host, const uint8_t open[COOP_BITMAP],
                    coop_clock_fn clock, coop_send_fn send, void *ctx)
{
    coop_msg h;
    memset(p, 0, sizeof *p);
    p->host = host ? 1 : 0;
    memcpy(p->open, open, COOP_BITMAP);
    p->clock = clock;
    p->send = send;
    p->ctx = ctx;
    p->theirs = -1;
    p->phase = CS_HELLO;
    p->begin_ms = now_ms(p);
    memset(&h, 0, sizeof h);
    h.type = CM_HELLO;
    h.version = COOP_VERSION;
    memcpy(h.open, p->open, COOP_BITMAP);
    queue(p, &h);
}

int bo3_coop_reopen(coop_peer *p, const uint8_t open[COOP_BITMAP])
{
    coop_msg h;
    if (p->partner != CP_COOP || p->phase != CS_DONE || p->out_live)
        return 0;
    if (!memcmp(p->open, open, COOP_BITMAP))
        return 0;
    memcpy(p->open, open, COOP_BITMAP);
    memset(&h, 0, sizeof h);
    h.type = CM_HELLO;
    h.version = COOP_VERSION;
    memcpy(h.open, p->open, COOP_BITMAP);
    queue(p, &h);
    return 1;
}

int bo3_coop_common(const coop_peer *p, const coop_event_info table[], int n, int out[], int cap)
{
    if (!p->ready || p->partner != CP_COOP)
        return 0;
    return bo3_coop_list(p->open, p->popen, table, n, out, cap);
}

int bo3_coop_pick(coop_peer *p, const coop_event_info *e)
{
    coop_msg m;
    if (!p->host || !p->ready || p->partner != CP_COOP)
        return 0;
    if (p->phase != CS_HELLO && p->phase != CS_DONE)
        return 0;
    if (!e || !bo3_coop_eligible(e->type) || !bo3_coop_bit(p->open, e->id) || !bo3_coop_bit(p->popen, e->id))
        return 0;
    memset(&m, 0, sizeof m);
    m.type = CM_PICK;
    m.race = (uint16_t)(p->race + 1);
    if (!m.race)
        m.race = 1;                     /* 0 is no race */
    m.event = e->id;
    m.laps = e->laps;
    m.mode = (uint8_t)bo3_coop_mode(e->type);
    m.track_key = e->track_key;
    new_race(p, &m);
    queue(p, &m);                       /* replaces an unacked MEDAL */
    return 1;
}

void bo3_coop_set_rivals(coop_peer *p, const uint64_t *keys, const uint8_t *colours, int n)
{
    int k;
    if (n < 0)
        n = 0;
    if (n > COOP_RIVALS)
        n = COOP_RIVALS;
    p->nriv = n;
    p->riv_next = 0;
    for (k = 0; k < n; k++) {
        p->riv_key[k] = keys[k];
        p->riv_colour[k] = colours[k];
    }
    rival_next(p);
}

int bo3_coop_pick_ready(const coop_peer *p)
{
    if (p->phase != CS_PICKED)
        return 0;
    if (!p->host)
        return 1;
    if (p->out_live && (p->out.type == CM_PICK || p->out.type == CM_RIVAL))
        return 0;
    return p->riv_next >= p->nriv;      /* every rival acked */
}

int bo3_coop_race_start(coop_peer *p)
{
    if (!bo3_coop_pick_ready(p))
        return 0;
    p->phase = CS_RACING;
    return 1;
}

int bo3_coop_finish(coop_peer *p, int medal)
{
    coop_msg m;
    if (p->phase != CS_RACING)
        return CE_IGNORED;
    p->mine = clamp_medal(medal);
    memset(&m, 0, sizeof m);
    m.type = CM_MEDAL;
    m.race = p->race;
    m.event = p->pick.event;
    m.medal = (uint8_t)p->mine;
    queue(p, &m);
    p->medal_ms = now_ms(p);
    if (p->theirs >= 0) {               /* the partner finished first */
        p->team = bo3_coop_team(p->mine, p->theirs);
        p->phase = CS_DONE;
        return CE_DONE;
    }
    p->phase = CS_MEDAL_WAIT;
    return CE_NONE;
}

int bo3_coop_result(coop_peer *p, const uint8_t place[COOP_RACERS], uint8_t final)
{
    coop_msg m;
    if (!p->host || p->partner != CP_COOP || !p->race || p->phase < CS_RACING)
        return 0;
    if (p->res.race == p->race && p->res.final == final && !memcmp(p->res.place, place, COOP_RACERS))
        return 0;                       /* nothing new */
    memset(&m, 0, sizeof m);
    m.type = CM_RESULT;
    m.race = p->race;
    m.seq = (uint8_t)(p->res.race == p->race ? p->res.seq + 1 : 1);
    m.final = final;
    memcpy(m.place, place, COOP_RACERS);
    p->res = m;
    p->res_live = 1;
    put(p, &m);
    p->res_ms = now_ms(p);
    return 1;
}

/* how race id r stands to ours: <0 older, 0 ours, >0 newer */
static int race_cmp(const coop_peer *p, uint16_t r)
{
    return (int)(int16_t)(uint16_t)(r - p->race);
}

static int on_medal(coop_peer *p, const coop_msg *m)
{
    int c, team;
    if (!p->race)
        return CE_IGNORED;
    c = race_cmp(p, m->race);
    if (c < 0)
        return CE_STALE;
    if (c > 0 || m->event != p->pick.event)
        return CE_IGNORED;
    ack(p, CM_MEDAL, m->race);
    if (p->theirs >= 0)
        return CE_NONE;                 /* a resend: our ACK was lost */
    p->theirs = m->medal;
    switch (p->phase) {
    case CS_MEDAL_WAIT:
        p->team = bo3_coop_team(p->mine, p->theirs);
        p->phase = CS_DONE;
        return CE_DONE;
    case CS_DONE:                       /* after the fallback */
        team = bo3_coop_team(p->team, p->theirs);
        if (team > p->team) {
            p->team = team;
            return CE_LATE;
        }
        return CE_NONE;
    default:                            /* still racing: kept for the finish */
        return CE_NONE;
    }
}

int bo3_coop_recv(coop_peer *p, const uint8_t *d, int len)
{
    coop_msg m;
    int c;
    if (!bo3_coop_parse(d, len, &m))
        return CE_BAD;
    if (p->partner == CP_OLD || p->phase == CS_IDLE)
        return CE_IGNORED;
    switch (m.type) {
    case CM_HELLO:
        if (m.version != COOP_VERSION) {
            go_old(p);
            return CE_OLD;
        }
        ack(p, CM_HELLO, 0);
        memcpy(p->popen, m.open, COOP_BITMAP);
        p->got_hello = 1;
        p->partner = CP_COOP;
        return check_ready(p);
    case CM_ACK:
        if (m.acked == CM_RESULT) {
            if (!p->res_live || m.race != p->res.race || m.index != p->res.seq)
                return CE_IGNORED;      /* an older RESULT's */
            p->res_live = 0;
            return CE_NONE;
        }
        if (!p->out_live || m.acked != p->out.type)
            return CE_IGNORED;
        if (m.acked != CM_HELLO && m.race != p->out.race)
            return race_cmp(p, m.race) < 0 ? CE_STALE : CE_IGNORED;
        if (m.acked == CM_RIVAL && m.index != p->out.index)
            return CE_IGNORED;          /* an older RIVAL's */
        p->out_live = 0;
        if (m.acked == CM_HELLO) {
            p->hello_acked = 1;
            return check_ready(p);
        }
        if (m.acked == CM_RIVAL)
            p->riv_next = m.index + 1;
        rival_next(p);
        return CE_NONE;
    case CM_PICK:
        if (p->host || !p->got_hello)
            return CE_IGNORED;
        c = p->race ? race_cmp(p, m.race) : 1;
        if (c < 0)
            return CE_STALE;
        ack(p, CM_PICK, m.race);
        if (c == 0)
            return CE_NONE;             /* a resend: our ACK was lost */
        /* the host has our HELLO, or it would not pick */
        if (p->out_live && p->out.type == CM_HELLO)
            p->out_live = 0;
        p->hello_acked = 1;
        check_ready(p);
        if (p->out_live && p->out.type == CM_MEDAL)
            p->out_live = 0;            /* the last race is over for the host */
        new_race(p, &m);
        return CE_PICKED;
    case CM_MEDAL:
        return on_medal(p, &m);
    case CM_RIVAL:
        if (p->host || !p->race)
            return CE_IGNORED;
        c = race_cmp(p, m.race);
        if (c < 0)
            return CE_STALE;
        if (c > 0)
            return CE_IGNORED;          /* before its PICK: the host sends it again */
        ack_i(p, CM_RIVAL, m.race, m.index);
        p->nriv = m.count;
        p->riv_key[m.index] = m.car_key;
        p->riv_colour[m.index] = m.colour;
        p->riv_got |= 1 << m.index;
        return CE_NONE;
    case CM_RESULT:
        if (p->host || !p->race)
            return CE_IGNORED;
        c = race_cmp(p, m.race);
        if (c < 0)
            return CE_STALE;
        if (c > 0 || p->phase < CS_RACING)
            return CE_IGNORED;          /* not racing it yet: the host sends it again */
        ack_i(p, CM_RESULT, m.race, m.seq);
        if (p->res_got && (int8_t)(uint8_t)(m.seq - p->res.seq) <= 0)
            return CE_NONE;             /* a resend, or an older one */
        p->res = m;
        p->res_got = 1;
        /* a final place stays as it was */
        for (c = 0; c < COOP_RACERS; c++)
            if (!(p->res_final >> c & 1))
                p->res_place[c] = m.place[c];
        p->res_final |= m.final;
        return CE_RESULT;
    }
    return CE_BAD;
}

int bo3_coop_tick(coop_peer *p)
{
    unsigned long long now = now_ms(p);
    if (p->partner == CP_OLD || p->phase == CS_IDLE)
        return CE_NONE;
    if (p->phase == CS_HELLO && !p->got_hello && now - p->begin_ms >= COOP_HELLO_MS) {
        go_old(p);
        return CE_OLD;
    }
    if (p->out_live && now - p->out_ms >= COOP_RESEND_MS)
        send_out(p);
    if (p->res_live && now - p->res_ms >= COOP_RESEND_MS) {
        put(p, &p->res);
        p->res_ms = now;
    }
    if (p->phase == CS_MEDAL_WAIT && now - p->medal_ms >= COOP_MEDAL_MS) {
        p->team = p->mine;
        p->fallback = 1;
        p->phase = CS_DONE;
        return CE_DONE;
    }
    return CE_NONE;
}

/* ---- the race's one result ---- */

void bo3_board_begin(coop_board *b, int n, const uint8_t owner[])
{
    int r;
    memset(b, 0, sizeof *b);
    b->n = n < 0 ? 0 : n > COOP_RACERS ? COOP_RACERS : n;
    for (r = 0; r < b->n; r++)
        b->owner[r] = owner[r] < COOP_OWNERS ? owner[r] : 0;
}

void bo3_board_finish(coop_board *b, int r, float t, int normal)
{
    if (r < 0 || r >= b->n || b->fin[r])
        return;
    b->fin[r] = 1;
    b->normal[r] = normal ? 1 : 0;
    b->t[r] = t;
}

void bo3_board_mark(coop_board *b, int owner, float t)
{
    if (owner >= 0 && owner < COOP_OWNERS && t > b->mark[owner])
        b->mark[owner] = t;
}

void bo3_board_gone(coop_board *b, int owner)
{
    if (owner >= 0 && owner < COOP_OWNERS)
        b->gone[owner] = 1;
}

/* y finished ahead of x */
static int board_ahead(const coop_board *b, int y, int x)
{
    if (b->normal[y] != b->normal[x])
        return b->normal[y];
    if (b->t[y] != b->t[x])
        return b->t[y] < b->t[x];
    return y < x;
}

int bo3_board_settle(coop_board *b)
{
    int x, y, got = 0;
    for (x = 0; x < b->n; x++) {
        int place = 1, open = 0;
        if (!b->fin[x] || (b->final >> x & 1))
            continue;
        for (y = 0; y < b->n && !open; y++) {
            if (y == x)
                continue;
            if (b->fin[y]) {
                place += board_ahead(b, y, x);
                continue;
            }
            /* y may still finish: ahead of x only while its owner's clock
             * has not passed x's time (a racer that did not finish the normal
             * way is behind every racer still running) */
            if (!b->gone[b->owner[y]] && (!b->normal[x] || b->mark[b->owner[y]] <= b->t[x]))
                open = 1;
        }
        if (open)
            continue;
        b->place[x] = (uint8_t)place;
        b->final |= (uint8_t)(1u << x);
        got |= 1 << x;
    }
    return got;
}

#ifndef COOP_PURE_ONLY

/* ---- the glue ---- */

#include "xnet_hle.h"

void bo3_coop_xnet_send(void *ctx, const uint8_t d[COOP_DATA])
{
    if (ctx)
        xnet_hle_vote_send(*(const uint32_t *)ctx, d);
}

#endif /* COOP_PURE_ONLY */
