/*
 * coop.h - World Tour played co-op online by two players.
 *
 * Each player's own career advances. Only Race and Road Rage events are on
 * offer, raced as the title's own online modes 0 (race) and 1 (road rage), and
 * both players get the better of the two medals. The two copies talk over the
 * track vote's 24-byte side channel (xnet_hle_vote_send / vote_get) with a
 * kind of their own, VK_COOP. That channel loses packets, so every message but
 * an ACK goes out again until its ACK comes back.
 *
 *   HELLO   both copies, at once: the protocol version and the events open on
 *           this profile. No HELLO within COOP_HELLO_MS, or another version's:
 *           the partner is an old client (CP_OLD) and the co-op game holds:
 *           no race starts, both are told to update.
 *   PICK    the host: the event, its track key, laps, mode and a new race id.
 *   MEDAL   both copies, at the finish: the event, this copy's own medal and
 *           the race id. No partner MEDAL within COOP_MEDAL_MS: our own medal
 *           stands. A message with an old race id is ignored.
 *   ACK     the type and race id of what came in.
 *
 * The peer runs IDLE -> HELLO -> PICKED -> RACING -> MEDAL_WAIT -> DONE, and
 * from DONE on to PICKED with the next event. Its clock and its sending are
 * handed in, so the rules are pure here (tests/coop). The event table (ids,
 * types, track keys, medal limits) comes later from the title's own data.
 * COOP_PURE_ONLY leaves out the glue.
 */
#ifndef BO3_COOP_H
#define BO3_COOP_H

#include <stddef.h>
#include <stdint.h>

/* 2: synced rivals (the host's AI on both copies, one shared result). 1 was
 * the v1 local rivals (each copy its own AI): a partner on 1, or on a
 * Takedawn from before co-op (no HELLO), races nobody in co-op; both copies
 * on 2 are told to update instead (coopwt.c, the lobby line) */
#define COOP_VERSION     2
#define COOP_DATA        24          /* the side channel's bytes (VOTE_DATA) */
#define COOP_MAX_EVENTS  80          /* event ids 0..79; World Tour races 73 */
#define COOP_BITMAP      ((COOP_MAX_EVENTS + 7) / 8)
#define COOP_HELLO_MS    5000ull     /* no HELLO by then: an old client */
#define COOP_MEDAL_MS    10000ull    /* no partner MEDAL by then: our own */
#define COOP_RESEND_MS   200ull      /* an unacked message goes out again */

enum { VK_COOP = 3 };                /* the packet kind; vote.c has 1 and 2 */

/* the event types of the World Tour table */
enum {
    COOP_RACE = 0, COOP_ROADRAGE, COOP_CRASH, COOP_BURNINGLAP, COOP_ELIMINATOR,
    COOP_FACEOFF, COOP_GRANDPRIX, COOP_PREVIEW, COOP_SPECIAL, COOP_UNKNOWN
};

enum { COOP_NONE = 0, COOP_BRONZE = 1, COOP_SILVER = 2, COOP_GOLD = 3 };

/* What a medal takes, indexed by medal - 1 (bronze, silver, gold). A race:
 * a place at or above place[] (default 3, 2, 1). Road Rage: at least
 * takedowns[] takedowns. A 0 is no such medal. */
typedef struct {
    uint8_t  place[3];
    uint16_t takedowns[3];
} coop_limits;

/* one row of the event table; the research fills it in */
typedef struct {
    uint8_t id;             /* the event's number, its bit in the open bitmaps */
    uint8_t type;           /* COOP_RACE .. COOP_UNKNOWN */
    uint8_t laps;
    uint64_t track_key;     /* as at the create request's +0xC / +0x20 */
    coop_limits limits;
    uint64_t stage_key;         /* the stage's text key (stagehed.bin's records, the race table) */
} coop_event_info;

/* ---- the event list and the medals ---- */

int  bo3_coop_eligible(int type);
/* the online mode for an eligible type: 0 race, 1 road rage, -1 none */
int  bo3_coop_mode(int type);
int  bo3_coop_bit(const uint8_t *bitmap, int id);
void bo3_coop_bit_set(uint8_t *bitmap, int id);
/* the event ids open in both bitmaps (COOP_BITMAP bytes) and eligible, in
 * table order, at most cap of them; returns how many */
int  bo3_coop_list(const uint8_t openA[], const uint8_t openB[], const coop_event_info table[],
                   int n, int out[], int cap);
/* the table row of an event id, NULL none */
const coop_event_info *bo3_coop_find(const coop_event_info table[], int n, int id);
/* the race places 3/2/1, no road rage limits */
void bo3_coop_limits_default(coop_limits *l);
/* a medal (COOP_NONE..COOP_GOLD); place is 1-based; l NULL: the defaults */
int  bo3_coop_medal(int type, int place, int takedowns, const coop_limits *l);
int  bo3_coop_team(int a, int b);
/* what the career keeps: never lower than it was */
int  bo3_coop_apply(int old, int team);

/* ---- the messages ---- */

enum { CM_HELLO = 1, CM_PICK = 2, CM_MEDAL = 3, CM_ACK = 4, CM_RIVAL = 5, CM_RESULT = 6 };
#define COOP_RIVALS 4       /* the host's rivals a race carries (racers 2..5) */
#define COOP_RACERS 6       /* racer 0 the host, 1 the guest, 2..5 the host's rivals */

typedef struct {
    int type;               /* CM_* */
    uint16_t race;          /* PICK, MEDAL, ACK */
    uint8_t version;        /* HELLO */
    uint8_t open[COOP_BITMAP];  /* HELLO */
    uint8_t event;          /* PICK, MEDAL */
    uint8_t laps;           /* PICK */
    uint8_t mode;           /* PICK: 0 race, 1 road rage */
    uint64_t track_key;     /* PICK */
    uint8_t medal;          /* MEDAL */
    uint8_t acked;          /* ACK: the CM_* it answers */
    uint8_t index, count;   /* RIVAL (and an ACK of one: index) */
    uint8_t colour;         /* RIVAL */
    uint64_t car_key;       /* RIVAL */
    uint8_t seq;            /* RESULT (and an ACK of one: index) */
    uint8_t final;          /* RESULT: bit r, racer r's place is final */
    uint8_t place[COOP_RACERS]; /* RESULT: 1-based, 0 not yet */
} coop_msg;

/* COOP_DATA bytes, zero past the fields */
void bo3_coop_pack(const coop_msg *m, uint8_t d[COOP_DATA]);
/* 1 and the message when d holds len bytes of a well-formed one */
int  bo3_coop_parse(const uint8_t *d, int len, coop_msg *m);

/* ---- the peer ---- */

enum { CS_IDLE = 0, CS_HELLO, CS_PICKED, CS_RACING, CS_MEDAL_WAIT, CS_DONE };
enum { CP_UNKNOWN = 0, CP_COOP, CP_OLD };       /* what the partner is */
/* what a call did */
enum {
    CE_NONE = 0,
    CE_READY,       /* both HELLOs went through: the host may pick */
    CE_OLD,         /* the partner is an old client: co-op is off */
    CE_PICKED,      /* a guest has its event */
    CE_DONE,        /* the team medal is in (p->team) */
    CE_LATE,        /* a MEDAL after the fallback raised the team medal */
    CE_STALE,       /* an old race id: ignored */
    CE_IGNORED,     /* well-formed but out of place */
    CE_RESULT,      /* a guest has new places from the host (p->res_place) */
    CE_BAD          /* not a co-op message, or malformed */
};

typedef unsigned long long (*coop_clock_fn)(void *ctx);
typedef void (*coop_send_fn)(void *ctx, const uint8_t d[COOP_DATA]);

typedef struct {
    int phase;
    int host;               /* this copy picks */
    int partner;            /* CP_* */
    int ready;              /* both HELLOs through */
    int got_hello;          /* the partner's HELLO came in */
    int hello_acked;        /* ours was acked */
    uint8_t open[COOP_BITMAP];      /* ours */
    uint8_t popen[COOP_BITMAP];     /* the partner's */
    unsigned long long begin_ms, medal_ms;

    /* the message being resent until it is acked */
    int out_live;
    coop_msg out;
    unsigned long long out_ms;

    /* the race under way */
    uint16_t race;
    coop_msg pick;
    int mine, theirs;       /* medals, theirs -1 until it comes */
    int team;
    int fallback;           /* the team medal is ours alone: theirs never came */
    /* the race's rivals (phase 2): the host sends them after the PICK, one
     * RIVAL each, acked one by one; the guest keeps them */
    int nriv, riv_next, riv_got;
    uint64_t riv_key[COOP_RIVALS];
    uint8_t riv_colour[COOP_RIVALS];

    /* phase 4: the race's one result. The host referees (coop_board) and
     * sends every place once final, in a RESULT of its own resent until its
     * ACK (the out slot above stays the PICK / RIVAL / MEDAL one); the guest
     * keeps the newest */
    int res_live;
    coop_msg res;
    unsigned long long res_ms;
    uint8_t res_place[COOP_RACERS];
    uint8_t res_final;
    int res_got;            /* the guest had a RESULT of this race */

    coop_clock_fn clock;
    coop_send_fn send;
    void *ctx;
} coop_peer;

/* start: HELLO goes out at once */
void bo3_coop_begin(coop_peer *p, int host, const uint8_t open[COOP_BITMAP],
                    coop_clock_fn clock, coop_send_fn send, void *ctx);
/* the events both can play (bo3_coop_list on both bitmaps), 0 before ready */
int  bo3_coop_common(const coop_peer *p, const coop_event_info table[], int n, int out[], int cap);
/* the host picks an event, from HELLO or DONE: 1 when the PICK went out */
/* after a race (DONE, nothing waiting for an ACK): when this career's open
 * events changed (the medal opened some), a HELLO with the new bitmap so the
 * host's next candidates are both careers' as they are now; 1 when sent */
int  bo3_coop_reopen(coop_peer *p, const uint8_t open[COOP_BITMAP]);
/* the host, after its pick: the race's rivals (n <= COOP_RIVALS), sent once
 * the PICK is acked; the start waits for them (bo3_coop_pick_ready) */
void bo3_coop_set_rivals(coop_peer *p, const uint64_t *keys, const uint8_t *colours, int n);
int  bo3_coop_pick(coop_peer *p, const coop_event_info *e);
/* the PICK is through: the host's was acked, the guest has one */
int  bo3_coop_pick_ready(const coop_peer *p);
/* the race starts (from PICKED, once the pick is ready): 1 when it did */
int  bo3_coop_race_start(coop_peer *p);
/* our finish with our own medal (from RACING): the MEDAL goes out. CE_DONE
 * when the partner's was already in, CE_NONE waiting, CE_IGNORED not racing */
int  bo3_coop_finish(coop_peer *p, int medal);
/* the host: the race's places so far (place[r] 1-based, bit r of final set
 * when final); a RESULT goes out when they changed. 1 when sent */
int  bo3_coop_result(coop_peer *p, const uint8_t place[COOP_RACERS], uint8_t final);
/* one received packet: CE_* */
int  bo3_coop_recv(coop_peer *p, const uint8_t *d, int len);
/* each frame: resends and timeouts; CE_* */
int  bo3_coop_tick(coop_peer *p);

/* ---- the race's one result (phase 4, synced rivals) ----
 * Each car's finish time is stamped by its owner on its own race clock from
 * the shared start (the career's score object +0xC, frozen in the result at
 * racer + 0x16D0 + 0xC). The host referees: racer X's place is final once no
 * other racer can still finish ahead of it, i.e. every other racer has
 * finished, or its owner's clock (its unfinished racers' race time) has passed
 * X's time, or its owner left the race. Then place = 1 + the finished racers
 * ahead: a normal finish (type 1) before any other, then by time, then by
 * racer index. */
#define COOP_OWNERS 2
typedef struct {
    int n;
    uint8_t owner[COOP_RACERS];     /* 0 the host, 1 the guest */
    uint8_t fin[COOP_RACERS];       /* finished */
    uint8_t normal[COOP_RACERS];    /* finished the normal way (type 1) */
    float t[COOP_RACERS];           /* its owner's finish time */
    float mark[COOP_OWNERS];        /* the owner's race clock: its unfinished racers are past it */
    uint8_t gone[COOP_OWNERS];      /* the owner left: its unfinished racers never finish */
    uint8_t place[COOP_RACERS];     /* 1-based once final, else 0 */
    uint8_t final;                  /* bit r: racer r's place is final */
} coop_board;

void bo3_board_begin(coop_board *b, int n, const uint8_t owner[]);
/* racer r finished at its owner's time t; normal 0 for the career's other
 * ends (out of time, wrecked: types 2..6). A second call is ignored */
void bo3_board_finish(coop_board *b, int r, float t, int normal);
/* the owner's race clock now (never goes back) */
void bo3_board_mark(coop_board *b, int owner, float t);
void bo3_board_gone(coop_board *b, int owner);
/* the places that became final: their bits */
int  bo3_board_settle(coop_board *b);

#ifndef COOP_PURE_ONLY

/* the side channel's send for coop_peer.send; ctx points to the partner's
 * title address (uint32_t) */
void bo3_coop_xnet_send(void *ctx, const uint8_t d[COOP_DATA]);

#endif
#endif
