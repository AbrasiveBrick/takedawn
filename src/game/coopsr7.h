/*
 * coopsr7.h - spike SR7 (World Tour co-op, synced rivals plan): what the
 * online race's mode object does to keep two copies linked, and a career mode
 * object (rules, HUD, results) run as the stage's mode online with those
 * duties kept. A test switch, PAL (Fr/De/It) only, off by default, not in
 * release builds. Notes: tools/headless/coop/README.md, "SR7".
 *
 *   TAKEDAWN_COOP_SR7=log    the online race as the title runs it; every call
 *                            of its mode object's methods is seen (slot, the
 *                            caller, what it returned) and counted
 *   TAKEDAWN_COOP_SR7=race   the career Race's mode object (0x4D4E60) is the
 *   TAKEDAWN_COOP_SR7=rr     stage's mode (Road Rage: 0x4D4F48), the online
 *                            one (0x4D5234) kept alongside, per slot policy
 *   TAKEDAWN_COOP_SR7_POL=   slot policies over the defaults, "2b,37n,..":
 *                            c career only, o online only, b both (career's
 *                            result), B both (online's result), n the online
 *                            one for callers in the net range, else career
 *   TAKEDAWN_COOP_SR7_NET=   the net range for n, "FC000-120000" (hex)
 *   TAKEDAWN_COOP_SR7_SYNC=0 the career's rolling start as soon as it loads
 *                            (default 1: its update waits for the online
 *                            handshake's start time on the shared clock)
 *   TAKEDAWN_COOP_SR7_POST=0 keep the career's post-race menu (default 1:
 *                            after the career's results screen, the online
 *                            object runs the online post-race)
 *
 * How: the object at the stage's mode pointer gets a vtable of our own, whose
 * 68 entries are addresses the indirect-call lookup sends here (recomp_manual.c,
 * BO3_SR7_VA_BASE); each entry calls the original methods with the same
 * stack arguments.
 */
#ifndef BO3_COOPSR7_H
#define BO3_COOPSR7_H

#include <stdint.h>

#define BO3_SR7_SLOTS    68u          /* the mode base class: +0x00 .. +0x10C (Road Rage: +0x10C its rival spawner 0x25910) */
#define BO3_SR7_VA_BASE  0xFE7F4000u
#define BO3_SR7_FLOWS    10u          /* flow states traced (0x90, 0xA8: the race's pause, phase 6) */
#define BO3_SR7_FVA_BASE (BO3_SR7_VA_BASE + 0x200u)
#define BO3_SR7_VA_END   (BO3_SR7_FVA_BASE + BO3_SR7_FLOWS * 4u)

/* the native method behind one of our vtable's entries (recomp_manual.c) */
typedef void (*bo3_sr7_fn)(void);
bo3_sr7_fn bo3_sr7_lookup(uint32_t va);

/* the racers' setup (online.c bo3_coop_racers, inside sub_00017570): the
 * stage's mode pointer is there, the race not yet started */
void bo3_sr7_setup(uint32_t stage);
/* tests (TAKEDAWN_COOP_PEEK=<event>[,<event>..]): every flip, online or not,
 * the profile's stored medal of those events, logged when it changes */
void bo3_sr7_peek(void);
/* every flip (online.c bo3_online_flip) */
void bo3_sr7_flip(void);
/* 1 when this race's Road Rage started as the career's (its targets, time
 * limit and medal steps are the title's own: the medal is its +0x1144) */
int bo3_sr7_rr_career(void);
/* the title's sendto / recvfrom (online.c xnet; any thread) */
void bo3_sr7_count_send(int bytes);
void bo3_sr7_count_recv(int bytes);
/* phase 6 (coopause.c): a co-op race on the career base right now */
int bo3_sr7_career_on(void);
/* phase 6: runs flow state FLOW + off's own handler (the title's, not ours)
 * with (ev, a1, a2, a3), as the flow manager does when a menu answers;
 * 0 when off is not a traced state */
int bo3_sr7_flow_send(uint32_t off, uint32_t ev, uint32_t a1, uint32_t a2, uint32_t a3);

#endif
