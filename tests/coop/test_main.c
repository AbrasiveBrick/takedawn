/* Co-op World Tour's rules: coop.c without the game. */
#include <stdio.h>
#include <string.h>

#include "coop.h"

static int s_fail;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail++; } } while (0)

/* ---- a two-copy link with a shared clock ---- */

static unsigned long long s_now;

#define QMAX 256
typedef struct {
    uint8_t d[QMAX][COOP_DATA];
    int n;
    int drop;           /* drop everything sent while set */
    int drop_type;      /* drop only this CM_* (0 none) */
    int sent;           /* packets handed to send, dropped or not */
} wire;

static wire s_to_a, s_to_b;     /* what A receives, what B receives */

static unsigned long long clock_fn(void *ctx)
{
    (void)ctx;
    return s_now;
}

static void send_fn(void *ctx, const uint8_t d[COOP_DATA])
{
    wire *w = ctx;
    w->sent++;
    if (w->drop || (w->drop_type && d[1] == w->drop_type))
        return;
    if (w->n < QMAX)
        memcpy(w->d[w->n++], d, COOP_DATA);
}

/* deliver what is queued for p; the last result that was not CE_NONE */
static int deliver(coop_peer *p, wire *w)
{
    int i, r = CE_NONE, e;
    uint8_t d[QMAX][COOP_DATA];
    int n = w->n;
    memcpy(d, w->d, sizeof d);
    w->n = 0;
    for (i = 0; i < n; i++) {
        e = bo3_coop_recv(p, d[i], COOP_DATA);
        if (e != CE_NONE)
            r = e;
    }
    return r;
}

static void wires_reset(void)
{
    memset(&s_to_a, 0, sizeof s_to_a);
    memset(&s_to_b, 0, sizeof s_to_b);
}

/* ---- the event table ---- */

static const coop_event_info TABLE[] = {
    { 0, COOP_RACE,       3, 0x1111222233334444ull, { { 0, 0, 0 }, { 0, 0, 0 } } },
    { 1, COOP_CRASH,      0, 0,                     { { 0 }, { 0 } } },
    { 2, COOP_ROADRAGE,   0, 0x5555666677778888ull, { { 0 }, { 5, 10, 20 } } },
    { 3, COOP_BURNINGLAP, 1, 0,                     { { 0 }, { 0 } } },
    { 4, COOP_ELIMINATOR, 5, 0,                     { { 0 }, { 0 } } },
    { 5, COOP_FACEOFF,    3, 0,                     { { 0 }, { 0 } } },
    { 6, COOP_GRANDPRIX,  3, 0,                     { { 0 }, { 0 } } },
    { 7, COOP_PREVIEW,    3, 0,                     { { 0 }, { 0 } } },
    { 8, COOP_SPECIAL,    3, 0,                     { { 0 }, { 0 } } },
    { 9, COOP_UNKNOWN,    3, 0,                     { { 0 }, { 0 } } },
    { 79, COOP_RACE,      2, 0xAAAABBBBCCCCDDDDull, { { 3, 2, 1 }, { 0 } } },
    { 40, COOP_RACE,      4, 0x0102030405060708ull, { { 0 }, { 0 } } },
    { 41, COOP_ROADRAGE,  0, 0x0807060504030201ull, { { 0 }, { 8, 15, 25 } } },
};
#define NT ((int)(sizeof TABLE / sizeof TABLE[0]))

static void all_open(uint8_t *b)
{
    int i;
    memset(b, 0, COOP_BITMAP);
    for (i = 0; i < COOP_MAX_EVENTS; i++)
        bo3_coop_bit_set(b, i);
}

/* ---- the list ---- */

static void test_eligible(void)
{
    int t;
    CHECK(bo3_coop_eligible(COOP_RACE));
    CHECK(bo3_coop_eligible(COOP_ROADRAGE));
    for (t = COOP_CRASH; t <= COOP_UNKNOWN; t++)
        CHECK(!bo3_coop_eligible(t));
    CHECK(!bo3_coop_eligible(-1) && !bo3_coop_eligible(99));
    CHECK(bo3_coop_mode(COOP_RACE) == 0 && bo3_coop_mode(COOP_ROADRAGE) == 1);
    CHECK(bo3_coop_mode(COOP_CRASH) == -1);
}

static void test_list(void)
{
    uint8_t a[COOP_BITMAP], b[COOP_BITMAP];
    int out[COOP_MAX_EVENTS], n, i;

    /* all open on both: only the eligible ones, in table order */
    all_open(a);
    all_open(b);
    n = bo3_coop_list(a, b, TABLE, NT, out, COOP_MAX_EVENTS);
    CHECK(n == 5);
    CHECK(out[0] == 0 && out[1] == 2 && out[2] == 79 && out[3] == 40 && out[4] == 41);

    /* the intersection */
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    bo3_coop_bit_set(a, 0);
    bo3_coop_bit_set(a, 2);
    bo3_coop_bit_set(a, 40);
    bo3_coop_bit_set(a, 1);         /* crash: open on both, never listed */
    bo3_coop_bit_set(b, 1);
    bo3_coop_bit_set(b, 2);
    bo3_coop_bit_set(b, 40);
    bo3_coop_bit_set(b, 41);
    bo3_coop_bit_set(b, 79);
    n = bo3_coop_list(a, b, TABLE, NT, out, COOP_MAX_EVENTS);
    CHECK(n == 2 && out[0] == 2 && out[1] == 40);
    /* the same both ways */
    n = bo3_coop_list(b, a, TABLE, NT, out, COOP_MAX_EVENTS);
    CHECK(n == 2 && out[0] == 2 && out[1] == 40);

    /* cap */
    all_open(a);
    all_open(b);
    n = bo3_coop_list(a, b, TABLE, NT, out, 2);
    CHECK(n == 2 && out[0] == 0 && out[1] == 2);
    CHECK(bo3_coop_list(a, b, TABLE, NT, out, 0) == 0);

    /* nothing in common */
    memset(b, 0, sizeof b);
    CHECK(bo3_coop_list(a, b, TABLE, NT, out, COOP_MAX_EVENTS) == 0);

    /* a full World Tour sized table: 80 rows, 73 races and road rages */
    {
        coop_event_info big[COOP_MAX_EVENTS];
        memset(big, 0, sizeof big);
        for (i = 0; i < COOP_MAX_EVENTS; i++) {
            big[i].id = (uint8_t)i;
            big[i].type = i < 73 ? (i & 1 ? COOP_ROADRAGE : COOP_RACE) : COOP_CRASH;
        }
        all_open(a);
        all_open(b);
        n = bo3_coop_list(a, b, big, COOP_MAX_EVENTS, out, COOP_MAX_EVENTS);
        CHECK(n == 73);
        for (i = 0; i < n; i++)
            CHECK(out[i] == i);
        /* the last bit counts */
        memset(a, 0, sizeof a);
        bo3_coop_bit_set(a, 72);
        bo3_coop_bit_set(a, 79);
        n = bo3_coop_list(a, b, big, COOP_MAX_EVENTS, out, COOP_MAX_EVENTS);
        CHECK(n == 1 && out[0] == 72);
    }

    /* out of range ids are never open */
    CHECK(!bo3_coop_bit(a, -1) && !bo3_coop_bit(a, COOP_MAX_EVENTS));
    CHECK(bo3_coop_find(TABLE, NT, 79) == &TABLE[10]);
    CHECK(bo3_coop_find(TABLE, NT, 50) == NULL);
}

/* ---- the medals ---- */

static void test_medals(void)
{
    coop_limits l;
    const coop_limits *rr = &TABLE[2].limits;       /* 5 / 10 / 20 */

    /* a race by place, the defaults 1/2/3 */
    CHECK(bo3_coop_medal(COOP_RACE, 1, 0, NULL) == COOP_GOLD);
    CHECK(bo3_coop_medal(COOP_RACE, 2, 0, NULL) == COOP_SILVER);
    CHECK(bo3_coop_medal(COOP_RACE, 3, 0, NULL) == COOP_BRONZE);
    CHECK(bo3_coop_medal(COOP_RACE, 4, 0, NULL) == COOP_NONE);
    CHECK(bo3_coop_medal(COOP_RACE, 6, 0, NULL) == COOP_NONE);
    CHECK(bo3_coop_medal(COOP_RACE, 0, 0, NULL) == COOP_NONE);     /* did not finish */
    CHECK(bo3_coop_medal(COOP_RACE, -1, 0, NULL) == COOP_NONE);
    /* takedowns do nothing for a race */
    CHECK(bo3_coop_medal(COOP_RACE, 4, 99, NULL) == COOP_NONE);
    /* a row with no places has the defaults */
    CHECK(bo3_coop_medal(COOP_RACE, 2, 0, &TABLE[0].limits) == COOP_SILVER);
    /* other places */
    bo3_coop_limits_default(&l);
    l.place[0] = 4;                 /* bronze down to 4th */
    l.place[1] = 1;                 /* silver needs 1st, gold too: gold wins */
    CHECK(bo3_coop_medal(COOP_RACE, 1, 0, &l) == COOP_GOLD);
    CHECK(bo3_coop_medal(COOP_RACE, 2, 0, &l) == COOP_BRONZE);
    CHECK(bo3_coop_medal(COOP_RACE, 4, 0, &l) == COOP_BRONZE);
    CHECK(bo3_coop_medal(COOP_RACE, 5, 0, &l) == COOP_NONE);

    /* road rage by takedowns, each boundary */
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 0, rr) == COOP_NONE);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 4, rr) == COOP_NONE);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 5, rr) == COOP_BRONZE);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 9, rr) == COOP_BRONZE);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 10, rr) == COOP_SILVER);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 19, rr) == COOP_SILVER);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 20, rr) == COOP_GOLD);
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 0, 200, rr) == COOP_GOLD);
    /* place does nothing for road rage */
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 1, 4, rr) == COOP_NONE);
    /* no limits known: no medal, never a free one */
    CHECK(bo3_coop_medal(COOP_ROADRAGE, 1, 50, NULL) == COOP_NONE);
    /* ineligible types: none */
    CHECK(bo3_coop_medal(COOP_CRASH, 1, 50, rr) == COOP_NONE);
    CHECK(bo3_coop_medal(COOP_GRANDPRIX, 1, 0, NULL) == COOP_NONE);
}

static void test_team(void)
{
    int a, b, old;
    for (a = COOP_NONE; a <= COOP_GOLD; a++)
        for (b = COOP_NONE; b <= COOP_GOLD; b++)
            CHECK(bo3_coop_team(a, b) == (a > b ? a : b));
    CHECK(bo3_coop_team(COOP_BRONZE, -1) == COOP_BRONZE);   /* no partner medal */
    for (old = COOP_NONE; old <= COOP_GOLD; old++)
        for (b = COOP_NONE; b <= COOP_GOLD; b++) {
            int r = bo3_coop_apply(old, b);
            CHECK(r >= old);
            CHECK(r == (old > b ? old : b));
        }
    CHECK(bo3_coop_apply(COOP_GOLD, COOP_NONE) == COOP_GOLD);
    CHECK(bo3_coop_apply(COOP_SILVER, COOP_BRONZE) == COOP_SILVER);
    CHECK(bo3_coop_apply(COOP_NONE, COOP_SILVER) == COOP_SILVER);
    CHECK(bo3_coop_apply(COOP_BRONZE, 9) == COOP_GOLD);     /* clamped */
}

/* ---- the messages ---- */

static void test_packets(void)
{
    coop_msg m, r;
    uint8_t d[COOP_DATA];
    int i, len;

    /* HELLO */
    memset(&m, 0, sizeof m);
    m.type = CM_HELLO;
    m.version = COOP_VERSION;
    for (i = 0; i < COOP_MAX_EVENTS; i += 3)
        bo3_coop_bit_set(m.open, i);
    bo3_coop_bit_set(m.open, 79);
    bo3_coop_pack(&m, d);
    CHECK(d[0] == VK_COOP && d[1] == CM_HELLO);
    CHECK(bo3_coop_parse(d, COOP_DATA, &r));
    CHECK(r.type == CM_HELLO && r.version == COOP_VERSION);
    CHECK(memcmp(r.open, m.open, COOP_BITMAP) == 0);
    CHECK(bo3_coop_bit(r.open, 79) && bo3_coop_bit(r.open, 0) && !bo3_coop_bit(r.open, 1));
    for (i = 5 + COOP_BITMAP; i < COOP_DATA; i++)
        CHECK(d[i] == 0);

    /* PICK */
    memset(&m, 0, sizeof m);
    m.type = CM_PICK;
    m.race = 0xBEEF;
    m.event = 41;
    m.laps = 4;
    m.mode = 1;
    m.track_key = 0xF1E2D3C4B5A69788ull;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &r));
    CHECK(r.type == CM_PICK && r.race == 0xBEEF && r.event == 41 && r.laps == 4 && r.mode == 1);
    CHECK(r.track_key == 0xF1E2D3C4B5A69788ull);

    /* MEDAL */
    memset(&m, 0, sizeof m);
    m.type = CM_MEDAL;
    m.race = 7;
    m.event = 79;
    m.medal = COOP_GOLD;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &r));
    CHECK(r.type == CM_MEDAL && r.race == 7 && r.event == 79 && r.medal == COOP_GOLD);

    /* ACK */
    memset(&m, 0, sizeof m);
    m.type = CM_ACK;
    m.race = 0x1234;
    m.acked = CM_PICK;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &r));
    CHECK(r.type == CM_ACK && r.race == 0x1234 && r.acked == CM_PICK);

    /* the vote's own kinds and junk are not ours */
    memset(d, 0, sizeof d);
    d[0] = 1;                       /* VK_STATE */
    d[1] = CM_HELLO;
    d[4] = 1;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
    d[0] = 2;                       /* VK_CHOICE */
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
    d[0] = VK_COOP;
    d[1] = 0;                       /* no such type */
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
    d[1] = 5;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
    d[1] = 0xFF;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
    CHECK(!bo3_coop_parse(NULL, COOP_DATA, &r));

    /* malformed fields */
    memset(&m, 0, sizeof m);
    m.type = CM_HELLO;
    m.version = 0;
    bo3_coop_pack(&m, d);
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* version 0 */

    memset(&m, 0, sizeof m);
    m.type = CM_PICK;
    m.race = 3;
    m.event = 2;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &r));
    d[6] = 2;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* mode 2 */
    d[6] = 0;
    d[4] = COOP_MAX_EVENTS;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* event 80 */
    d[4] = 2;
    d[2] = d[3] = 0;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* race 0 */

    memset(&m, 0, sizeof m);
    m.type = CM_MEDAL;
    m.race = 3;
    m.event = 2;
    m.medal = COOP_GOLD;
    bo3_coop_pack(&m, d);
    d[5] = 4;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* medal 4 */
    d[5] = COOP_GOLD;
    d[4] = 200;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));

    memset(&m, 0, sizeof m);
    m.type = CM_ACK;
    m.acked = CM_ACK;
    bo3_coop_pack(&m, d);
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));           /* an ACK of an ACK */
    d[4] = 0;
    CHECK(!bo3_coop_parse(d, COOP_DATA, &r));

    /* short packets: one byte short of each type fails, the full length parses */
    {
        static const int types[] = { CM_HELLO, CM_PICK, CM_MEDAL, CM_ACK, CM_RIVAL };
        static const int need[] = { 5 + COOP_BITMAP, 16, 6, 6, 16 };
        for (i = 0; i < 5; i++) {
            memset(&m, 0, sizeof m);
            m.type = types[i];
            m.version = COOP_VERSION;
            m.race = 9;
            m.event = 2;
            m.acked = CM_MEDAL;
            m.count = 1;                            /* (a RIVAL: one of one) */
            bo3_coop_pack(&m, d);
            for (len = 0; len < need[i]; len++)
                CHECK(!bo3_coop_parse(d, len, &r));
            CHECK(bo3_coop_parse(d, need[i], &r) && r.type == types[i]);
        }
    }

    /* a failed parse leaves the message alone */
    memset(&r, 0x5A, sizeof r);
    {
        coop_msg before = r;
        memset(d, 0, sizeof d);
        CHECK(!bo3_coop_parse(d, COOP_DATA, &r));
        CHECK(memcmp(&before, &r, sizeof r) == 0);
    }
}

/* ---- the peers ---- */

/* A is the host, B the guest; both HELLOs through */
static void pair(coop_peer *a, coop_peer *b)
{
    uint8_t open[COOP_BITMAP];
    int ra, rb;
    wires_reset();
    s_now = 1000;
    all_open(open);
    bo3_coop_begin(a, 1, open, clock_fn, send_fn, &s_to_b);
    bo3_coop_begin(b, 0, open, clock_fn, send_fn, &s_to_a);
    CHECK(a->phase == CS_HELLO && b->phase == CS_HELLO);
    rb = deliver(b, &s_to_b);       /* A's HELLO: B acks */
    ra = deliver(a, &s_to_a);       /* B's HELLO and ACK */
    CHECK(ra == CE_READY);
    rb = deliver(b, &s_to_b);       /* A's ACK */
    CHECK(rb == CE_READY);
    CHECK(a->ready && b->ready && a->partner == CP_COOP && b->partner == CP_COOP);
    CHECK(!a->out_live && !b->out_live);
}

/* pick TABLE[e], through to both racing */
static void race_to_start(coop_peer *a, coop_peer *b, int e)
{
    CHECK(bo3_coop_pick(a, &TABLE[e]));
    CHECK(a->phase == CS_PICKED && !bo3_coop_pick_ready(a));
    CHECK(!bo3_coop_race_start(a));                 /* not before the guest has it */
    CHECK(deliver(b, &s_to_b) == CE_PICKED);
    CHECK(b->phase == CS_PICKED && bo3_coop_pick_ready(b));
    CHECK(b->pick.event == TABLE[e].id && b->pick.track_key == TABLE[e].track_key);
    CHECK(b->pick.laps == TABLE[e].laps && b->pick.mode == bo3_coop_mode(TABLE[e].type));
    CHECK(b->race == a->race);
    deliver(a, &s_to_a);
    CHECK(bo3_coop_pick_ready(a));
    CHECK(bo3_coop_race_start(a) && bo3_coop_race_start(b));
    CHECK(a->phase == CS_RACING && b->phase == CS_RACING);
}

static void test_flow(void)
{
    coop_peer a, b;
    uint8_t open[COOP_BITMAP];
    int out[COOP_MAX_EVENTS], n;

    pair(&a, &b);
    n = bo3_coop_common(&a, TABLE, NT, out, COOP_MAX_EVENTS);
    CHECK(n == 5);
    CHECK(!bo3_coop_pick(&b, &TABLE[0]));           /* the guest never picks */
    CHECK(!bo3_coop_pick(&a, &TABLE[1]));           /* crash: not offered */
    CHECK(!bo3_coop_pick(&a, NULL));

    race_to_start(&a, &b, 0);
    CHECK(a.race == 1);
    CHECK(!bo3_coop_pick(&a, &TABLE[2]));           /* not mid-race */

    /* B finishes first with gold, A with bronze: both get gold */
    s_now += 60000;
    CHECK(bo3_coop_finish(&b, COOP_GOLD) == CE_NONE && b.phase == CS_MEDAL_WAIT);
    CHECK(deliver(&a, &s_to_a) == CE_NONE);         /* kept while A still races */
    CHECK(a.theirs == COOP_GOLD && a.phase == CS_RACING);
    s_now += 2000;
    CHECK(bo3_coop_finish(&a, COOP_BRONZE) == CE_DONE);
    CHECK(a.phase == CS_DONE && a.team == COOP_GOLD && !a.fallback);
    CHECK(deliver(&b, &s_to_b) == CE_DONE);         /* A's ACK and MEDAL */
    CHECK(b.phase == CS_DONE && b.team == COOP_GOLD && !b.fallback);
    deliver(&a, &s_to_a);
    CHECK(!a.out_live && !b.out_live);

    /* the next event from DONE: a road rage */
    race_to_start(&a, &b, 2);
    CHECK(a.race == 2 && b.pick.mode == 1);
    CHECK(bo3_coop_finish(&a, COOP_SILVER) == CE_NONE);
    CHECK(deliver(&b, &s_to_b) == CE_NONE);
    CHECK(bo3_coop_finish(&b, COOP_NONE) == CE_DONE && b.team == COOP_SILVER);
    CHECK(deliver(&a, &s_to_a) == CE_DONE && a.team == COOP_SILVER);

    /* a medal opened events: the HELLO again, the partner's view follows */
    {
        uint8_t more[COOP_BITMAP];
        memcpy(more, b.open, COOP_BITMAP);
        more[0] ^= 1;                               /* a changed bitmap */
        CHECK(!bo3_coop_reopen(&b, more));          /* b's MEDAL still waits for its ACK */
        deliver(&b, &s_to_b);
        CHECK(!b.out_live);
        CHECK(!bo3_coop_reopen(&b, b.open));        /* nothing new: nothing sent */
        CHECK(bo3_coop_reopen(&b, more) && b.out_live && b.out.type == CM_HELLO);
        CHECK(!bo3_coop_reopen(&b, more));          /* the HELLO still unacked */
        deliver(&a, &s_to_a);
        CHECK(!memcmp(a.popen, more, COOP_BITMAP));
        deliver(&b, &s_to_b);
        CHECK(!b.out_live && b.phase == CS_DONE);
        race_to_start(&a, &b, 2);                   /* and the races go on */
        CHECK(a.race == 3);
    }

    /* an event only one side has open is never picked */
    all_open(open);
    pair(&a, &b);
    memset(b.popen, 0, sizeof b.popen);             /* (as A saw it) */
    memset(a.popen, 0, sizeof a.popen);
    bo3_coop_bit_set(a.popen, 2);
    CHECK(!bo3_coop_pick(&a, &TABLE[0]));
    CHECK(bo3_coop_common(&a, TABLE, NT, out, COOP_MAX_EVENTS) == 1 && out[0] == 2);
    CHECK(bo3_coop_pick(&a, &TABLE[2]));
    (void)open;
}

static void test_resend(void)
{
    coop_peer a, b;
    uint8_t open[COOP_BITMAP];
    int before;

    /* the guest's first HELLOs are lost: it resends until the ACK */
    wires_reset();
    s_now = 5000;
    all_open(open);
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    s_to_a.drop = 1;
    bo3_coop_begin(&b, 0, open, clock_fn, send_fn, &s_to_a);
    deliver(&b, &s_to_b);                           /* B has A's HELLO, its ACK is lost */
    CHECK(b.got_hello && !b.ready);
    before = s_to_a.sent;
    s_now += COOP_RESEND_MS - 1;
    bo3_coop_tick(&b);
    CHECK(s_to_a.sent == before);                   /* not yet */
    s_now += 1;
    bo3_coop_tick(&b);
    CHECK(s_to_a.sent == before + 1);               /* the HELLO again */
    s_to_a.drop = 0;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&b);
    /* A resends its own too: B acks it again */
    bo3_coop_tick(&a);
    CHECK(deliver(&a, &s_to_a) == CE_NONE);         /* B's HELLO, but A's still unacked */
    CHECK(a.got_hello && !a.ready);
    CHECK(deliver(&b, &s_to_b) == CE_READY);        /* A's ACK and resent HELLO */
    CHECK(deliver(&a, &s_to_a) == CE_READY);        /* B's ACK of the resend */
    CHECK(!a.out_live && !b.out_live);
    /* nothing more goes out once acked */
    before = s_to_a.sent + s_to_b.sent;
    s_now += 10 * COOP_RESEND_MS;
    bo3_coop_tick(&a);
    bo3_coop_tick(&b);
    CHECK(s_to_a.sent + s_to_b.sent == before);

    /* a lost PICK goes out again; a lost ACK of it gets a second ACK */
    s_to_b.drop = 1;
    CHECK(bo3_coop_pick(&a, &TABLE[0]));
    s_to_b.drop = 0;
    CHECK(deliver(&b, &s_to_b) == CE_NONE && b.phase == CS_HELLO);
    s_now += COOP_RESEND_MS;
    s_to_a.drop = 1;
    bo3_coop_tick(&a);
    CHECK(deliver(&b, &s_to_b) == CE_PICKED);       /* its ACK is lost */
    s_to_a.drop = 0;
    CHECK(!bo3_coop_pick_ready(&a));
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&a);
    CHECK(deliver(&b, &s_to_b) == CE_NONE);         /* the same race again: acked, nothing new */
    CHECK(b.phase == CS_PICKED);
    deliver(&a, &s_to_a);
    CHECK(bo3_coop_pick_ready(&a));
}

static void test_medal_lost(void)
{
    coop_peer a, b;

    /* B's MEDAL never arrives: A falls back to its own after 10 s */
    pair(&a, &b);
    race_to_start(&a, &b, 0);
    s_to_a.drop = 1;
    CHECK(bo3_coop_finish(&b, COOP_GOLD) == CE_NONE);
    CHECK(bo3_coop_finish(&a, COOP_SILVER) == CE_NONE);
    CHECK(a.phase == CS_MEDAL_WAIT);
    s_now += COOP_MEDAL_MS - 1;
    CHECK(bo3_coop_tick(&a) == CE_NONE && a.phase == CS_MEDAL_WAIT);
    s_now += 1;
    CHECK(bo3_coop_tick(&a) == CE_DONE);
    CHECK(a.phase == CS_DONE && a.team == COOP_SILVER && a.fallback);
    CHECK(bo3_coop_tick(&a) == CE_NONE);            /* done once */

    /* then it shows up late, better: the team medal goes up, never down */
    s_to_a.drop = 0;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&b);
    CHECK(deliver(&a, &s_to_a) == CE_LATE);
    CHECK(a.team == COOP_GOLD && a.theirs == COOP_GOLD);
    CHECK(bo3_coop_apply(COOP_SILVER, a.team) == COOP_GOLD);
    /* and A acked it, so B stops sending */
    deliver(&b, &s_to_b);
    CHECK(b.phase == CS_DONE && b.team == COOP_GOLD && !b.out_live);

    /* a late MEDAL that is worse changes nothing */
    pair(&a, &b);
    race_to_start(&a, &b, 0);
    s_to_a.drop = 1;
    bo3_coop_finish(&b, COOP_BRONZE);
    bo3_coop_finish(&a, COOP_SILVER);
    s_now += COOP_MEDAL_MS;
    CHECK(bo3_coop_tick(&a) == CE_DONE && a.team == COOP_SILVER);
    s_to_a.drop = 0;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&b);
    CHECK(deliver(&a, &s_to_a) == CE_NONE && a.team == COOP_SILVER);

    /* a late MEDAL inside the 10 s is the normal case */
    pair(&a, &b);
    race_to_start(&a, &b, 0);
    bo3_coop_finish(&a, COOP_NONE);
    s_now += COOP_MEDAL_MS - 100;
    CHECK(bo3_coop_tick(&a) == CE_NONE);
    bo3_coop_finish(&b, COOP_BRONZE);
    CHECK(deliver(&a, &s_to_a) == CE_DONE && a.team == COOP_BRONZE && !a.fallback);

    /* MEDAL's ACK lost: the resend is acked again and counted once */
    pair(&a, &b);
    race_to_start(&a, &b, 0);
    bo3_coop_finish(&a, COOP_GOLD);
    s_to_a.drop = 1;
    CHECK(deliver(&b, &s_to_b) == CE_NONE);         /* B still racing; its ACK lost */
    s_to_a.drop = 0;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&a);
    CHECK(deliver(&b, &s_to_b) == CE_NONE && b.theirs == COOP_GOLD);
    deliver(&a, &s_to_a);
    CHECK(!a.out_live);
    CHECK(bo3_coop_finish(&b, COOP_NONE) == CE_DONE && b.team == COOP_GOLD);

    /* not racing: a finish does nothing */
    CHECK(bo3_coop_finish(&b, COOP_GOLD) == CE_IGNORED);
}

static void test_stale(void)
{
    coop_peer a, b;
    uint8_t old_medal[COOP_DATA], old_pick[COOP_DATA], old_ack[COOP_DATA];
    coop_msg m;

    pair(&a, &b);
    race_to_start(&a, &b, 0);                       /* race 1 */
    /* keep race 1's packets as a slow network would */
    s_to_a.drop = 1;
    bo3_coop_finish(&b, COOP_GOLD);
    memset(&m, 0, sizeof m);
    m.type = CM_MEDAL;
    m.race = 1;
    m.event = TABLE[0].id;
    m.medal = COOP_GOLD;
    bo3_coop_pack(&m, old_medal);
    memset(&m, 0, sizeof m);
    m.type = CM_PICK;
    m.race = 1;
    m.event = TABLE[0].id;
    bo3_coop_pack(&m, old_pick);
    memset(&m, 0, sizeof m);
    m.type = CM_ACK;
    m.race = 1;
    m.acked = CM_MEDAL;
    bo3_coop_pack(&m, old_ack);
    s_to_a.drop = 0;
    bo3_coop_finish(&a, COOP_NONE);
    s_now += COOP_MEDAL_MS;
    bo3_coop_tick(&a);                              /* A falls back */
    CHECK(a.phase == CS_DONE && a.team == COOP_NONE);

    /* race 2 */
    s_to_a.n = s_to_b.n = 0;
    race_to_start(&a, &b, 2);
    CHECK(a.race == 2 && b.race == 2);
    bo3_coop_finish(&a, COOP_BRONZE);

    /* race 1's MEDAL turns up now: ignored, not acked, nothing changes */
    s_to_b.n = 0;
    CHECK(bo3_coop_recv(&a, old_medal, COOP_DATA) == CE_STALE);
    CHECK(s_to_b.n == 0);
    CHECK(a.phase == CS_MEDAL_WAIT && a.theirs == -1 && a.team == COOP_NONE);
    /* race 1's PICK at the guest: ignored */
    CHECK(bo3_coop_recv(&b, old_pick, COOP_DATA) == CE_STALE);
    CHECK(b.race == 2 && b.phase == CS_RACING && b.pick.event == TABLE[2].id);
    /* race 1's ACK at A: its race 2 MEDAL is still unacked */
    CHECK(bo3_coop_recv(&a, old_ack, COOP_DATA) == CE_STALE);
    CHECK(a.out_live && a.out.type == CM_MEDAL && a.out.race == 2);

    /* a MEDAL for race 2 of the wrong event: ignored */
    memset(&m, 0, sizeof m);
    m.type = CM_MEDAL;
    m.race = 2;
    m.event = TABLE[0].id;
    m.medal = COOP_GOLD;
    bo3_coop_pack(&m, old_medal);
    CHECK(bo3_coop_recv(&a, old_medal, COOP_DATA) == CE_IGNORED);
    /* one from the future: ignored */
    m.race = 3;
    m.event = TABLE[2].id;
    bo3_coop_pack(&m, old_medal);
    CHECK(bo3_coop_recv(&a, old_medal, COOP_DATA) == CE_IGNORED);
    CHECK(a.phase == CS_MEDAL_WAIT);

    /* the real one goes through */
    bo3_coop_finish(&b, COOP_SILVER);
    CHECK(deliver(&a, &s_to_a) == CE_DONE && a.team == COOP_SILVER);

    /* race ids wrap past 0xFFFF without 0 */
    pair(&a, &b);
    a.race = 0xFFFF;
    CHECK(bo3_coop_pick(&a, &TABLE[0]) && a.race == 1);

    /* junk is CE_BAD */
    memset(old_medal, 0, sizeof old_medal);
    CHECK(bo3_coop_recv(&a, old_medal, COOP_DATA) == CE_BAD);
    CHECK(bo3_coop_recv(&a, old_pick, 3) == CE_BAD);
}

static void test_old_client(void)
{
    coop_peer a, b;
    uint8_t open[COOP_BITMAP], d[COOP_DATA];
    coop_msg m;
    int sent;

    /* no HELLO at all: an old client after 5 s */
    wires_reset();
    s_now = 100;
    all_open(open);
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    s_now += COOP_HELLO_MS - 1;
    CHECK(bo3_coop_tick(&a) == CE_NONE && a.partner == CP_UNKNOWN);
    s_now += 1;
    CHECK(bo3_coop_tick(&a) == CE_OLD);
    CHECK(a.partner == CP_OLD && a.phase == CS_IDLE && !a.ready);
    CHECK(!bo3_coop_pick(&a, &TABLE[0]));
    CHECK(bo3_coop_common(&a, TABLE, NT, (int[COOP_MAX_EVENTS]){ 0 }, COOP_MAX_EVENTS) == 0);
    /* and it stops sending */
    sent = s_to_b.sent;
    s_now += 10 * COOP_RESEND_MS;
    CHECK(bo3_coop_tick(&a) == CE_NONE);
    CHECK(s_to_b.sent == sent);
    /* a HELLO after the timeout changes nothing */
    bo3_coop_begin(&b, 0, open, clock_fn, send_fn, &s_to_a);
    CHECK(deliver(&a, &s_to_a) == CE_IGNORED && a.partner == CP_OLD);

    /* a HELLO just in time */
    wires_reset();
    s_now = 100;
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    s_now += COOP_HELLO_MS - 1;
    bo3_coop_begin(&b, 0, open, clock_fn, send_fn, &s_to_a);
    deliver(&a, &s_to_a);
    s_now += 1;
    CHECK(bo3_coop_tick(&a) != CE_OLD && a.partner == CP_COOP);

    /* another version's HELLO: off at once */
    wires_reset();
    s_now = 100;
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    memset(&m, 0, sizeof m);
    m.type = CM_HELLO;
    m.version = COOP_VERSION + 1;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_recv(&a, d, COOP_DATA) == CE_OLD && a.partner == CP_OLD);

    /* a v1 client's HELLO (local rivals, before synced rivals): off at once,
     * on the host and on a guest */
    wires_reset();
    s_now = 100;
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    memset(&m, 0, sizeof m);
    m.type = CM_HELLO;
    m.version = 1;
    memcpy(m.open, open, COOP_BITMAP);
    bo3_coop_pack(&m, d);
    CHECK(COOP_VERSION == 2);
    CHECK(bo3_coop_recv(&a, d, COOP_DATA) == CE_OLD && a.partner == CP_OLD && !a.ready);
    CHECK(!bo3_coop_pick(&a, &TABLE[0]));
    wires_reset();
    bo3_coop_begin(&b, 0, open, clock_fn, send_fn, &s_to_a);
    CHECK(bo3_coop_recv(&b, d, COOP_DATA) == CE_OLD && b.partner == CP_OLD && !bo3_coop_pick_ready(&b));
    /* and nothing it sends later is taken: its PICK starts no race */
    memset(&m, 0, sizeof m);
    m.type = CM_PICK;
    m.race = 1;
    m.event = TABLE[0].id;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_recv(&b, d, COOP_DATA) == CE_IGNORED && !bo3_coop_race_start(&b));

    /* an old client's own vote packets are not ours */
    wires_reset();
    bo3_coop_begin(&a, 1, open, clock_fn, send_fn, &s_to_b);
    memset(d, 0, sizeof d);
    d[0] = 1;                       /* VK_STATE */
    CHECK(bo3_coop_recv(&a, d, COOP_DATA) == CE_BAD && a.partner == CP_UNKNOWN);
}

/* phase 2: the host's rivals after the PICK, one RIVAL each, acked one by
 * one; the start waits for all of them */
static void test_rivals(void)
{
    coop_peer a, b;
    uint64_t keys[3] = { 0x1111222233334444ull, 0x5555666677778888ull, 0x99990000AAAABBBBull };
    uint8_t col[3] = { 1, 2, 3 };
    uint8_t d[COOP_DATA];
    coop_msg m;
    int k;

    pair(&a, &b);
    CHECK(bo3_coop_pick(&a, &TABLE[0]));
    bo3_coop_set_rivals(&a, keys, col, 3);
    CHECK(a.out_live && a.out.type == CM_PICK);     /* the PICK first */
    CHECK(!bo3_coop_pick_ready(&a));
    CHECK(deliver(&b, &s_to_b) == CE_PICKED);
    for (k = 0; k < 3; k++) {
        deliver(&a, &s_to_a);                       /* the ACK: the next RIVAL goes */
        CHECK(a.out_live && a.out.type == CM_RIVAL && a.out.index == k);
        CHECK(!bo3_coop_pick_ready(&a));
        deliver(&b, &s_to_b);
        CHECK(b.riv_key[k] == keys[k] && b.riv_colour[k] == col[k]);
    }
    deliver(&a, &s_to_a);
    CHECK(!a.out_live && bo3_coop_pick_ready(&a));
    CHECK(b.nriv == 3 && b.riv_got == 7);
    CHECK(bo3_coop_race_start(&a) && bo3_coop_race_start(&b));

    /* the packets */
    memset(&m, 0, sizeof m);
    m.type = CM_RIVAL; m.race = 7; m.index = 3; m.count = 4; m.colour = 5; m.car_key = keys[2];
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &m) && m.index == 3 && m.count == 4 && m.colour == 5 && m.car_key == keys[2]);
    m.index = 4;                                    /* past the count: refused */
    bo3_coop_pack(&m, d);
    CHECK(!bo3_coop_parse(d, COOP_DATA, &m));

    /* a late ACK of an older RIVAL does not release the current one */
    pair(&a, &b);
    CHECK(bo3_coop_pick(&a, &TABLE[0]));
    bo3_coop_set_rivals(&a, keys, col, 2);
    deliver(&b, &s_to_b);
    deliver(&a, &s_to_a);                           /* PICK acked: RIVAL 0 out */
    memset(&m, 0, sizeof m);
    m.type = CM_ACK; m.acked = CM_RIVAL; m.race = a.race; m.index = 1;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_recv(&a, d, COOP_DATA) == CE_IGNORED && a.out_live && a.out.index == 0);
}

/* ---- the race's one result (phase 4) ---- */

static const uint8_t OWNERS[COOP_RACERS] = { 0, 1, 0, 0, 0, 0 };   /* host, guest, the host's 4 rivals */

static void test_board(void)
{
    coop_board b;
    int got;

    /* the host finishes at 100 s: final only once nobody can still pass it */
    bo3_board_begin(&b, 6, OWNERS);
    bo3_board_finish(&b, 0, 100.0f, 1);
    bo3_board_mark(&b, 0, 100.0f);
    CHECK(bo3_board_settle(&b) == 0);           /* the guest's clock is unknown (0) */
    bo3_board_mark(&b, 1, 99.0f);
    CHECK(bo3_board_settle(&b) == 0);           /* the guest may still finish before 100 */
    bo3_board_mark(&b, 1, 100.5f);
    CHECK(bo3_board_settle(&b) == 0);           /* the host's rivals: its own clock is at 100 */
    bo3_board_mark(&b, 0, 100.2f);
    got = bo3_board_settle(&b);
    CHECK(got == 1 && b.place[0] == 1 && b.final == 1);
    CHECK(bo3_board_settle(&b) == 0);           /* once */

    /* the guest finished first in its own time, though its finish came later */
    bo3_board_begin(&b, 6, OWNERS);
    bo3_board_finish(&b, 0, 100.0f, 1);
    bo3_board_finish(&b, 2, 101.0f, 1);
    bo3_board_mark(&b, 0, 105.0f);
    bo3_board_finish(&b, 1, 99.5f, 1);          /* stamped by the guest */
    got = bo3_board_settle(&b);
    CHECK(got == 7 && b.place[1] == 1 && b.place[0] == 2 && b.place[2] == 3);
    bo3_board_finish(&b, 3, 106.0f, 1);
    bo3_board_finish(&b, 4, 106.0f, 1);         /* a tie: by racer index */
    bo3_board_mark(&b, 0, 110.0f);
    got = bo3_board_settle(&b);
    CHECK(got == (8 | 16) && b.place[3] == 4 && b.place[4] == 5);
    CHECK(!(b.final & 32));                     /* racer 5 still running */

    /* a racer that did not finish the normal way is behind every racer still running */
    bo3_board_begin(&b, 6, OWNERS);
    bo3_board_finish(&b, 1, 50.0f, 0);          /* the guest wrecked out */
    bo3_board_mark(&b, 0, 200.0f);
    CHECK(bo3_board_settle(&b) == 0);
    bo3_board_finish(&b, 0, 120.0f, 1);
    bo3_board_finish(&b, 2, 121.0f, 1);
    bo3_board_finish(&b, 3, 122.0f, 1);
    bo3_board_finish(&b, 4, 123.0f, 1);
    bo3_board_finish(&b, 5, 124.0f, 1);
    bo3_board_settle(&b);
    CHECK(b.final == 63 && b.place[1] == 6 && b.place[0] == 1 && b.place[5] == 5);

    /* the guest left: its racer never finishes, the host's places settle */
    bo3_board_begin(&b, 6, OWNERS);
    bo3_board_finish(&b, 0, 90.0f, 1);
    bo3_board_mark(&b, 0, 95.0f);
    CHECK(bo3_board_settle(&b) == 0);
    bo3_board_gone(&b, 1);
    CHECK(bo3_board_settle(&b) == 1 && b.place[0] == 1);

    /* a second finish of a racer is ignored; the clock never goes back */
    bo3_board_begin(&b, 2, OWNERS);
    bo3_board_finish(&b, 0, 80.0f, 1);
    bo3_board_finish(&b, 0, 70.0f, 1);
    CHECK(b.t[0] == 80.0f);
    bo3_board_mark(&b, 1, 90.0f);
    bo3_board_mark(&b, 1, 10.0f);
    CHECK(b.mark[1] == 90.0f);
    CHECK(bo3_board_settle(&b) == 1 && b.place[0] == 1);
}

static void test_result(void)
{
    coop_peer a, b;
    uint8_t place[COOP_RACERS] = { 0 }, d[COOP_DATA];
    coop_msg m;

    pair(&a, &b);
    CHECK(bo3_coop_pick(&a, &TABLE[0]));
    deliver(&b, &s_to_b);
    deliver(&a, &s_to_a);
    CHECK(bo3_coop_race_start(&a) && bo3_coop_race_start(&b));

    /* the host's first final place; the RESULT is resent until acked */
    place[0] = 2;
    CHECK(bo3_coop_result(&a, place, 1));
    CHECK(!bo3_coop_result(&a, place, 1));      /* nothing new */
    s_to_b.drop = 1;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&a);
    s_to_b.drop = 0;
    s_now += COOP_RESEND_MS;
    bo3_coop_tick(&a);
    CHECK(deliver(&b, &s_to_b) == CE_RESULT);
    CHECK(b.res_place[0] == 2 && b.res_final == 1);
    deliver(&a, &s_to_a);
    CHECK(!a.res_live);

    /* more places: a final one never changes on the guest */
    place[0] = 2; place[1] = 1; place[2] = 3;
    CHECK(bo3_coop_result(&a, place, 7));
    CHECK(a.res.seq == 2);
    CHECK(deliver(&b, &s_to_b) == CE_RESULT);
    CHECK(b.res_place[1] == 1 && b.res_place[2] == 3 && b.res_final == 7);
    deliver(&a, &s_to_a);
    CHECK(!a.res_live);

    /* an older RESULT is acked and ignored */
    memset(&m, 0, sizeof m);
    m.type = CM_RESULT; m.race = a.race; m.seq = 1; m.final = 1; m.place[0] = 4;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_recv(&b, d, COOP_DATA) == CE_NONE && b.res_place[0] == 2);

    /* the MEDAL exchange runs beside it, in its own slot */
    CHECK(bo3_coop_finish(&a, COOP_SILVER) == CE_NONE);
    place[3] = 4;
    CHECK(bo3_coop_result(&a, place, 15));
    CHECK(a.out_live && a.out.type == CM_MEDAL && a.res_live);

    /* the packets: a final place of 0, or past 6, is refused */
    memset(&m, 0, sizeof m);
    m.type = CM_RESULT; m.race = 3; m.seq = 9; m.final = 2; m.place[1] = 0;
    bo3_coop_pack(&m, d);
    CHECK(!bo3_coop_parse(d, COOP_DATA, &m));
    m.place[1] = 7;
    bo3_coop_pack(&m, d);
    CHECK(!bo3_coop_parse(d, COOP_DATA, &m));
    m.place[1] = 6;
    bo3_coop_pack(&m, d);
    CHECK(bo3_coop_parse(d, COOP_DATA, &m) && m.seq == 9 && m.place[1] == 6);

    /* a guest not racing that race yet: ignored (the host sends it again) */
    pair(&a, &b);
    CHECK(bo3_coop_pick(&a, &TABLE[0]));
    deliver(&b, &s_to_b);
    deliver(&a, &s_to_a);
    CHECK(bo3_coop_race_start(&a));
    CHECK(bo3_coop_result(&a, place, 1));
    CHECK(deliver(&b, &s_to_b) == CE_IGNORED && !b.res_got);
}

int main(void)
{
    test_eligible();
    test_list();
    test_medals();
    test_team();
    test_packets();
    test_flow();
    test_resend();
    test_medal_lost();
    test_stale();
    test_old_client();
    test_rivals();
    test_board();
    test_result();
    if (s_fail) {
        printf("%d failed\n", s_fail);
        return 1;
    }
    printf("coop: all passed\n");
    return 0;
}
