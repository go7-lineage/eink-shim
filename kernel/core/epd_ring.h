/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef EPD_RING_H
#define EPD_RING_H

#include "epd_port.h"

#define EPD_RING_BUFS	3

struct epd_ring {
	int shown, inflight, pending, filling;
	bool link_req;
};

void epd_ring_init(struct epd_ring *r);
bool epd_ring_empty(const struct epd_ring *r);
bool epd_ring_can_fill(const struct epd_ring *r);
int epd_ring_begin_fill(struct epd_ring *r);
void epd_ring_end_fill(struct epd_ring *r);
bool epd_ring_has_work(const struct epd_ring *r);
int epd_ring_take(struct epd_ring *r, bool link_on, bool *null);
void epd_ring_done(struct epd_ring *r);

/* frame pacing: when the last frame went out, and when it was due */
struct epd_pacer {
	u64 sent, due;
};

u64 epd_pacer_due(const struct epd_pacer *s, u64 period, bool stream, bool deadline);
void epd_pacer_sent(struct epd_pacer *s, u64 due, u64 now, bool deadline, u64 late_ns);

#endif
