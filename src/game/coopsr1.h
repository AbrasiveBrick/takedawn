/*
 * coopsr1.h - spike SR1 (synced rivals plan): our own datagrams on the
 * title's race socket, kept from the title. A test switch (TAKEDAWN_COOP_SR1=1),
 * PAL, not in release builds. Notes: tools/headless/coop/README.md, "SR1".
 *
 * In a race the title's own sendto shows its race socket and the other
 * player's address; from then on each flip sends a TKAI datagram (172 bytes,
 * 20 a second by the wall clock: magic, version, a sequence number, the send
 * time) to it with the same socket, the toolkit routing it as the title's
 * (direct or relay). The recvfrom hook takes every TKAI datagram out before
 * the title sees it and reads the next one in its place.
 */
#ifndef BO3_COOPSR1_H
#define BO3_COOPSR1_H

#include <stdint.h>

/* the title's sendto (online.c): the race link is learned from it */
void bo3_sr1_title_sendto(uint32_t s, const void *buf, int len, const void *to, int tolen);
/* a datagram the title's recvfrom got: 1 when it is ours (counted, not the
 * title's: the hook reads the next one) */
int  bo3_sr1_take(uint32_t s, const void *buf, int len);
/* the title's ioctlsocket (FIONBIO: is the race socket non-blocking) */
void bo3_sr1_ioctl(uint32_t s, uint32_t cmd, const uint32_t *argp);
/* every flip (online.c bo3_online_flip) */
void bo3_sr1_flip(void);
/* a TKAI datagram reached the title (it must not): counted */
void bo3_sr1_leak(const void *buf, int len);
/* phase 5's link cut, a test (TAKEDAWN_COOP_TEST_CUT=s:d, not in release
 * builds): 1 while this copy's race link is cut. Every UDP datagram of the
 * title's (online.c's sendto / recvfrom hooks) and ours (bo3_link_send)
 * is dropped then, both ways, from s seconds after this copy's race start
 * (player 1 racing) for d seconds; s:d,s2:d2 for several windows. The
 * lobby's TCP and the toolkit's own side channel (vote, VK_COOP) are not
 * cut: the title's link state and silent flag are what the test is about */
int  bo3_sr1_cut(void);

#endif
