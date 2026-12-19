// SPDX-License-Identifier: GPL-2.0-only
#include "epd_ring.h"

void epd_ring_init(struct epd_ring *r)
{
	r->shown = -1;
	r->inflight = -1;
	r->pending = -1;
	r->filling = -1;
	r->link_req = false;
}

/* no frame being copied in, waiting or going out */
bool epd_ring_empty(const struct epd_ring *r)
{
	return r->pending < 0 && r->inflight < 0 && r->filling < 0;
}

bool epd_ring_can_fill(const struct epd_ring *r)
{
	return r->pending < 0;
}

static int ring_free(const struct epd_ring *r)
{
	int f;

	for (f = 0; f < EPD_RING_BUFS; f++)
		if (f != r->shown && f != r->inflight && f != r->pending && f != r->filling)
			return f;
	return -1;
}

int epd_ring_begin_fill(struct epd_ring *r)
{
	r->filling = ring_free(r);
	return r->filling;
}

void epd_ring_end_fill(struct epd_ring *r)
{
	r->pending = r->filling;
	r->filling = -1;
}

bool epd_ring_has_work(const struct epd_ring *r)
{
	return r->pending >= 0 || (r->link_req && r->inflight < 0);
}

int epd_ring_take(struct epd_ring *r, bool link_on, bool *null)
{
	int c = r->pending;

	*null = false;
	if (c >= 0) {
		r->pending = -1;
	} else if (r->link_req) {
		r->link_req = false;
		if (!link_on) {
			c = ring_free(r);
			*null = c >= 0;
		}
	}
	r->inflight = c;
	return c;
}

void epd_ring_done(struct epd_ring *r)
{
	r->shown = r->inflight;
	r->inflight = -1;
}

/*
 * When the next frame is due. On deadlines, a frame of a running update (stream) is due a period after the one
 * before was due, so the time it took to wake up doesn't add up from frame to frame; otherwise, and with deadline
 * off, a period after the one before went out.
 */
u64 epd_pacer_due(const struct epd_pacer *s, u64 period, bool stream, bool deadline)
{
	if (!s->sent)
		return 0;
	return (deadline && stream ? s->due : s->sent) + period;
}

/* a frame went out at now: more than late_ns past due, the deadlines start again from now instead of catching up */
void epd_pacer_sent(struct epd_pacer *s, u64 due, u64 now, bool deadline, u64 late_ns)
{
	s->due = deadline && due && now <= due + late_ns ? due : now;
	s->sent = now;
}
