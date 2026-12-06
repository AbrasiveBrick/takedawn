/*
 * coopwt.h - World Tour co-op in the running game (coop.h has the rules).
 *
 * The host chooses WORLD TOUR CO-OP on the online page: a private game with a
 * code (CREATE GAME's path, no TKPUBLIC, TKCOOP=1, two players), on the track
 * of a Race event open on its profile. The partner joins with the code. In the
 * lobby the copies swap HELLO (the events open on each profile) on the vote's
 * side channel; the host picks an event open on both (the picker) and sends
 * PICK and the event's rivals, and the lobby's track becomes that event's.
 * Each copy runs the event's own career mode in the online race (coopsr7.c).
 * The rivals are the host's: its career picks them and its AI races them;
 * the guest shows them as the title's network cars (coopsync.c). The host
 * referees one result for both (coopresult.c). At the finish each copy
 * sends its medal and writes the better of the two to its own career (only
 * ever raising it) before the online autosave after the results.
 * A partner on another co-op version (v1's local rivals, or no co-op at all)
 * races nothing here: the host's start is held and both lobby lines say
 * update (bo3_coopwt_old_partner).
 */
#ifndef BO3_COOPWT_H
#define BO3_COOPWT_H

#include <stdint.h>
#include "region.h"

/* PAL (Fr/De/It) only for now: the AI rivals' hook (sub_001AAFB0) is mapped
 * on that disc alone. Elsewhere the online page has no WORLD TOUR CO-OP line
 * and nothing here runs. */
#if defined(BO3_REGION_PAL) && BO3_REGION_PAL && !(defined(BO3_REGION_PAL_ENSV) && BO3_REGION_PAL_ENSV)
#define BO3_COOPWT_AVAILABLE 1
#else
#define BO3_COOPWT_AVAILABLE 0
#endif

/* the online page's WORLD TOUR CO-OP line was chosen: arm the host */
void bo3_coopwt_host_create(void);
/* this copy is in a co-op game (host, or a guest that got a HELLO) */
int  bo3_coopwt_on(void);
/* the create state's mode page (quickplay.c): 1 and the request's mode and
 * track key when this create is the co-op host's */
int  bo3_coopwt_request(uint32_t *mode, uint32_t *lo, uint32_t *hi);
/* the gcre goes out with TKCOOP=1 (online.c tag_kick) */
int  bo3_coopwt_tag(void);
/* a side-channel packet of kind VK_COOP (vote.c's drain) */
void bo3_coopwt_packet(uint32_t from, const uint8_t *d, int len);
/* the host's lobby frame, before the vote (vote.c): -1 not co-op (or an
 * older partner: the plain game), 0 wait (the HELLOs), 1 the vote runs as
 * the event picker */
int  bo3_coopwt_host_frame(uint32_t scr, int players, int idle);
/* the picker's rows: the vote's track numbers of the events on offer (open
 * on both careers, those without gold first, one per track); how many */
int  bo3_coopwt_pool(uint8_t *tracks, int cap);
/* the vote's winner: the event of that track is picked (PICK), and the
 * lobby's mode set to the event's (scr the lobby screen) */
void bo3_coopwt_voted(uint32_t scr, int track);
/* the host's start waits for the guest to have the event; held for good
 * with a partner on another co-op version */
int  bo3_coopwt_holds_start(void);
/* this copy is in a co-op game whose partner is on another co-op version
 * (v1's local rivals, or a Takedawn from before co-op): no race, the lobby
 * line says update */
int  bo3_coopwt_old_partner(void);
/* every flip (online.c): resends, the race's start and finish, the medal */
void bo3_coopwt_flip(void);
/* the host's rivals in a co-op race (online.c bo3_coop_racers): how many;
 * 0 on the guest (its proxies come from bo3_coopwt_rivals) */
int  bo3_coopwt_ai(void);
/* the copy left the game: co-op ends */
void bo3_coopwt_end(const char *why);
/* the co-op race's event, once picked and both are co-op: its id, type
 * (COOP_RACE / COOP_ROADRAGE) and its stage's text key; 0 when none */
int  bo3_coopwt_career(int *event, int *type, uint64_t *stage_key);
/* this copy is the co-op game's host */
int  bo3_coopwt_host(void);
/* the race id of the host's PICK (both copies) */
unsigned bo3_coopwt_race(void);
/* the race's rivals (phase 2, synced rivals): how many, their car keys and
 * colours (the host's as it chose them, the guest's as they came) */
int  bo3_coopwt_rivals(const uint64_t **keys, const uint8_t **colours);
/* the stage's record (0x3E0 bytes) in the disc's Data/stagehed.bin by its
 * text key; 1 when found */
int  bo3_coopwt_stagehed(uint64_t key, uint8_t *out, int cap);

#endif
