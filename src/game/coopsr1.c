/*
 * coopsr1.c - spike SR1: our datagrams on the title's race socket (coopsr1.h).
 */
#include "coopsr1.h"
#include "coopwt.h"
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

#if BO3_COOPWT_AVAILABLE && !defined(BO3_RELEASE_BUILD)
#define SR1_BUILT 1
#else
#define SR1_BUILT 0
#endif

#define P1_PHASE   (0x0073A4E0u + 0x134Cu)   /* player 1's car: 1 before the GO, 2 racing, 3 finished */
#define TKAI_LEN   172
#define TKAI_HZ_MS 50
#define FIONBIO_   0x8004667Eu

static int s_on = -1;
static volatile uint32_t s_sock;
static uint8_t s_to[16];
static volatile int s_tolen, s_have;
static int s_nonblock = -1;
static uint32_t s_seq;
/* counts (the receive side may run on the title's network thread) */
static volatile long s_sent, s_send_err, s_got, s_lost, s_ooo, s_dup, s_leak;
static volatile uint32_t s_last_seq;
static volatile int s_any;
static unsigned long long s_rtt_sum, s_rtt_n;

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

static int on(void)
{
    if (s_on < 0) {
        const char *e = SR1_BUILT ? getenv("TAKEDAWN_COOP_SR1") : NULL;
        s_on = e && *e && *e != '0';
        if (s_on)
            xnet_hle_log("[SR1] on: TKAI %d bytes every %d ms on the title's race socket", TKAI_LEN, TKAI_HZ_MS);
    }
    return s_on;
}

static int racing(void) { return g_xbox_mem_offset && MEM32(P1_PHASE) == 2u; }

void bo3_sr1_ioctl(uint32_t s, uint32_t cmd, const uint32_t *argp)
{
    if (!on() || cmd != FIONBIO_ || !argp)
        return;
    if (s == s_sock || !s_have)
        xnet_hle_log("[SR1] socket %u: FIONBIO %u", s, *argp);
    if (s == s_sock)
        s_nonblock = *argp != 0;
}

extern int bo3_sync_on(void);
extern int bo3_sync_take(const void *buf, int len);

#if SR1_BUILT
#define CUT_MAX 4
static struct { unsigned at, len; } s_cut[CUT_MAX];
static int s_ncut = -1, s_cut_was;
static unsigned long long s_race_t0;
static uint32_t s_last_phase;
#endif

int bo3_sr1_cut(void)
{
#if SR1_BUILT
    unsigned long long now, t;
    uint32_t ph;
    int k, in = 0;
    if (s_ncut < 0) {
        const char *e = getenv("TAKEDAWN_COOP_TEST_CUT");
        s_ncut = 0;
        while (e && *e && s_ncut < CUT_MAX) {
            unsigned a, d;
            if (sscanf(e, "%u:%u", &a, &d) == 2 && d > 0) {
                s_cut[s_ncut].at = a;
                s_cut[s_ncut++].len = d;
                xnet_hle_log("[CUT] test: the race link cut %u s into the race, for %u s", a, d);
            }
            e = strchr(e, ',');
            if (e) e++;
        }
    }
    if (!s_ncut || !g_xbox_mem_offset)
        return 0;
    ph = MEM32(P1_PHASE);
    now = wall_ms();
    if (ph == 2u && s_last_phase != 2u && s_last_phase != 3u)
        s_race_t0 = now;            /* a new race (the network thread may see it first: either clock is fine) */
    if (ph != s_last_phase)
        s_last_phase = ph;
    if (s_race_t0 && ph >= 2u && ph <= 3u) {
        t = now - s_race_t0;
        for (k = 0; k < s_ncut; k++)
            if (t >= 1000ull * s_cut[k].at && t < 1000ull * (s_cut[k].at + s_cut[k].len))
                in = 1;
    }
    if (in != s_cut_was) {
        s_cut_was = in;
        xnet_hle_log("[CUT] test: the race link %s (wall ms %llu, frame %u)", in ? "cut" : "back", now,
                     MEM32(0x004A20A4u));
    }
    return in;
#else
    return 0;
#endif
}

int bo3_link_send(const void *buf, int len)
{
    int e = 0;
    if (!s_have)
        return 0;
    if (bo3_sr1_cut())
        return len;                 /* the test's cut: lost on the way */
    return xnet_hle_sendto(s_sock, buf, len, 0, s_to, s_tolen, &e) == len;
}

void bo3_sr1_title_sendto(uint32_t s, const void *buf, int len, const void *to, int tolen)
{
    (void)buf;
    /* the race link: the spike's, or a co-op race's (synced rivals) */
    if ((!on() && !(bo3_sync_on() && bo3_coopwt_career(NULL, NULL, NULL))) || !to || tolen < 8 || tolen > 16 || !racing() || len < 16 || len > 200)
        return;
    if (!s_have || s != s_sock || memcmp(s_to, to, (size_t)tolen)) {
        memcpy(s_to, to, (size_t)tolen);
        s_tolen = tolen;
        s_sock = s;
        s_have = 1;
        xnet_hle_log("[SR1] the race link: socket %u to %u.%u.%u.%u:%u (a title datagram of %d bytes)", s,
                     s_to[4], s_to[5], s_to[6], s_to[7], (unsigned)(s_to[2] << 8 | s_to[3]), len);
    }
}

int bo3_sr1_take(uint32_t s, const void *buf, int len)
{
    const uint8_t *b = buf;
    uint32_t seq;
    unsigned long long sent_at, now;
    (void)s;
    if (len < 20 || memcmp(b, "TKAI", 4))
        return 0;
    if (b[4] == 2)
        return bo3_sync_take(buf, len);     /* the host's rivals (coopsync.c) */
    if (s_on <= 0)
        return 0;
    memcpy(&seq, b + 8, 4);
    memcpy(&sent_at, b + 12, 8);
    now = wall_ms();
    s_got++;
    if (now >= sent_at && now - sent_at < 60000) {
        s_rtt_sum += now - sent_at;
        s_rtt_n++;
    }
    if (!s_any) {
        s_any = 1;
        s_last_seq = seq;
    } else if (seq == s_last_seq) {
        s_dup++;
    } else if ((int32_t)(seq - s_last_seq) > 0) {
        s_lost += (long)(seq - s_last_seq - 1u);
        s_last_seq = seq;
    } else {
        s_ooo++;
        if (s_lost > 0)
            s_lost--;               /* it came after all */
    }
    return 1;
}

void bo3_sr1_leak(const void *buf, int len)
{
    if (len >= 4 && !memcmp(buf, "TKAI", 4))
        s_leak++;
}

void bo3_sr1_flip(void)
{
    static unsigned long long next_send, next_log;
    unsigned long long now;
    uint8_t d[TKAI_LEN];
    int e = 0, i;
    if (!on())
        return;
    now = wall_ms();
    if (s_have && racing() && now >= next_send) {
        next_send = (next_send && now - next_send < 200 ? next_send : now) + TKAI_HZ_MS;
        memset(d, 0, sizeof d);
        memcpy(d, "TKAI", 4);
        d[4] = 1;                   /* version */
        s_seq++;
        memcpy(d + 8, &s_seq, 4);
        memcpy(d + 12, &now, 8);
        for (i = 20; i < TKAI_LEN; i++)
            d[i] = (uint8_t)(i ^ s_seq);
        if (xnet_hle_sendto(s_sock, d, TKAI_LEN, 0, s_to, s_tolen, &e) == TKAI_LEN)
            s_sent++;
        else
            s_send_err++;
    }
    if (now >= next_log && (s_sent || s_got)) {
        next_log = now + 5000;
        xnet_hle_log("[SR1] sent %ld (errors %ld), got %ld (%.1f%% of the partner's last seq %u), lost %ld, out of order %ld, dup %ld, "
                     "stripped %ld, reached the title %ld; one-way %.0f ms (same clock); socket non-blocking %d; phase %u",
                     s_sent, s_send_err, s_got, s_any && s_last_seq ? 100.0 * (double)s_got / (double)s_last_seq : 0.0,
                     s_last_seq, s_lost, s_ooo, s_dup, s_got, s_leak,
                     s_rtt_n ? (double)s_rtt_sum / (double)s_rtt_n : -1.0, s_nonblock,
                     g_xbox_mem_offset ? MEM32(P1_PHASE) : 0);
    }
}
