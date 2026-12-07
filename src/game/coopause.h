/*
 * coopause.h - World Tour co-op, plan phase 6: the race's pause and its
 * Retry, shared by host and guest, through the career's own pause (PAL).
 * Notes: tools/headless/coop/README.md, "Phase 6: pause and retry".
 */
#ifndef BO3_COOPAUSE_H
#define BO3_COOPAUSE_H

#include <stdint.h>

/* the pause's event types on coopsync's acked race-link events (TKAI kind 3) */
#define BO3_PAUSE_EV0 8

/* the race's setup (coopsync.c bo3_sync_racers): role 1 host, 2 guest */
void bo3_pause_begin(int role);
/* how many retries this session: part of the race-link events' race id */
unsigned bo3_pause_attempt(void);
/* every call of a traced flow state's handler (coopsr7.c flow_call): 1 when
 * the call is not to be passed on to the title's handler */
int bo3_pause_flow(uint32_t off, uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3);
/* one of our event types in, in order (coopsync.c ev_flip, the flip's thread) */
void bo3_pause_event(int type, int arg);
const char *bo3_pause_ev_name(int type);
/* every flip (online.c bo3_online_flip, after bo3_res_flip) */
void bo3_pause_flip(void);

/* coopsync.c: our events on its channel */
int bo3_sync_role(void);
uint32_t bo3_sync_ctl_push(int type, int arg);
int bo3_sync_ctl_acked(uint32_t id);

#endif
