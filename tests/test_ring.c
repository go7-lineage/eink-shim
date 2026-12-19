// SPDX-License-Identifier: GPL-2.0-only
#include "epd_ring.h"
#include "test.h"

static void check_roles(const struct epd_ring *r)
{
	const int role[4] = { r->shown, r->inflight, r->pending, r->filling };
	int i, j;

	for (i = 0; i < 4; i++) {
		CHECK(role[i] >= -1 && role[i] < EPD_RING_BUFS);
		for (j = i + 1; j < 4; j++)
			CHECK(role[i] < 0 || role[i] != role[j]);
	}
}

TEST(ring_starts_idle)
{
	struct epd_ring r;
	bool null;

	epd_ring_init(&r);
	CHECK(epd_ring_empty(&r));
	CHECK(epd_ring_can_fill(&r));
	CHECK(!epd_ring_has_work(&r));
	CHECK_EQ(epd_ring_take(&r, true, &null), -1);
	CHECK(!null);
	CHECK(epd_ring_empty(&r));
}

TEST(ring_frame_goes_pending_inflight_shown)
{
	struct epd_ring r;
	bool null;
	int f;

	epd_ring_init(&r);
	f = epd_ring_begin_fill(&r);
	CHECK(f >= 0);
	CHECK(!epd_ring_empty(&r));
	CHECK(!epd_ring_has_work(&r));
	epd_ring_end_fill(&r);
	CHECK(!epd_ring_empty(&r));
	CHECK(!epd_ring_can_fill(&r));
	CHECK(epd_ring_has_work(&r));
	CHECK_EQ(epd_ring_take(&r, true, &null), f);
	CHECK(!null);
	CHECK(epd_ring_can_fill(&r));
	CHECK(!epd_ring_empty(&r));
	epd_ring_done(&r);
	CHECK(epd_ring_empty(&r));
	CHECK_EQ(r.shown, f);
}

TEST(ring_is_empty_only_without_a_frame_in_any_stage)
{
	struct epd_ring r;
	bool null;

	epd_ring_init(&r);
	CHECK(epd_ring_empty(&r));
	CHECK(epd_ring_begin_fill(&r) >= 0);
	CHECK(!epd_ring_empty(&r));
	epd_ring_end_fill(&r);
	CHECK(!epd_ring_empty(&r));
	CHECK(epd_ring_take(&r, true, &null) >= 0);
	CHECK(!epd_ring_empty(&r));
	epd_ring_done(&r);
	CHECK(epd_ring_empty(&r));
}

TEST(ring_link_request_sends_a_null_frame_only_when_the_link_is_off)
{
	struct epd_ring r;
	bool null;
	int c;

	epd_ring_init(&r);
	r.link_req = true;
	CHECK(epd_ring_has_work(&r));
	CHECK_EQ(epd_ring_take(&r, true, &null), -1);
	CHECK(!null);
	CHECK(!r.link_req);
	CHECK(epd_ring_empty(&r));

	r.link_req = true;
	c = epd_ring_take(&r, false, &null);
	CHECK(c >= 0);
	CHECK(null);
	CHECK(!epd_ring_empty(&r));
	epd_ring_done(&r);
	CHECK_EQ(r.shown, c);
}

TEST(ring_pending_frame_wins_over_a_link_request)
{
	struct epd_ring r;
	bool null;
	int f;

	epd_ring_init(&r);
	f = epd_ring_begin_fill(&r);
	epd_ring_end_fill(&r);
	r.link_req = true;
	CHECK_EQ(epd_ring_take(&r, false, &null), f);
	CHECK(!null);
	CHECK(r.link_req);
	CHECK(!epd_ring_has_work(&r));
	epd_ring_done(&r);
	CHECK(epd_ring_has_work(&r));
}

TEST(ring_random_interleavings_keep_roles_apart)
{
	unsigned int seed = 99;
	int round;

	for (round = 0; round < 2000; round++) {
		struct epd_ring r;
		int step, filled = 0, taken = 0, last = -1;
		bool link_on = false;

		epd_ring_init(&r);
		for (step = 0; step < 200; step++) {
			bool null;
			int c;

			switch (test_rand(&seed) % 5) {
			case 0:
				if (r.filling < 0 && epd_ring_can_fill(&r)) {
					c = epd_ring_begin_fill(&r);
					CHECK(c >= 0);
				}
				break;
			case 1:
				if (r.filling >= 0) {
					last = r.filling;
					epd_ring_end_fill(&r);
					filled++;
				}
				break;
			case 2:
				if (r.inflight < 0 && epd_ring_has_work(&r)) {
					bool had = r.pending >= 0;

					c = epd_ring_take(&r, link_on, &null);
					CHECK(c >= 0 || !null);
					if (had) {
						CHECK_EQ(c, last);
						CHECK(!null);
						taken++;
					}
				}
				break;
			case 3:
				if (r.inflight >= 0) {
					epd_ring_done(&r);
					link_on = true;
				}
				break;
			default:
				if (test_rand(&seed) % 4 == 0)
					link_on = false;
				r.link_req = true;
				break;
			}
			check_roles(&r);
		}
		CHECK(taken <= filled);
		CHECK(filled - taken <= 1);
	}
}

#define PERIOD	11765000ull
#define LATE	2000000ull

/* n frames of one update, each going out delay(i) after it was due (or at once if due has passed) */
static u64 pace_run(struct epd_pacer *s, int n, bool deadline, u64 now, u64 (*delay)(int))
{
	int i;

	for (i = 0; i < n; i++) {
		u64 due = epd_pacer_due(s, PERIOD, i > 0, deadline);

		now = (due > now ? due : now) + delay(i);
		epd_pacer_sent(s, due, now, deadline, LATE);
	}
	return now;
}

static u64 wake_400us(int i)
{
	(void)i;
	return 400000;
}

static u64 wake_jitter(int i)
{
	return (u64)((i * 7919) % 1500) * 1000;
}

TEST(pacer_sends_the_first_frame_at_once)
{
	struct epd_pacer s = { 0, 0 };

	CHECK_EQ(epd_pacer_due(&s, PERIOD, false, true), 0);
	CHECK_EQ(epd_pacer_due(&s, PERIOD, true, false), 0);
}

TEST(pacer_from_wake_up_drifts_by_the_wake_delay)
{
	struct epd_pacer s = { 0, 0 };
	u64 t0 = 1000000000, end;

	end = pace_run(&s, 1001, false, t0, wake_400us);
	CHECK_EQ(end - t0, 1000 * (PERIOD + 400000) + 400000);
}

TEST(pacer_on_deadlines_keeps_the_rate)
{
	struct epd_pacer s = { 0, 0 };
	u64 t0 = 1000000000, end;

	end = pace_run(&s, 1001, true, t0, wake_400us);
	CHECK_EQ(end - t0, 1000 * PERIOD + 2 * 400000);
	memset(&s, 0, sizeof(s));
	end = pace_run(&s, 1001, true, t0, wake_jitter);
	CHECK(end - t0 >= 1000 * PERIOD && end - t0 <= 1000 * PERIOD + 1500000);
}

TEST(pacer_does_not_catch_up_after_a_late_frame)
{
	struct epd_pacer s = { 0, 0 };
	u64 due;

	epd_pacer_sent(&s, 0, 1000000000, true, LATE);
	due = epd_pacer_due(&s, PERIOD, true, true);
	CHECK_EQ(due, 1000000000 + PERIOD);
	epd_pacer_sent(&s, due, due + 1500000, true, LATE);
	CHECK_EQ(epd_pacer_due(&s, PERIOD, true, true), due + PERIOD);
	epd_pacer_sent(&s, due + PERIOD, due + PERIOD + 10000000, true, LATE);
	CHECK_EQ(epd_pacer_due(&s, PERIOD, true, true), due + 2 * PERIOD + 10000000);
}

TEST(pacer_times_a_new_update_from_the_frame_before)
{
	struct epd_pacer s = { 0, 0 };
	u64 due;

	epd_pacer_sent(&s, 0, 1000000000, true, LATE);
	due = epd_pacer_due(&s, PERIOD, true, true);
	epd_pacer_sent(&s, due, due + 900000, true, LATE);
	CHECK_EQ(epd_pacer_due(&s, PERIOD, false, true), due + 900000 + PERIOD);
	CHECK_EQ(epd_pacer_due(&s, PERIOD, true, false), due + 900000 + PERIOD);
}
