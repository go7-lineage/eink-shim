// SPDX-License-Identifier: GPL-2.0-only
#include <stdlib.h>
#include <string.h>

#include "fixture.h"
#include "test.h"

#define W	48
#define H	6
#define GC16	2
#define DU	1
#define A2	4
#define REGAL	5
#define NIGHT	15

struct rig {
	struct epd_engine *e;
	u32 *frame, *tmpl;
	u8 grey[W * H];
	u32 done[512];
	int ndone;
};

static void on_done(void *ctx, u32 marker)
{
	struct rig *r = ctx;

	if (r->ndone < (int)ARRAY_LEN(r->done))
		r->done[r->ndone] = marker;
	r->ndone++;
}

static struct epd_engine_cfg base_cfg(struct rig *r)
{
	struct epd_engine_cfg c = {
		.timing = &fixture_timing,
		.temp_c = 10,
		.marker_done = on_done,
		.ctx = r,
	};

	return c;
}

static void rig_init_wbf(struct rig *r, const struct epd_engine_cfg *cfg, const struct wbf_blob *b)
{
	size_t n = epd_frame_words(&fixture_timing);
	int err = 0;

	memset(r, 0, sizeof(*r));
	r->frame = malloc(n * sizeof(u32));
	r->tmpl = malloc(n * sizeof(u32));
	epd_frame_template(&fixture_timing, r->tmpl);
	memcpy(r->frame, r->tmpl, n * sizeof(u32));
	r->e = epd_engine_create(cfg, b->data, b->size, &err);
	if (!r->e)
		abort();
	CHECK_EQ(err, 0);
	epd_engine_set_neon_merge(r->e, true);
}

static void rig_init_cfg(struct rig *r, const struct epd_engine_cfg *cfg)
{
	rig_init_wbf(r, cfg, fixture_wbf());
}

static void rig_init(struct rig *r)
{
	struct epd_engine_cfg c = base_cfg(r);

	rig_init_cfg(r, &c);
}

#define PLAIN_CUT	3

static void rig_init_plain_cut(struct rig *r, u8 cut)
{
	struct epd_engine_cfg c = base_cfg(r);

	c.tables.cut = cut;
	rig_init_wbf(r, &c, fixture_plain_wbf());
}

static void rig_init_plain(struct rig *r)
{
	rig_init_plain_cut(r, PLAIN_CUT);
}

static int plain_frames(unsigned int slot)
{
	return (int)fixture_plain_frames(slot, 0) - (slot == 1 || slot == 6 ? PLAIN_CUT : 0);
}

static void rig_free(struct rig *r)
{
	epd_engine_destroy(r->e);
	free(r->frame);
	free(r->tmpl);
}

static u8 drive_at(const struct rig *r, u32 x, u32 y)
{
	const struct epd_timing *t = &fixture_timing;
	u32 w = r->frame[epd_data_start(t) + (size_t)y * epd_lt(t) + x / 8];

	return (u8)(w >> (14 - 2 * (x % 8)) & 3);
}

static int submit(struct rig *r, u16 left, u16 top, u16 w, u16 h, int mode, bool full, u32 marker)
{
	struct epd_update u = { .top = top, .left = left, .width = w, .height = h, .mode = mode,
				.full = full, .marker = marker };

	return epd_engine_submit(r->e, &u, r->grey, W);
}

static void fill(struct rig *r, u8 level);
static int run(struct rig *r);

static int submit_repeat(struct rig *r, u16 left, u16 top, u16 w, u16 h, int mode, u32 marker)
{
	struct epd_update u = { .top = top, .left = left, .width = w, .height = h, .mode = mode,
				.full = true, .repeat = true, .marker = marker };

	return epd_engine_submit(r->e, &u, r->grey, W);
}

static bool shows(struct rig *r, u8 level)
{
	u8 keep[W * H];
	int ndone = r->ndone;
	bool same;

	memcpy(keep, r->grey, sizeof(keep));
	fill(r, level);
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, false, 8000), 0);
	same = !epd_engine_busy(r->e);
	run(r);
	memcpy(r->grey, keep, sizeof(keep));
	r->ndone = ndone;
	return same;
}

static int run(struct rig *r)
{
	int n = 0;

	while (epd_engine_tick(r->e, r->frame) == 1 && n < 10000)
		n++;
	return n;
}

static void fill(struct rig *r, u8 level)
{
	memset(r->grey, level << 4 | 0x7, sizeof(r->grey));
}

static void pattern(struct rig *r, u32 seed)
{
	u32 i;

	for (i = 0; i < W * H; i++)
		r->grey[i] = (u8)((i * 5 + i / W * 3 + seed) % 16 << 4);
}

static void settle(struct rig *r, u8 level)
{
	fill(r, level);
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 9000), 0);
	run(r);
	r->ndone = 0;
}

TEST(engine_create_rejects_unusable_input)
{
	static const u8 bounds[] = { 0, 50 };
	struct wbf_spec s = fixture_spec;
	struct epd_timing odd = fixture_timing;
	const struct wbf_blob *b = fixture_wbf();
	struct epd_engine_cfg c = { .timing = &fixture_timing };
	struct wbf_blob b16;
	u8 junk[64] = { 0 };
	int err = 0;

	CHECK(!epd_engine_create(&c, junk, sizeof(junk), &err));
	CHECK_EQ(err, -EINVAL);

	s.lut_fmt = 0;
	s.n_temps = 1;
	s.temp_bounds = bounds;
	wbf_build(&s, &b16);
	err = 0;
	CHECK(!epd_engine_create(&c, b16.data, b16.size, &err));
	CHECK_EQ(err, -EINVAL);
	free(b16.data);

	odd.width = 44;
	c.timing = &odd;
	err = 0;
	CHECK(!epd_engine_create(&c, b->data, b->size, &err));
	CHECK_EQ(err, -EINVAL);
}

TEST(engine_full_update_drives_every_pixel_from_black)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(2, 0);

	rig_init(&r);
	pattern(&r, 1);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 0);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 7), 0);
	CHECK(epd_engine_busy(r.e));
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 fixture_drive(2, 0, (unsigned int)f, 2u * (r.grey[y * W + x] >> 4), 0));
		CHECK_EQ(r.ndone, f == n - 1);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 0);
	CHECK_EQ(r.done[0], 7);
	rig_free(&r);
}

TEST(engine_tick_keeps_control_bits_and_blanks_idle_pixels)
{
	struct rig r;
	size_t n = epd_frame_words(&fixture_timing), i;
	u32 x, y;

	rig_init(&r);
	for (i = 0; i < n; i++)
		r.frame[i] |= 0xffff;
	fill(&r, 5);
	CHECK_EQ(submit(&r, 8, 2, 16, 2, GC16, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	for (i = 0; i < n; i++)
		CHECK_EQ(r.frame[i] & ~0xffffu, r.tmpl[i]);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++) {
			bool in = x >= 8 && x < 24 && y >= 2 && y < 4;

			CHECK_EQ(drive_at(&r, x, y), in ? fixture_drive(2, 0, 0, 10, 0) : 0);
		}
	rig_free(&r);
}

TEST(engine_swap_packs_the_data_bytes_swapped)
{
	size_t n = epd_frame_words(&fixture_timing), i;
	struct rig a, b;
	int k;

	rig_init(&a);
	rig_init(&b);
	epd_engine_set_swap(b.e, true);
	pattern(&a, 3);
	pattern(&b, 3);
	CHECK_EQ(submit(&a, 3, 1, 40, 4, GC16, true, 1), 0);
	CHECK_EQ(submit(&b, 3, 1, 40, 4, GC16, true, 1), 0);
	for (k = 0; k < 3; k++) {
		bool differ = false;

		CHECK_EQ(epd_engine_tick(a.e, a.frame), 1);
		CHECK_EQ(epd_engine_tick(b.e, b.frame), 1);
		for (i = 0; i < n; i++) {
			u32 w = a.frame[i];

			CHECK_EQ(b.frame[i], (w & 0xffff0000u) | (w & 0xff) << 8 | (w >> 8 & 0xff));
			differ |= b.frame[i] != w;
		}
		CHECK(differ);
	}
	rig_free(&a);
	rig_free(&b);
}

/*
 * b ticks into one buffer and rewrites only the rows with data; a takes turns with a second buffer, so that each
 * tick rewrites every row: both must pack the same frames
 */
static void dirty_rows_step(struct rig *a, struct rig *b, int ticks)
{
	size_t n = epd_frame_words(&fixture_timing);
	const u8 *rows;
	u32 x, y;
	int k;

	for (k = 0; k < ticks; k++) {
		u32 *other = a->tmpl;
		int busy;

		a->tmpl = a->frame;
		a->frame = other;
		busy = epd_engine_tick(a->e, a->frame);
		CHECK_EQ(epd_engine_tick(b->e, b->frame), busy);
		if (busy)
			CHECK_MEM(b->frame, a->frame, n * sizeof(u32));
		rows = epd_engine_rows(b->e);
		for (y = 0; busy && y < H; y++)
			for (x = 0; x < W; x++)
				CHECK(rows[y] || !drive_at(b, x, y));
	}
}

static void dirty_rows_submit(struct rig *a, struct rig *b, u16 top, u16 h, int mode, u8 level)
{
	fill(a, level);
	fill(b, level);
	CHECK_EQ(submit(a, 5, top, 30, h, mode, true, 1), 0);
	CHECK_EQ(submit(b, 5, top, 30, h, mode, true, 1), 0);
}

TEST(engine_dirty_rows_packs_the_same_frames)
{
	struct rig a, b;

	rig_init(&a);
	rig_init(&b);
	dirty_rows_submit(&a, &b, 0, 2, GC16, 9);
	dirty_rows_step(&a, &b, 2);
	dirty_rows_submit(&a, &b, 4, 2, DU, 15);
	dirty_rows_step(&a, &b, 40);
	CHECK(!epd_engine_busy(b.e));
	dirty_rows_submit(&a, &b, 3, 1, GC16, 2);
	dirty_rows_step(&a, &b, 1);
	CHECK_MEM(epd_engine_rows(b.e), ((const u8[H]){ [3] = 1 }), H);
	dirty_rows_step(&a, &b, 40);
	rig_free(&a);
	rig_free(&b);
}

TEST(engine_dirty_rows_rewrites_a_new_buffer_whole)
{
	size_t n = epd_frame_words(&fixture_timing), i;
	struct rig a, b;
	u32 *other = malloc(n * sizeof(u32)), *keep;

	rig_init(&a);
	rig_init(&b);
	dirty_rows_submit(&a, &b, 1, 2, GC16, 9);
	dirty_rows_step(&a, &b, 1);
	for (i = 0; i < n; i++)
		other[i] = b.tmpl[i] | 0x5a5a;
	keep = b.frame;
	b.frame = other;
	CHECK_EQ(epd_engine_tick(a.e, a.frame), 1);
	CHECK_EQ(epd_engine_tick(b.e, b.frame), 1);
	for (i = 0; i < H; i++) {
		size_t at = epd_data_start(&fixture_timing) + i * epd_lt(&fixture_timing);

		CHECK_MEM(b.frame + at, a.frame + at, W / 8 * sizeof(u32));
	}
	b.frame = keep;
	free(other);
	rig_free(&a);
	rig_free(&b);
}

TEST(engine_partial_update_drives_changed_pixels_only)
{
	struct rig r;
	u8 before[W * H];
	u32 x, y;
	int f, n = (int)fixture_frames(1, 0);

	rig_init(&r);
	pattern(&r, 3);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	run(&r);
	memcpy(before, r.grey, sizeof(before));
	for (x = 10; x < 20; x++)
		r.grey[2 * W + x] ^= 0x80;
	r.ndone = 0;
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				bool changed = y == 2 && x >= 10 && x < 20;
				u8 want = changed ? fixture_drive(1, 0, (unsigned int)f,
								  2u * (r.grey[y * W + x] >> 4),
								  2u * (before[y * W + x] >> 4)) : 0;

				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_partial_update_without_change_completes_at_once)
{
	struct rig r;

	rig_init(&r);
	settle(&r, 9);
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, false, 5), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 5);
	rig_free(&r);
}

TEST(engine_full_update_redrives_unchanged_pixels)
{
	struct rig r;

	rig_init(&r);
	settle(&r, 9);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, DU, true, 5), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 3, 0), fixture_drive(1, 0, 0, 18, 18));
	CHECK_EQ(run(&r), (int)fixture_frames(1, 0) - 1);
	rig_free(&r);
}

TEST(engine_overlapping_update_waits_for_the_pixels)
{
	struct rig r;
	int na = (int)fixture_frames(2, 0), nb = (int)fixture_frames(1, 0), f;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, 24, H, GC16, true, 1), 0);
	fill(&r, 4);
	CHECK_EQ(submit(&r, 16, 0, 24, H, DU, true, 2), 0);
	for (f = 0; f < na; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 20, 1), fixture_drive(2, 0, (unsigned int)f, 24, 0));
		CHECK_EQ(drive_at(&r, 30, 1), f < nb ? fixture_drive(1, 0, (unsigned int)f, 8, 0) : 0);
	}
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 1);
	for (f = 0; f < nb; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 20, 1), fixture_drive(1, 0, (unsigned int)f, 8, 24));
		CHECK_EQ(drive_at(&r, 30, 1), 0);
		CHECK_EQ(drive_at(&r, 4, 1), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[1], 2);
	rig_free(&r);
}

TEST(engine_disjoint_updates_run_together)
{
	struct rig r;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, 16, H, GC16, true, 1), 0);
	CHECK_EQ(submit(&r, 32, 0, 16, H, DU, true, 2), 0);
	CHECK_EQ(run(&r), (int)fixture_frames(2, 0));
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[0], 2);
	CHECK_EQ(r.done[1], 1);
	rig_free(&r);
}

TEST(engine_runs_out_of_luts_then_catches_up)
{
	struct rig r;
	u32 i;
	int n = (int)fixture_frames(1, 0);

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 15);
	for (i = 0; i < EPD_NLUTS + 3; i++)
		CHECK_EQ(submit(&r, (u16)(i % W), (u16)(i / W), 1, 1, DU, true, 100 + i), 0);
	CHECK_EQ(run(&r), 2 * n);
	CHECK_EQ(r.ndone, EPD_NLUTS + 3);
	for (i = 0; i < EPD_NLUTS + 3; i++)
		CHECK_EQ(r.done[i], 100 + i);
	rig_free(&r);
}

static int supersede_run(struct rig *r)
{
	rig_init(r);
	settle(r, 0);
	fill(r, 12);
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 1), 0);
	fill(r, 4);
	CHECK_EQ(submit(r, 8, 1, 16, 2, DU, true, 2), 0);
	fill(r, 9);
	CHECK_EQ(submit(r, 8, 1, 16, 2, DU, true, 3), 0);
	return r->ndone;
}

TEST(engine_supersede_drops_covered_waiter)
{
	struct rig r;
	int na = (int)fixture_frames(2, 0), nb = (int)fixture_frames(1, 0), f;

	CHECK_EQ(supersede_run(&r), 1);
	CHECK_EQ(r.done[0], 2);
	for (f = 0; f < na; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 10, 1), fixture_drive(1, 0, 0, 18, 24));
	CHECK_EQ(run(&r), nb - 1);
	CHECK_EQ(r.ndone, 3);
	CHECK_EQ(r.done[2], 3);
	rig_free(&r);
}

TEST(engine_supersede_trims_partly_covered_waiter)
{
	struct rig r;
	int na = (int)fixture_frames(2, 0), nb = (int)fixture_frames(1, 0), f;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	fill(&r, 4);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, DU, true, 2), 0);
	fill(&r, 9);
	CHECK_EQ(submit(&r, 16, 1, 16, 2, DU, true, 3), 0);
	CHECK_EQ(r.ndone, 0);
	for (f = 0; f <= na; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 10, 1), fixture_drive(1, 0, 0, 8, 24));
	CHECK_EQ(drive_at(&r, 20, 1), fixture_drive(1, 0, 0, 18, 24));
	CHECK_EQ(drive_at(&r, 28, 1), fixture_drive(1, 0, 0, 18, 24));
	CHECK_EQ(run(&r), nb - 1);
	CHECK_EQ(r.ndone, 3);
	rig_free(&r);
}

TEST(engine_supersede_ignores_other_modes)
{
	struct rig r;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, DU, true, 2), 0);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, A2, true, 3), 0);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, DU, false, 4), 0);
	CHECK_EQ(r.ndone, 0);
	run(&r);
	CHECK_EQ(r.ndone, 4);
	rig_free(&r);
}

TEST(engine_temperature_selects_the_table)
{
	struct rig r;

	rig_init(&r);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 0));
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 25000), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 1));
	fill(&r, 6);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, GC16, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(2, 1, 0, 12, 0));
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 45000), 0);
	CHECK_EQ(run(&r), (int)fixture_frames(2, 1) - 1);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 2));
	rig_free(&r);
}

TEST(engine_temperature_holds_the_table_near_a_bound)
{
	struct rig r;
	int lo, hi;

	rig_init(&r);
	epd_engine_temp_range(r.e, &lo, &hi);
	CHECK_EQ(lo, 0);
	CHECK_EQ(hi, 20);
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 20500), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 0));
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 21000), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 1));
	epd_engine_temp_range(r.e, &lo, &hi);
	CHECK_EQ(lo, 20);
	CHECK_EQ(hi, 30);
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 19500), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 1));
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 18000), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 0));
	rig_free(&r);
}

TEST(engine_cut_shortens_a2_and_du)
{
	struct rig r;
	struct epd_engine_cfg c = base_cfg(&r);
	int n = (int)fixture_frames(6, 0), f;

	rig_init_cfg(&r, &c);
	CHECK_EQ(epd_engine_mode_frames(r.e, A2, true), n);
	CHECK_EQ(epd_engine_set_cut(r.e, -1), -EINVAL);
	CHECK_EQ(epd_engine_set_cut(r.e, 256), -EINVAL);
	CHECK_EQ(epd_engine_set_cut(r.e, 2), 0);
	CHECK_EQ(epd_engine_mode_frames(r.e, A2, true), n - 2);
	CHECK_EQ(epd_engine_mode_frames(r.e, DU, true), (int)fixture_frames(1, 0) - 2);
	CHECK_EQ(epd_engine_mode_frames(r.e, GC16, true), (int)fixture_frames(2, 0));
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, A2, true, 1), 0);
	for (f = 0; f < n - 2; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 0, 0), f == n - 3 ? 0 : fixture_drive(6, 0, (unsigned int)f, 30, 0));
	}
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

TEST(engine_submit_rejects_bad_requests)
{
	struct rig r;

	rig_init(&r);
	CHECK_EQ(submit(&r, 0, 0, W + 1, 1, GC16, true, 1), -EINVAL);
	CHECK_EQ(submit(&r, W - 7, 0, 8, 1, GC16, true, 1), -EINVAL);
	CHECK_EQ(submit(&r, 0, H, 8, 1, GC16, true, 1), -EINVAL);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, 3, true, 1), -EINVAL);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, 17, true, 1), -EINVAL);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, -1, true, 1), -EINVAL);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 0);
	rig_free(&r);
}

TEST(engine_night_gc_drives_slot_8)
{
	struct rig r;

	rig_init(&r);
	CHECK(fixture_frames(8, 0) != fixture_frames(2, 0));
	CHECK_EQ(epd_engine_mode_frames(r.e, EPD_MODE_NIGHT_GC, true), (int)fixture_frames(8, 0));
	fill(&r, 6);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, EPD_MODE_NIGHT_GC, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(8, 0, 0, 12, 0));
	CHECK_EQ(run(&r), (int)fixture_frames(8, 0) - 1);
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_mode_14_is_built_in)
{
	static const u8 want[30] = { 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1,
				     2, 2, 2, 2, 2, 2, 2, 2, 0 };
	struct rig r;
	int f;

	rig_init(&r);
	fill(&r, 3);
	CHECK_EQ(epd_engine_mode_frames(r.e, 14, true), 30);
	CHECK_EQ(submit(&r, 0, 0, W, H, 14, true, 1), 0);
	for (f = 0; f < 30; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 17, 3), want[f]);
	}
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

TEST(engine_init_clear_from_one_white_row_runs_before_the_first_frame)
{
	const struct epd_update clear = { .width = W, .height = H, .mode = EPD_MODE_INIT, .full = true, .marker = 1 };
	int f, n_init = (int)fixture_frames(0, 0), n_gc = (int)fixture_frames(2, 0);
	u8 white_row[W];
	struct rig r;
	u32 x, y;

	memset(white_row, 0xff, sizeof(white_row));
	rig_init(&r);
	pattern(&r, 2);
	CHECK_EQ(epd_engine_mode_frames(r.e, EPD_MODE_INIT, true), n_init);
	CHECK_EQ(epd_engine_submit(r.e, &clear, white_row, 0), 0);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 2), 0);
	for (f = 0; f < n_init; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y), fixture_drive(0, 0, (unsigned int)f, 30, 0));
	}
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 1);
	for (f = 0; f < n_gc; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 fixture_drive(2, 0, (unsigned int)f, 2u * (r.grey[y * W + x] >> 4), 30));
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[1], 2);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			CHECK_EQ(epd_engine_level(r.e, x, y), r.grey[y * W + x] >> 4);
	rig_free(&r);
}

static void regal_scene(struct rig *r)
{
	u32 x, y;

	rig_init(r);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			r->grey[y * W + x] = x < 24 ? 0 : 0xf0;
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 9000), 0);
	run(r);
	r->ndone = 0;
}

TEST(engine_regal_pulses_white_next_to_a_changing_dark_pixel)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	regal_scene(&r);
	r.grey[2 * W + 23] = 0xf0;
	r.grey[3 * W + 23] = 0xf0;
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if (x == 23 && (y == 2 || y == 3))
					want = fixture_drive(4, 0, (unsigned int)f, 30, 0);
				else if (x == 24 && y >= 1 && y <= 4)
					want = fixture_drive(4, 0, (unsigned int)f, 31, 31);
				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_regal_leaves_edges_of_unchanged_pixels_alone)
{
	struct rig r;

	regal_scene(&r);
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 1), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, true, 2), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_regal_can_pulse_every_old_edge_like_stock)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	regal_scene(&r);
	epd_engine_set_aa_all(r.e, true);
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 x == 24 ? fixture_drive(4, 0, (unsigned int)f, 31, 31) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	epd_engine_set_aa_all(r.e, false);
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 2), 0);
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

TEST(engine_regal_edge_waits_with_its_pixel)
{
	struct rig r;
	u32 y;
	int f, ng = (int)fixture_frames(2, 0), n = (int)fixture_frames(4, 0);

	regal_scene(&r);
	CHECK_EQ(submit(&r, 24, 0, 8, H, GC16, true, 1), 0);
	for (y = 0; y < H; y++)
		r.grey[y * W + 23] = 0xf0;
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 2), 0);
	for (f = 0; f < ng; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 24, 2), fixture_drive(2, 0, (unsigned int)f, 30, 30));
		CHECK_EQ(drive_at(&r, 23, 2), f < n ? fixture_drive(4, 0, (unsigned int)f, 30, 0) : 0);
	}
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 24, 2), fixture_drive(4, 0, (unsigned int)f, 31, 31));
		CHECK_EQ(drive_at(&r, 25, 2), 0);
		CHECK_EQ(drive_at(&r, 23, 2), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

static void white_scene(struct rig *r)
{
	rig_init(r);
	epd_engine_set_regal_edges(r->e, true);
	memset(r->grey, 0xf0, sizeof(r->grey));
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 9000), 0);
	run(r);
	r->ndone = 0;
}

static bool near(u32 x, u32 y, u32 cx, u32 cy)
{
	return x + 1 >= cx && x <= cx + 1 && y + 1 >= cy && y <= cy + 1;
}

TEST(engine_regal_edges_pulse_around_new_dark_pixels)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	white_scene(&r);
	r.grey[2 * W + 10] = 0;
	CHECK_EQ(submit(&r, 10, 2, 1, 1, REGAL, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if (x == 10 && y == 2)
					want = fixture_drive(4, 0, (unsigned int)f, 0, 30);
				else if (near(x, y, 10, 2))
					want = fixture_drive(4, 0, (unsigned int)f, 31, 31);
				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	epd_engine_set_regal_edges(r.e, false);
	r.grey[2 * W + 20] = 0;
	CHECK_EQ(submit(&r, 20, 2, 1, 1, REGAL, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 x == 20 && y == 2 ? fixture_drive(4, 0, (unsigned int)f, 0, 30) : 0);
	}
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_regal_edges_pulse_only_where_an_edge_comes_or_goes)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	regal_scene(&r);
	epd_engine_set_regal_edges(r.e, true);
	r.grey[2 * W + 23] = 0xf0;
	r.grey[3 * W + 23] = 0xf0;
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y), x == 23 && (y == 2 || y == 3) ?
					 fixture_drive(4, 0, (unsigned int)f, 30, 0) : 0);
	}
	for (y = 0; y < H; y++) {
		r.grey[y * W + 22] = 0xf0;
		r.grey[y * W + 23] = 0xf0;
	}
	CHECK_EQ(submit(&r, 16, 0, 16, H, REGAL, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if (x == 22 || (x == 23 && y != 2 && y != 3))
					want = fixture_drive(4, 0, (unsigned int)f, 30, 0);
				else if (x == 23 || x == 24)
					want = fixture_drive(4, 0, (unsigned int)f, 31, 31);
				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_regal_edges_reach_past_the_update_and_stop_at_the_screen_edge)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	white_scene(&r);
	r.grey[0] = 0;
	r.grey[W * H - 1] = 0;
	CHECK_EQ(submit(&r, 0, 0, 1, 1, REGAL, false, 1), 0);
	CHECK_EQ(submit(&r, W - 1, H - 1, 1, 1, REGAL, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if ((x == 0 && y == 0) || (x == W - 1 && y == H - 1))
					want = fixture_drive(4, 0, (unsigned int)f, 0, 30);
				else if (near(x, y, 0, 0) || near(x, y, W - 1, H - 1))
					want = fixture_drive(4, 0, (unsigned int)f, 31, 31);
				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_regal_edges_count_neighbours_outside_the_update)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	white_scene(&r);
	r.grey[2 * W + 8] = 0;
	r.grey[2 * W + 12] = 0;
	r.grey[0 * W + 10] = 0;
	r.grey[4 * W + 10] = 0;
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, false, 1), 0);
	run(&r);
	r.ndone = 0;
	r.grey[2 * W + 10] = 0;
	CHECK_EQ(submit(&r, 10, 2, 1, 1, REGAL, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 x == 10 && y == 2 ? fixture_drive(4, 0, (unsigned int)f, 0, 30) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_regal_edges_border_does_not_wait_for_pixels_it_leaves_alone)
{
	struct rig r;
	u32 y;
	int f, ng = (int)fixture_frames(2, 0), n = (int)fixture_frames(4, 0);

	CHECK(ng > n);
	white_scene(&r);
	r.grey[2 * W + 21] = 0;
	CHECK_EQ(submit(&r, 21, 2, 1, 1, GC16, false, 1), 0);
	r.grey[2 * W + 22] = 0;
	CHECK_EQ(submit(&r, 22, 2, 1, 1, REGAL, false, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 22, 2), fixture_drive(4, 0, (unsigned int)f, 0, 30));
		for (y = 1; y <= 3; y++) {
			CHECK_EQ(drive_at(&r, 23, y), fixture_drive(4, 0, (unsigned int)f, 31, 31));
			if (y != 2)
				CHECK_EQ(drive_at(&r, 21, y) | drive_at(&r, 22, y), 0);
		}
	}
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 2);
	run(&r);
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[1], 1);
	rig_free(&r);
}

TEST(engine_regal_edges_border_carries_its_changes)
{
	struct rig r;

	white_scene(&r);
	r.grey[2 * W + 10] = 0;
	r.grey[2 * W + 11] = 0;
	CHECK_EQ(submit(&r, 10, 2, 1, 1, REGAL, false, 1), 0);
	run(&r);
	CHECK_EQ(epd_engine_level(r.e, 11, 2), 0);
	CHECK_EQ(submit(&r, 11, 2, 1, 1, REGAL, false, 2), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_regal_edges_give_way_to_aa_all)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(4, 0);

	regal_scene(&r);
	epd_engine_set_regal_edges(r.e, true);
	epd_engine_set_aa_all(r.e, true);
	CHECK_EQ(submit(&r, 0, 0, W, H, REGAL, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y), x == 24 ? fixture_drive(4, 0, (unsigned int)f, 31, 31) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

static void night_scene(struct rig *r)
{
	u32 x, y;

	rig_init(r);
	epd_engine_set_night_edges(r->e, true);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			r->grey[y * W + x] = x < 24 ? 0xf0 : 0;
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 9000), 0);
	run(r);
	r->ndone = 0;
}

TEST(engine_night_regal_pulses_black_next_to_a_changing_light_pixel)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(9, 0);

	night_scene(&r);
	r.grey[2 * W + 23] = 0;
	r.grey[3 * W + 23] = 0;
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if (x == 23 && (y == 2 || y == 3))
					want = fixture_drive(9, 0, (unsigned int)f, 0, 30);
				else if (x == 24 && y >= 1 && y <= 4)
					want = fixture_drive(9, 0, (unsigned int)f, 1, 0);
				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_night_regal_edges_can_be_switched_off)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(9, 0);

	night_scene(&r);
	epd_engine_set_night_edges(r.e, false);
	r.grey[2 * W + 23] = 0;
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 x == 23 && y == 2 ? fixture_drive(9, 0, (unsigned int)f, 0, 30) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_night_regal_leaves_edges_of_unchanged_pixels_alone)
{
	struct rig r;

	night_scene(&r);
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, false, 1), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, true, 2), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_night_regal_can_pulse_every_old_edge)
{
	struct rig r;
	u32 x, y;
	int f, n = (int)fixture_frames(9, 0);

	night_scene(&r);
	epd_engine_set_aa_all(r.e, true);
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, false, 1), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				CHECK_EQ(drive_at(&r, x, y),
					 x == 24 ? fixture_drive(9, 0, (unsigned int)f, 1, 0) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_regal_tables_are_fixed_up)
{
	struct rig r;

	regal_scene(&r);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, REGAL, false, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(4, 0, 0, 30, 0));
	run(&r);
	fill(&r, 0);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, REGAL, true, 2), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(4, 0, 0, 0, 30));
	run(&r);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, REGAL, true, 3), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 3);
	rig_free(&r);
}

static void halo_init(struct rig *r, bool on)
{
	rig_init(r);
	epd_engine_set_gu_aa(r->e, on);
	memset(r->grey, 0xf0, sizeof(r->grey));
}

static void halo_settle(struct rig *r)
{
	CHECK_EQ(submit(r, 0, 0, W, H, GC16, true, 9000), 0);
	run(r);
	r->ndone = 0;
}

static bool next_to(u32 x, u32 y, u32 cx, u32 cy)
{
	return (x == cx && (y + 1 == cy || y == cy + 1)) || (y == cy && (x + 1 == cx || x == cx + 1));
}

static void halo_check(struct rig *r, int frames, u32 cx, u32 cy, bool halo)
{
	int f, nh = (int)fixture_frames(4, 0);
	u32 x, y;

	for (f = 0; f < frames; f++) {
		CHECK_EQ(epd_engine_tick(r->e, r->frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				u8 want = 0;

				if (x == cx && y == cy)
					want = fixture_drive(2, 0, (unsigned int)f, 30, 0);
				else if (halo && next_to(x, y, cx, cy) && f < nh)
					want = fixture_drive(4, 0, (unsigned int)f, 31, 31);
				CHECK_EQ(drive_at(r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r->e));
}

TEST(engine_gc16_halo_pulses_the_white_neighbours_of_a_pixel_turning_white)
{
	struct rig r;
	u32 x, y;

	halo_init(&r, true);
	r.grey[2 * W + 20] = 0;
	halo_settle(&r);
	r.grey[2 * W + 20] = 0xf0;
	CHECK_EQ(submit(&r, 16, 0, 8, H, GC16, false, 1), 0);
	halo_check(&r, (int)fixture_frames(2, 0), 20, 2, true);
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 1);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			CHECK_EQ(epd_engine_level(r.e, x, y), 15);
	CHECK(shows(&r, 15));
	rig_free(&r);
}

TEST(engine_gc16_halo_is_off_unless_enabled)
{
	struct rig r;

	halo_init(&r, false);
	r.grey[2 * W + 20] = 0;
	halo_settle(&r);
	r.grey[2 * W + 20] = 0xf0;
	CHECK_EQ(submit(&r, 16, 0, 8, H, GC16, false, 1), 0);
	halo_check(&r, (int)fixture_frames(2, 0), 20, 2, false);
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_gc16_halo_reaches_past_the_update_and_stops_at_the_screen_edge)
{
	static const u32 at[2][2] = { { 0, 0 }, { W - 1, H - 1 } };
	struct rig r;
	int i;

	halo_init(&r, true);
	r.grey[0] = 0;
	r.grey[W * H - 1] = 0;
	halo_settle(&r);
	for (i = 0; i < 2; i++) {
		r.grey[at[i][1] * W + at[i][0]] = 0xf0;
		CHECK_EQ(submit(&r, (u16)at[i][0], (u16)at[i][1], 1, 1, GC16, false, (u32)i + 1), 0);
		halo_check(&r, (int)fixture_frames(2, 0), at[i][0], at[i][1], true);
	}
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_gc16_halo_leaves_busy_and_grey_neighbours_alone)
{
	struct rig r;
	int f, ng = (int)fixture_frames(2, 0), nh = (int)fixture_frames(4, 0), grey;
	u32 y;

	halo_init(&r, true);
	r.grey[2 * W + 20] = 0;
	r.grey[2 * W + 21] = 0x80;
	halo_settle(&r);
	grey = epd_engine_level(r.e, 21, 2);
	CHECK(grey != 15);
	CHECK_EQ(submit(&r, 19, 0, 1, H, GC16, true, 1), 0);
	r.grey[2 * W + 20] = 0xf0;
	CHECK_EQ(submit(&r, 20, 0, 4, H, GC16, false, 2), 0);
	r.grey[2 * W + 21] = 0;
	CHECK_EQ(submit(&r, 21, 2, 1, 1, GC16, false, 3), 0);
	for (f = 0; f < ng; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			CHECK_EQ(drive_at(&r, 19, y), fixture_drive(2, 0, (unsigned int)f, 30, 30));
		CHECK_EQ(drive_at(&r, 20, 2), fixture_drive(2, 0, (unsigned int)f, 30, 0));
		CHECK_EQ(drive_at(&r, 21, 2), fixture_drive(2, 0, (unsigned int)f, 0, 2 * (unsigned int)grey));
		CHECK_EQ(drive_at(&r, 20, 1), f < nh ? fixture_drive(4, 0, (unsigned int)f, 31, 31) : 0);
		CHECK_EQ(drive_at(&r, 20, 3), f < nh ? fixture_drive(4, 0, (unsigned int)f, 31, 31) : 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 3);
	CHECK_EQ(epd_engine_level(r.e, 21, 2), 0);
	rig_free(&r);
}

TEST(engine_gc16_halo_only_follows_partial_gc16_pixels_turning_white)
{
	struct rig r;
	u32 x, y, k;

	for (k = 0; k < 3; k++) {
		halo_init(&r, true);
		if (k < 2)
			r.grey[2 * W + 20] = 0;
		halo_settle(&r);
		r.grey[2 * W + 20] = k < 2 ? 0xf0 : 0;
		CHECK_EQ(submit(&r, 20, 2, 1, 1, k == 1 ? DU : GC16, k == 0, 1), 0);
		CHECK(k == 1 || epd_engine_busy(r.e));
		while (epd_engine_tick(r.e, r.frame) == 1) {
			for (y = 0; y < H; y++)
				for (x = 0; x < W; x++)
					if (x != 20 || y != 2)
						CHECK_EQ(drive_at(&r, x, y), 0);
		}
		CHECK(!epd_engine_busy(r.e));
		CHECK_EQ(r.ndone, 1);
		rig_free(&r);
	}
}

TEST(engine_mode_0_uses_slot_0)
{
	struct rig r;

	rig_init(&r);
	fill(&r, 15);
	CHECK_EQ(epd_engine_mode_frames(r.e, 0, true), (int)fixture_frames(0, 0));
	CHECK_EQ(submit(&r, 0, 0, 8, 1, 0, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(0, 0, 0, 30, 0));
	rig_free(&r);
}

TEST(engine_single_frame_mode)
{
	struct rig r;

	rig_init(&r);
	fill(&r, 15);
	CHECK_EQ(epd_engine_mode_frames(r.e, 16, true), 1);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, 16, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 0, 0), fixture_drive(10, 0, 0, 30, 0));
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	rig_free(&r);
}

TEST(engine_rejects_modes_the_waveform_lacks)
{
	static const u8 bounds[] = { 0, 50 };
	struct wbf_spec s = fixture_spec;
	struct epd_engine_cfg c = { .timing = &fixture_timing };
	struct epd_update u = { .width = 8, .height = 1, .mode = A2, .full = true };
	u8 grey[W * H] = { 0 };
	struct epd_engine *e;
	struct wbf_blob b;
	int err = 0;

	s.n_modes = 6;
	s.n_temps = 1;
	s.temp_bounds = bounds;
	wbf_build(&s, &b);
	e = epd_engine_create(&c, b.data, b.size, &err);
	if (!e)
		abort();
	CHECK_EQ(epd_engine_submit(e, &u, grey, W), -EINVAL);
	CHECK_EQ(epd_engine_mode_frames(e, A2, true), -EINVAL);
	u.mode = REGAL;
	CHECK_EQ(epd_engine_submit(e, &u, grey, W), 0);
	CHECK_EQ(epd_engine_set_cut(e, 0), 0);
	CHECK_EQ(epd_engine_set_cut(e, 255), 0);
	epd_engine_destroy(e);
	free(b.data);
}

TEST(engine_markers_complete_in_submit_order)
{
	struct rig r;
	int f;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, DU, true, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(submit(&r, 16, 0, 8, 1, GC16, true, 2), 0);
	for (f = 0; f < 2; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(submit(&r, 32, 0, 8, 1, DU, true, 3), 0);
	for (f = 0; f < 3; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 3);
	CHECK_EQ(r.done[1], 2);
	CHECK_EQ(r.done[2], 3);
	rig_free(&r);
}

TEST(engine_tick_keeps_the_frame_when_a_waiting_update_is_dropped)
{
	struct rig r;
	int f, n = (int)fixture_frames(2, 0);

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	CHECK_EQ(submit(&r, 0, 0, 8, 1, 15, true, 2), 0);
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 45000), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 40, 3), fixture_drive(2, 0, (unsigned int)f, 24, 0));
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[0], 1);
	CHECK_EQ(r.done[1], 2);
	rig_free(&r);
}

TEST(engine_destroy_releases_pending_work)
{
	struct rig r;

	rig_init(&r);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, true, 2), 0);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 3), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(epd_engine_set_temp_mc(r.e, 40000), 0);
	CHECK_EQ(epd_engine_set_cut(r.e, 1), 0);
	rig_free(&r);
	epd_engine_destroy(NULL);
}
TEST(engine_older_waiter_does_not_overwrite_newer_pixels)
{
	struct rig r;
	int f;

	rig_init(&r);
	settle(&r, 0);
	fill(&r, 9);
	CHECK_EQ(submit(&r, 0, 0, 24, H, DU, true, 1), 0);
	CHECK_EQ(submit(&r, 24, 0, 24, H, GC16, true, 2), 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, false, 3), 0);
	for (f = 0; f < (int)fixture_frames(1, 0); f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	fill(&r, 4);
	CHECK_EQ(submit(&r, 0, 0, 24, H, DU, true, 4), 0);
	run(&r);
	CHECK_EQ(r.ndone, 4);
	CHECK_EQ(r.done[3], 4);
	CHECK_EQ(submit(&r, 0, 0, 24, H, DU, false, 5), 0);
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

TEST(engine_update_without_drive_takes_no_lut)
{
	struct rig r;

	rig_init_plain(&r);
	settle(&r, 15);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, true, 1), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 2), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_two_level_waveform_gets_two_level_targets)
{
	struct rig r;

	rig_init_plain(&r);
	settle(&r, 15);
	fill(&r, 7);
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, false, 1), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 5, 2), 1);
	run(&r);
	CHECK(shows(&r, 0));
	fill(&r, 8);
	CHECK_EQ(submit(&r, 0, 0, W, H, DU, false, 2), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 5, 2), 2);
	run(&r);
	CHECK(shows(&r, 15));
	rig_free(&r);
}

TEST(engine_a2_uses_du_from_greys)
{
	struct rig r;
	u8 level;

	for (level = 1; level < 15; level++) {
		rig_init_plain(&r);
		settle(&r, level);
		fill(&r, level < 8 ? 15 : 0);
		CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 1), 0);
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 5, 2), level < 8 ? 2 : 1);
		CHECK_EQ(run(&r), plain_frames(1) - 1);
		CHECK(shows(&r, level < 8 ? 15 : 0));
		rig_free(&r);
	}
}

TEST(engine_unreachable_level_leaves_the_pixel)
{
	struct rig r;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 7);
	CHECK_EQ(submit(&r, 0, 0, W, H, NIGHT, false, 1), 0);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	CHECK(shows(&r, 0));
	rig_free(&r);
}

static void a2_passes(u8 from, const u8 *steps, size_t n)
{
	struct rig r;
	size_t i;

	rig_init_plain(&r);
	settle(&r, from);
	for (i = 0; i + 1 < n; i += 2) {
		fill(&r, steps[i]);
		CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 1), 0);
		CHECK_EQ(run(&r), plain_frames(6));
		CHECK_EQ(epd_engine_level(r.e, 5, 2), steps[i + 1]);
		CHECK_EQ(epd_engine_level(r.e, W - 1, H - 1), steps[i + 1]);
	}
	CHECK_EQ(epd_engine_level(r.e, W, 0), -EINVAL);
	CHECK_EQ(epd_engine_level(r.e, 0, H), -EINVAL);
	rig_free(&r);
}

TEST(engine_a2_pass_ends_at_stock_stage_level)
{
	static const u8 white[] = { 15, 12, 15, 13, 15, 14, 15, 15 };
	static const u8 black[] = { 0, 3, 0, 2, 0, 1, 0, 0 };
	static const u8 back1[] = { 0, 3, 15, 14, 0, 3 };
	static const u8 back2[] = { 0, 3, 0, 2, 15, 13, 0, 2 };
	static const u8 back3[] = { 0, 3, 0, 2, 0, 1, 15, 12, 0, 1 };

	a2_passes(0, white, ARRAY_LEN(white));
	a2_passes(15, black, ARRAY_LEN(black));
	a2_passes(15, back1, ARRAY_LEN(back1));
	a2_passes(15, back2, ARRAY_LEN(back2));
	a2_passes(15, back3, ARRAY_LEN(back3));
}

TEST(engine_stage_level_becomes_a_grey_once_an_update_accepts_it)
{
	struct rig r;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 1), 0);
	CHECK_EQ(run(&r), plain_frames(6));
	CHECK(shows(&r, 12));
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 3), 0);
	CHECK_EQ(run(&r), plain_frames(1));
	CHECK_EQ(epd_engine_level(r.e, 5, 2), 15);
	rig_free(&r);
}

TEST(engine_a2_repeat_runs_until_the_target)
{
	struct rig r;
	int n = plain_frames(6), f;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 5), 0);
	for (f = 0; f < 4 * n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 5, 2), f % n == n - 1 ? 0 : 2);
		CHECK_EQ(r.ndone, f >= n - 1);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK(shows(&r, 15));

	fill(&r, 0);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 6), 0);
	CHECK_EQ(run(&r), 4 * n);
	CHECK_EQ(r.ndone, 2);
	CHECK(shows(&r, 0));
	rig_free(&r);
}

TEST(engine_a2_repeat_covers_only_its_pixels)
{
	struct rig r;
	u32 x;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 12);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, true, 1), 0);
	run(&r);
	for (x = 0; x < 8; x++)
		r.grey[x] = 0;
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, false, 2), 0);
	run(&r);
	for (x = 0; x < 8; x++)
		r.grey[x] = 0xff;
	CHECK_EQ(submit_repeat(&r, 0, 0, 8, 1, A2, 3), 0);
	run(&r);
	for (x = 0; x < W; x++)
		r.grey[x] = x < 8 ? 0xf0 : 0xc0;
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, false, 4), 0);
	CHECK(!epd_engine_busy(r.e));
	rig_free(&r);
}

TEST(engine_newer_update_ends_a_repeat)
{
	struct rig r;
	int n = plain_frames(6), f;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 1), 0);
	for (f = 0; f < n; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	fill(&r, 0);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 5, 2), f == n - 1 ? 0 : 2);
	}
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 5, 2), f == n - 1 ? 0 : 1);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK(shows(&r, 2));
	rig_free(&r);
}

TEST(engine_unchanged_pixel_of_a_newer_update_ends_a_repeat)
{
	struct rig r;
	int n = plain_frames(6), f;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 1), 0);
	for (f = 0; f < n; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	fill(&r, 13);
	CHECK_EQ(submit(&r, 0, 0, W, H, GC16, false, 2), 0);
	for (f = 0; f < n; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK(shows(&r, 13));
	rig_free(&r);
}

TEST(engine_uncut_a2_is_one_complete_pass)
{
	struct rig r;

	rig_init_plain_cut(&r, 0);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 1), 0);
	CHECK_EQ(run(&r), (int)fixture_plain_frames(6, 0));
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(epd_engine_level(r.e, 5, 2), 15);
	fill(&r, 0);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, A2, 2), 0);
	CHECK_EQ(run(&r), (int)fixture_plain_frames(6, 0));
	CHECK_EQ(epd_engine_level(r.e, 5, 2), 0);
	rig_free(&r);
}

TEST(engine_repeat_only_applies_to_staged_waveforms)
{
	struct rig r;

	rig_init_plain(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit_repeat(&r, 0, 0, W, H, DU, 1), 0);
	CHECK_EQ(run(&r), plain_frames(1));
	CHECK(shows(&r, 15));
	rig_free(&r);
}

TEST(engine_last_a2_repeat_touches_up_the_neighbours)
{
	struct rig r;
	int n = plain_frames(6), f;
	u32 x, y;

	rig_init_plain(&r);
	settle(&r, 15);
	r.grey[2 * W + 10] = 0;
	CHECK_EQ(submit_repeat(&r, 10, 2, 1, 1, A2, 1), 0);
	for (f = 0; f < 4 * n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 10, 2), f % n == n - 1 ? 0 : 1);
		CHECK_EQ(drive_at(&r, 9, 2), 0);
		CHECK_EQ(drive_at(&r, 11, 3), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	r.grey[2 * W + 10] = 0xff;
	CHECK_EQ(submit_repeat(&r, 10, 2, 1, 1, A2, 2), 0);
	for (f = 0; f < 4 * n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				bool self = x == 10 && y == 2;
				bool near = x >= 9 && x <= 11 && y >= 1 && y <= 3 && !self;
				u8 want = f % n == n - 1 ? 0 : self || (near && f >= 3 * n) ? 2 : 0;

				CHECK_EQ(drive_at(&r, x, y), want);
			}
	}
	CHECK(!epd_engine_busy(r.e));
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			CHECK_EQ(epd_engine_level(r.e, x, y), 15);
	rig_free(&r);
}

TEST(engine_a2_touch_up_reaches_past_the_update_and_stops_at_the_screen_edge)
{
	struct rig r;
	int n = plain_frames(6), f;

	rig_init_plain(&r);
	settle(&r, 0);
	r.grey[0] = 0xff;
	r.grey[(H - 1) * W + W - 1] = 0xff;
	CHECK_EQ(submit_repeat(&r, 0, 0, 1, 1, A2, 1), 0);
	CHECK_EQ(submit_repeat(&r, W - 1, H - 1, 1, 1, A2, 2), 0);
	run(&r);
	r.grey[0] = 0;
	r.grey[(H - 1) * W + W - 1] = 0;
	CHECK_EQ(submit_repeat(&r, 0, 0, 1, 1, A2, 3), 0);
	CHECK_EQ(submit_repeat(&r, W - 1, H - 1, 1, 1, A2, 4), 0);
	for (f = 0; f < 4 * n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 1, 1), f >= 3 * n && f % n != n - 1 ? 1 : 0);
		CHECK_EQ(drive_at(&r, W - 2, H - 2), f >= 3 * n && f % n != n - 1 ? 1 : 0);
		CHECK_EQ(drive_at(&r, 2, 0), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 4);
	rig_free(&r);
}

static void rig_init_plain_defer(struct rig *r)
{
	struct epd_engine_cfg c = base_cfg(r);

	c.tables.cut = PLAIN_CUT;
	rig_init_wbf(r, &c, fixture_plain_wbf());
	epd_engine_set_defer_a2(r->e, true);
}

static int defer_overlap_run(bool on, struct rig *r)
{
	int n = plain_frames(6), f, early = 0;

	rig_init_plain(r);
	epd_engine_set_defer_a2(r->e, on);
	settle(r, 0);
	fill(r, 15);
	CHECK_EQ(submit(r, 0, 0, 24, H, A2, true, 1), 0);
	CHECK_EQ(submit(r, 16, 0, 24, H, A2, true, 2), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r->e, r->frame), 1);
		CHECK_EQ(drive_at(r, 5, 1), f == n - 1 ? 0 : 2);
		early += drive_at(r, 30, 1) != 0;
	}
	CHECK_EQ(r->ndone, 1);
	CHECK_EQ(r->done[0], 1);
	return early;
}

TEST(engine_defer_a2_holds_an_overlapping_a2_update_whole)
{
	struct rig r;
	int n = plain_frames(6), f;

	CHECK_EQ(defer_overlap_run(true, &r), 0);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 30, 1), f == n - 1 ? 0 : 2);
		CHECK_EQ(drive_at(&r, 5, 1), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 2);
	CHECK_EQ(r.done[1], 2);
	rig_free(&r);

	CHECK_EQ(defer_overlap_run(false, &r), n - 1);
	run(&r);
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

TEST(engine_defer_a2_drops_a_covered_waiter_before_it_runs)
{
	struct rig r;
	int n = plain_frames(6), f;

	rig_init_plain_defer(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, W, H, A2, true, 1), 0);
	fill(&r, 8);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, A2, true, 2), 0);
	CHECK_EQ(r.ndone, 0);
	fill(&r, 0);
	CHECK_EQ(submit(&r, 8, 1, 16, 2, A2, true, 3), 0);
	CHECK_EQ(r.ndone, 1);
	CHECK_EQ(r.done[0], 2);
	for (f = 0; f < n; f++)
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(r.ndone, 2);
	for (f = 0; f < n; f++) {
		CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
		CHECK_EQ(drive_at(&r, 10, 2), f == n - 1 ? 0 : 1);
		CHECK_EQ(drive_at(&r, 30, 2), 0);
	}
	CHECK(!epd_engine_busy(r.e));
	CHECK_EQ(r.ndone, 3);
	CHECK_EQ(r.done[2], 3);
	rig_free(&r);
}

TEST(engine_defer_a2_only_between_a2_updates)
{
	struct rig r;

	rig_init_plain_defer(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, 24, H, GC16, true, 1), 0);
	CHECK_EQ(submit(&r, 16, 0, 24, H, A2, true, 2), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 30, 1), 2);
	run(&r);
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);

	rig_init_plain_defer(&r);
	settle(&r, 0);
	fill(&r, 15);
	CHECK_EQ(submit(&r, 0, 0, 24, H, A2, true, 1), 0);
	CHECK_EQ(submit(&r, 16, 0, 24, H, GC16, true, 2), 0);
	CHECK_EQ(epd_engine_tick(r.e, r.frame), 1);
	CHECK_EQ(drive_at(&r, 30, 1), 2);
	run(&r);
	CHECK_EQ(r.ndone, 2);
	rig_free(&r);
}

#ifdef EPD_NEON
/* two engines on a panel of several 16-pixel blocks per row, one merging with NEON: every frame must match */
#define NW	144
#define NH	9

static const struct epd_timing neon_timing = {
	.width = NW, .height = NH,
	.lsl = 2, .lbl = 2, .lel = 2, .ldl = NW / 8,
	.fsl = 1, .fbl = 1, .fel = 2,
};

struct twin {
	struct epd_engine *e[2];
	u32 *frame[2];
	u32 done[2];
	u8 grey[NW * NH];
};

static void twin_done(void *ctx, u32 marker)
{
	u32 *sum = ctx;

	*sum = *sum * 31 + marker;
}

static void twin_init(struct twin *t, unsigned int *seed)
{
	bool plain = test_rand(seed) % 4 != 0, defer = test_rand(seed) & 1, aa_all = test_rand(seed) & 1;
	bool halo = test_rand(seed) & 1, night = test_rand(seed) & 1, edges = test_rand(seed) & 1;
	struct epd_engine_cfg c = {
		.timing = &neon_timing, .temp_c = 10, .marker_done = twin_done,
	};
	const struct wbf_blob *b = plain ? fixture_plain_wbf() : fixture_wbf();
	size_t n = epd_frame_words(&neon_timing);
	int i, err = 0;

	memset(t, 0, sizeof(*t));
	if (plain) {
		c.tables.cut = (u8)(test_rand(seed) % 4);
	}
	for (i = 0; i < 2; i++) {
		c.ctx = &t->done[i];
		t->frame[i] = malloc(n * sizeof(u32));
		epd_frame_template(&neon_timing, t->frame[i]);
		t->e[i] = epd_engine_create(&c, b->data, b->size, &err);
		if (!t->e[i])
			abort();
		epd_engine_set_defer_a2(t->e[i], defer);
		epd_engine_set_aa_all(t->e[i], aa_all);
		epd_engine_set_night_edges(t->e[i], night);
		epd_engine_set_regal_edges(t->e[i], edges);
		epd_engine_set_gu_aa(t->e[i], halo);
		epd_engine_set_neon_merge(t->e[i], i == 1);
	}
}

static void twin_free(struct twin *t)
{
	int i;

	for (i = 0; i < 2; i++) {
		epd_engine_destroy(t->e[i]);
		free(t->frame[i]);
	}
}

static void twin_draw(struct twin *t, unsigned int *seed)
{
	u32 style = test_rand(seed) % 5, i, run = 0;
	u8 level = 0;

	for (i = 0; i < NW * NH; i++) {
		if (!run) {
			run = style == 2 ? 1 + test_rand(seed) % 40 : 1;
			level = (u8)(style == 1 ? (test_rand(seed) & 1) * 15 : test_rand(seed) % 16);
		}
		run--;
		if (style == 3 && test_rand(seed) % 8)
			continue;
		if (style == 4)
			level = (u8)(test_rand(seed) % 5 ? 15 : test_rand(seed) % 16);
		t->grey[i] = (u8)((u32)level << 4 | (test_rand(seed) & 15));
	}
}

static bool twin_same(struct twin *t)
{
	size_t n = epd_frame_words(&neon_timing) * sizeof(u32);
	u32 x, y;

	if (memcmp(t->frame[0], t->frame[1], n) != 0 || t->done[0] != t->done[1] ||
	    epd_engine_busy(t->e[0]) != epd_engine_busy(t->e[1]))
		return false;
	for (y = 0; y < NH; y++)
		for (x = 0; x < NW; x++)
			if (epd_engine_level(t->e[0], x, y) != epd_engine_level(t->e[1], x, y))
				return false;
	return true;
}

TEST(engine_neon_merge_drives_the_same_frames)
{
	static const int modes[] = { GC16, GC16, DU, A2, A2, A2, REGAL, REGAL, NIGHT };
	unsigned int seed = 2026;
	int run_, step, i, k;

	for (run_ = 0; run_ < 400; run_++) {
		struct twin t;
		bool ok = true;

		twin_init(&t, &seed);
		for (step = 0; ok && step < 60; step++) {
			if (test_rand(&seed) % 3) {
				u16 w = (u16)(1 + test_rand(&seed) % NW), h = (u16)(1 + test_rand(&seed) % NH);
				struct epd_update u = {
					.left = (u16)(test_rand(&seed) % (NW - w + 1u)),
					.top = (u16)(test_rand(&seed) % (NH - h + 1u)),
					.width = w, .height = h,
					.mode = modes[test_rand(&seed) % ARRAY_LEN(modes)],
					.full = test_rand(&seed) & 1, .marker = (u32)(run_ * 100 + step),
				};

				if (test_rand(&seed) % 3 == 0) {
					u.left = 0;
					u.width = NW;
				}
				u.repeat = u.mode == A2 && test_rand(&seed) % 4;
				u.full |= u.repeat;
				twin_draw(&t, &seed);
				CHECK_EQ(epd_engine_submit(t.e[1], &u, t.grey, NW),
					 epd_engine_submit(t.e[0], &u, t.grey, NW));
			}
			for (k = (int)(test_rand(&seed) % 4); ok && k > 0; k--) {
				int busy = epd_engine_tick(t.e[0], t.frame[0]);

				CHECK_EQ(epd_engine_tick(t.e[1], t.frame[1]), busy);
				ok = twin_same(&t);
			}
		}
		for (i = 0; ok && i < 2000 && epd_engine_busy(t.e[0]); i++) {
			epd_engine_tick(t.e[0], t.frame[0]);
			epd_engine_tick(t.e[1], t.frame[1]);
			ok = twin_same(&t);
		}
		if (!ok)
			test_fail(__FILE__, __LINE__, "run %d: the engines differ by step %d", run_, step);
		twin_free(&t);
		if (!ok)
			break;
	}
}
#endif
