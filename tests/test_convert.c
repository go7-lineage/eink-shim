// SPDX-License-Identifier: GPL-2.0-only
#include <stdlib.h>
#include <string.h>

#include "epd_convert.h"
#include "epd_engine.h"
#include "epd_gamma.h"
#include "epd_neon.h"
#include "epd_row.h"
#include "epd_tables.h"
#include "test.h"

static void randomize(u8 *buf, size_t n, unsigned int seed)
{
	size_t i;

	for (i = 0; i < n; i++)
		buf[i] = (u8)test_rand(&seed);
}

TEST(convert_grey_formula)
{
	u8 src[3 * 40], dst[3 * 9], want;
	u32 x, y;
	int bgr;

	randomize(src, sizeof(src), 1);
	for (bgr = 0; bgr < 2; bgr++) {
		memset(dst, 0x11, sizeof(dst));
		epd_convert_update(src, 40, dst, 9, 0, 0, 7, 3, bgr, NULL, false);
		for (y = 0; y < 3; y++) {
			for (x = 0; x < 7; x++) {
				const u8 *p = src + y * 40 + 4 * x;
				u32 r = bgr ? p[2] : p[0], b = bgr ? p[0] : p[2];

				want = (u8)((77 * r + 151 * p[1] + 28 * b) >> 8);
				CHECK_EQ(dst[y * 9 + x], want);
			}
			CHECK_EQ(dst[y * 9 + 7], 0x11);
		}
	}
}

TEST(convert_grey_extremes)
{
	const u8 white[4] = { 255, 255, 255, 0 }, black[4] = { 0, 0, 0, 255 };
	u8 g = 0x11;

	epd_convert_update(white, 4, &g, 1, 0, 0, 1, 1, false, NULL, false);
	CHECK_EQ(g, 255);
	epd_convert_update(black, 4, &g, 1, 0, 0, 1, 1, false, NULL, false);
	CHECK_EQ(g, 0);
}

TEST(convert_gamma_maps_through_lut)
{
	u8 lut[256], buf[2 * 5] = { 0, 1, 2, 3, 99, 255, 254, 253, 252, 99 };
	int i;

	for (i = 0; i < 256; i++)
		lut[i] = (u8)(255 - i);
	epd_gamma(buf, 5, 4, 2, lut);
	CHECK_EQ(buf[0], 255);
	CHECK_EQ(buf[3], 252);
	CHECK_EQ(buf[4], 99);
	CHECK_EQ(buf[5], 0);
	CHECK_EQ(buf[8], 3);
	CHECK_EQ(buf[9], 99);
}

struct size {
	u32 w, h;
};

static const struct size sizes[] = { { 1, 1 }, { 3, 2 }, { 4, 5 }, { 17, 9 }, { 64, 33 } };

#define MAXW	64
#define MAXH	33

static unsigned int run_dither(int which, const struct size *s, bool *in_set, const u8 *set, size_t nset)
{
	static u8 buf[MAXH * (MAXW + 3)];
	static int err[3 * MAXW + 12];
	size_t stride = s->w + 3, i;
	u32 x, y;

	randomize(buf, sizeof(buf), 7 + s->w);
	memset(err, 0, sizeof(err));
	if (which)
		epd_dither_y1(buf, s->w, s->h, stride, err, 0x80, true);
	else
		epd_dither_y1(buf, s->w, s->h, stride, err, 0xff, false);
	*in_set = true;
	for (y = 0; y < s->h; y++)
		for (x = 0; x < s->w; x++) {
			bool ok = false;

			for (i = 0; i < nset; i++)
				ok |= buf[y * stride + x] == set[i];
			*in_set &= ok;
		}
	return test_hash(buf, s->h * stride);
}

static void check_dither(int which, const unsigned int *pins, const u8 *set, size_t nset)
{
	size_t i;

	for (i = 0; i < ARRAY_LEN(sizes); i++) {
		bool in_set;

		CHECK_EQ(run_dither(which, &sizes[i], &in_set, set, nset), pins[i]);
		CHECK(in_set);
	}
}

static const u8 two_level[] = { 0, 0xff };

TEST(convert_dither_y1_is_pinned)
{
	static const unsigned int pins[] = { 2540091573u, 571651678u, 2522218999u, 1461379099u, 4032501615u };

	check_dither(0, pins, two_level, sizeof(two_level));
}

TEST(convert_dither_y1_grey_white_is_pinned)
{
	static const unsigned int pins[] = { 2540091573u, 3406885724u, 3654732568u, 1404719409u, 1406573748u };

	check_dither(1, pins, two_level, sizeof(two_level));
}

TEST(convert_dither_keeps_solid_black_and_white)
{
	static u8 buf[8 * 8];
	static int err[3 * 8 + 12];
	u32 k;

	memset(buf, 0, sizeof(buf));
	CHECK_EQ(epd_dither(buf, 8, 8, 8, 0x2000, err), 1);
	for (k = 0; k < sizeof(buf); k++)
		CHECK_EQ(buf[k], 0);
	memset(buf, 0xff, sizeof(buf));
	CHECK_EQ(epd_dither(buf, 8, 8, 8, 0x2000, err), 1);
	for (k = 0; k < sizeof(buf); k++)
		CHECK(buf[k] >= 0xf0);
}

TEST(convert_dither_is_y1_only)
{
	static u8 a[16 * 16], b[16 * 16];
	static int err[3 * 16 + 12];

	randomize(a, sizeof(a), 3);
	memcpy(b, a, sizeof(b));
	CHECK_EQ(epd_dither(a, 16, 16, 16, 0x2000 | 0x4000 | 0x0800 | 0x0008, err), 1);
	memset(err, 0, sizeof(err));
	epd_dither_y1(b, 16, 16, 16, err, 0xff, false);
	CHECK_MEM(a, b, sizeof(a));

	CHECK_EQ(epd_dither(a, 16, 16, 16, 0x4000 | 0x0800 | 0x0008 | 0x1000, err), 0);
	CHECK_MEM(a, b, sizeof(a));
}

TEST(convert_ordered_dither_tiles_from_the_origin)
{
	static u8 full[40 * 24], part[40 * 24];
	u32 i, y;

	randomize(full, sizeof(full), 9);
	memcpy(part, full, sizeof(part));
	epd_dither_y1_mask(full, 40, 24, 40, 0, 0, 0);
	for (i = 0; i < sizeof(full); i++)
		CHECK(full[i] == 0 || full[i] == 0xff);
	epd_dither_y1_mask(part + 5 * 40 + 11, 21, 13, 40, 11, 5, 0);
	for (y = 5; y < 18; y++)
		CHECK_MEM(part + y * 40 + 11, full + y * 40 + 11, 21);
}

TEST(convert_blue_mask_uses_every_threshold_equally)
{
	int count[256] = { 0 }, i;

	for (i = 0; i < 64 * 64; i++)
		count[epd_blue64[i]]++;
	for (i = 0; i < 256; i++)
		CHECK_EQ(count[i], 16);
}

/* black pixels of a 128 x 128 field of one grey */
static u32 dither_black(u8 grey, u32 kind, u32 x0, u32 y0)
{
	static u8 buf[128 * 128];
	u32 i, n = 0;

	memset(buf, grey, sizeof(buf));
	epd_dither_y1_mask(buf, 128, 128, 128, x0, y0, kind);
	for (i = 0; i < sizeof(buf); i++)
		n += !buf[i];
	return n;
}

TEST(convert_every_dither_kind_keeps_the_ends_clean_and_darkens_evenly)
{
	static const u32 tones[4] = { 14, 60, 14, 200 };
	u32 kind, g;

	for (kind = 0; kind < 4; kind++) {
		u32 prev = 128 * 128, distinct = 0;

		for (g = 0; g < 256; g++) {
			u32 n = dither_black((u8)g, kind, 0, 0);

			CHECK(n <= prev);
			distinct += n != prev;
			if (g <= 0x0f)
				CHECK_EQ(n, 128 * 128);
			if (g >= 0xf0)
				CHECK_EQ(n, 0);
			/* never further from the grey than one of the 16 steps */
			CHECK((int)n * 255 / (128 * 128) <= 255 - (int)g + 20);
			CHECK((int)n * 255 / (128 * 128) >= 255 - (int)g - 20);
			prev = n;
		}
		CHECK(distinct >= tones[kind]);
	}
}

TEST(convert_every_dither_kind_is_fixed_to_the_screen)
{
	static u8 full[160 * 96], part[160 * 96];
	u32 kind, y;

	for (kind = 0; kind < 4; kind++) {
		randomize(full, sizeof(full), 60 + kind);
		memcpy(part, full, sizeof(full));
		epd_dither_y1_mask(full, 160, 96, 160, 0, 0, kind);
		epd_dither_y1_mask(part + 7 * 160 + 13, 131, 83, 160, 13, 7, kind);
		for (y = 7; y < 90; y++)
			CHECK_MEM(part + y * 160 + 13, full + y * 160 + 13, 131);
	}
}

TEST(convert_ordered_dither_coverage_follows_the_grey_level)
{
	int g, prev = 0, level_white[16] = { 0 };
	u8 tile[64];
	u32 y, i;

	for (g = 0; g < 256; g++) {
		int white = 0, level = g / 16;

		memset(tile, g, sizeof(tile));
		for (y = 0; y < 8; y++)
			epd_dither_y1_mask(tile + y * 8, 8, 1, 8, 0, y, 0);
		for (i = 0; i < 64; i++)
			white += tile[i] == 0xff;
		CHECK(white >= prev);
		if (g % 16 == 0)
			level_white[level] = white;
		CHECK_EQ(white, level_white[level]);
		CHECK(white * 255 / 64 <= level * 17 + 4 && white * 255 / 64 >= level * 17 - 8);
		prev = white;
	}
	CHECK_EQ(level_white[0], 0);
	CHECK_EQ(level_white[15], 64);
}

static void aa_reference(const u8 *lv, size_t stride, u32 w, u32 h, u8 *mark)
{
	u32 x, y;
	int dx, dy;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			bool dark = false;

			for (dy = -1; dy <= 1; dy++)
				for (dx = -1; dx <= 1; dx++) {
					int yy = (int)y + dy, xx = (int)x + dx;

					if (xx < 0 || xx >= (int)w)
						continue;
					yy = yy < 0 ? 0 : yy >= (int)h ? (int)h - 1 : yy;
					dark |= lv[(size_t)yy * stride + (size_t)xx] < 15;
				}
			mark[(size_t)y * w + x] = w >= 2 && h >= 2 && dark && lv[y * stride + x] == 15;
		}
}

static void aa_levels(u8 *lv, size_t n, unsigned int seed)
{
	size_t i;

	for (i = 0; i < n; i++)
		lv[i] = (u8)((test_rand(&seed) % 4 ? 0xf3 : test_rand(&seed)) >> 4);
}

TEST(convert_regal_aa_marks_white_next_to_dark)
{
	static const struct size aa_sizes[] = { { 1, 5 }, { 5, 1 }, { 2, 2 }, { 7, 3 }, { 16, 4 }, { 33, 6 } };
	static u8 lv[6 * 40], got[6 * 33 + 1], want[6 * 33 + 1];
	size_t i;

	for (i = 0; i < ARRAY_LEN(aa_sizes); i++) {
		u32 w = aa_sizes[i].w, h = aa_sizes[i].h;

		aa_levels(lv, sizeof(lv), 20 + (unsigned int)i);
		memset(got, 0xee, sizeof(got));
		epd_regal_aa_mark(lv, 40, w, h, got);
		aa_reference(lv, 40, w, h, want);
		CHECK_MEM(got, want, (size_t)w * h);
		CHECK_EQ(got[(size_t)w * h], 0xee);
	}
}

TEST(convert_regal_aa_mark_knows_pixels_that_are_neither)
{
	static const struct size aa_sizes[] = { { 2, 2 }, { 7, 3 }, { 16, 4 }, { 33, 6 } };
	static u8 lv[6 * 40], got[6 * 33], want[6 * 33];
	unsigned int seed = 31;
	size_t i, k;

	for (i = 0; i < ARRAY_LEN(aa_sizes); i++) {
		u32 w = aa_sizes[i].w, h = aa_sizes[i].h;

		for (k = 0; k < sizeof(lv); k++)
			lv[k] = test_rand(&seed) % 3 ? 15 : test_rand(&seed) % 2 ? 0 : 16;
		epd_regal_aa_mark(lv, 40, w, h, got);
		aa_reference(lv, 40, w, h, want);
		CHECK_MEM(got, want, (size_t)w * h);
#ifdef EPD_NEON
		memset(got, 0xee, sizeof(got));
		epd_regal_aa_mark_neon(lv, 40, w, h, got);
		CHECK_MEM(got, want, (size_t)w * h);
#endif
	}
	lv[0] = 16;
	lv[1] = 15;
	lv[40] = 16;
	lv[41] = 16;
	epd_regal_aa_mark(lv, 40, 2, 2, got);
	CHECK_EQ(got[1], 0);
	lv[41] = 0;
	epd_regal_aa_mark(lv, 40, 2, 2, got);
	CHECK_EQ(got[1], 1);
}

TEST(convert_edge_bits_say_dark_before_dark_after_or_white)
{
	CHECK_EQ(epd_edge_bits(15, 15), EPD_EDGE_WHITE);
	CHECK_EQ(epd_edge_bits(0, 15), EPD_EDGE_BEFORE);
	CHECK_EQ(epd_edge_bits(15, 14), EPD_EDGE_AFTER);
	CHECK_EQ(epd_edge_bits(3, 7), EPD_EDGE_BEFORE | EPD_EDGE_AFTER);
}

/* the rule spelt out: white before and after, a dark neighbour before or after but not both times */
static u8 edge_reference(const u8 *before, const u8 *after, size_t stride, u32 x, u32 y)
{
	bool had = false, has = false;
	int dx, dy;

	if (before[y * stride + x] != 15 || after[y * stride + x] != 15)
		return 0;
	for (dy = -1; dy <= 1; dy++)
		for (dx = -1; dx <= 1; dx++) {
			size_t q = (size_t)((int)y + dy) * stride + (size_t)((int)x + dx);

			had |= before[q] != 15;
			has |= after[q] != 15;
		}
	return had != has;
}

TEST(convert_regal_edge_mark_pulses_edges_that_come_and_go)
{
	static const struct size edge_sizes[] = { { 1, 1 }, { 1, 5 }, { 5, 1 }, { 15, 2 }, { 16, 3 }, { 17, 4 }, { 40, 6 } };
	static u8 before[8 * 42], after[8 * 42], bits[8 * 42], got[6 * 40 + 1], want[6 * 40];
	unsigned int seed = 77;
	size_t i, k;
	u32 x, y;

	for (i = 0; i < ARRAY_LEN(edge_sizes); i++) {
		u32 w = edge_sizes[i].w, h = edge_sizes[i].h, bw = w + 2;

		for (k = 0; k < (size_t)bw * (h + 2); k++) {
			before[k] = test_rand(&seed) % 5 ? 15 : (u8)(test_rand(&seed) % 15);
			after[k] = test_rand(&seed) % 3 ? before[k] : test_rand(&seed) % 2 ? 15 : (u8)(test_rand(&seed) % 15);
			bits[k] = epd_edge_bits(before[k], after[k]);
		}
		for (y = 0; y < h; y++)
			for (x = 0; x < w; x++)
				want[y * w + x] = edge_reference(before, after, bw, x + 1, y + 1);
		memset(got, 0xee, sizeof(got));
		epd_regal_edge_mark(bits + bw + 1, bw, w, h, got);
		CHECK_MEM(got, want, (size_t)w * h);
		CHECK_EQ(got[(size_t)w * h], 0xee);
#ifdef EPD_NEON
		memset(got, 0xee, sizeof(got));
		epd_regal_edge_mark_neon(bits + bw + 1, bw, w, h, got);
		CHECK_MEM(got, want, (size_t)w * h);
		CHECK_EQ(got[(size_t)w * h], 0xee);
#endif
	}
}

TEST(convert_update_stays_inside_the_rectangle)
{
	static u8 rgba[10 * 16 * 4], grey[10 * 16];
	u32 x, y;

	randomize(rgba, sizeof(rgba), 5);
	memset(grey, 0x5a, sizeof(grey));
	epd_convert_update(rgba, 16 * 4, grey, 16, 3, 2, 9, 5, false, NULL, false);
	for (y = 0; y < 10; y++)
		for (x = 0; x < 16; x++) {
			const u8 *p = rgba + (y * 16 + x) * 4;
			u8 want = (u8)((77 * p[0] + 151 * p[1] + 28 * p[2]) >> 8);
			bool in = x >= 3 && x < 12 && y >= 2 && y < 7;

			CHECK_EQ(grey[y * 16 + x], in ? want : 0x5a);
		}
}

TEST(convert_update_applies_gamma_to_every_grey)
{
	static u8 rgba[8 * 16 * 4], grey[8 * 16], want[8 * 16], lut[256];
	size_t i;

	for (i = 0; i < 256; i++)
		lut[i] = (u8)(255 - i);
	randomize(rgba, sizeof(rgba), 9);
	epd_convert_update(rgba, 16 * 4, grey, 16, 0, 0, 16, 8, true, lut, false);
	for (i = 0; i < sizeof(want); i++)
		want[i] = lut[(77 * rgba[4 * i + 2] + 151 * rgba[4 * i + 1] + 28 * rgba[4 * i]) >> 8];
	CHECK_MEM(grey, want, sizeof(grey));
}

TEST(quantize_update_picks_the_dither_by_flag)
{
	static u8 src[8 * 16], grey[8 * 16], want[8 * 16];
	static int err[3 * 16 + 12], err2[3 * 16 + 12];

	randomize(src, sizeof(src), 8);
	memcpy(grey, src, sizeof(src));
	memcpy(want, src, sizeof(src));
	CHECK(epd_quantize_update(grey, 16, 0, 0, 16, 8, 0x2000 | EPD_CONV_Y1_ORDERED, err));
	epd_dither_y1_mask(want, 16, 8, 16, 0, 0, 0);
	CHECK_MEM(grey, want, sizeof(grey));

	memcpy(grey, src, sizeof(src));
	memcpy(want, src, sizeof(src));
	CHECK(epd_quantize_update(grey, 16, 0, 0, 16, 8, 0x2000, err));
	epd_dither_y1(want, 16, 8, 16, err2, 0xff, false);
	CHECK_MEM(grey, want, sizeof(grey));

	memcpy(grey, src, sizeof(src));
	CHECK(!epd_quantize_update(grey, 16, 0, 0, 16, 8, EPD_CONV_Y1_ORDERED | 0x1000 | 0x4000, err));
	CHECK_MEM(grey, src, sizeof(grey));
}

TEST(quantize_update_stays_inside_the_rectangle)
{
	static const u32 flags[] = { 0x2000, 0x2000 | EPD_CONV_Y1_ORDERED };
	static u8 src[10 * 16], grey[10 * 16];
	static int err[3 * 16 + 12];
	size_t f;
	u32 x, y;

	randomize(src, sizeof(src), 12);
	for (f = 0; f < ARRAY_LEN(flags); f++) {
		memcpy(grey, src, sizeof(src));
		CHECK(epd_quantize_update(grey, 16, 3, 2, 9, 5, flags[f], err));
		for (y = 0; y < 10; y++)
			for (x = 0; x < 16; x++)
				if (x < 3 || x >= 12 || y < 2 || y >= 7)
					CHECK_EQ(grey[y * 16 + x], src[y * 16 + x]);
	}
}

TEST(quantize_ordered_y1_is_the_same_for_any_rectangle)
{
	static u8 src[24 * 40], whole[24 * 40], part[24 * 40];
	static int err[3 * 40 + 12];
	u32 x, y;

	randomize(src, sizeof(src), 13);
	memcpy(whole, src, sizeof(src));
	CHECK(epd_quantize_update(whole, 40, 0, 0, 40, 24, 0x2000 | EPD_CONV_Y1_ORDERED, err));
	memcpy(part, src, sizeof(src));
	CHECK(epd_quantize_update(part, 40, 5, 3, 21, 4, 0x2000 | EPD_CONV_Y1_ORDERED, err));
	CHECK(epd_quantize_update(part, 40, 17, 9, 23, 11, 0x2000 | EPD_CONV_Y1_ORDERED, err));
	for (y = 0; y < 24; y++)
		for (x = 0; x < 40; x++) {
			bool in = (x >= 5 && x < 26 && y >= 3 && y < 7) || (x >= 17 && y >= 9 && y < 20);

			CHECK_EQ(part[y * 40 + x], in ? whole[y * 40 + x] : src[y * 40 + x]);
		}
}

TEST(convert_dither16_is_the_division_it_stands_for)
{
	u32 g, d;

	for (g = 0; g < 256; g++)
		for (d = 0; d <= 16; d++)
			CHECK_EQ(epd_dither16((u8)g, (u8)d), g < 16 || g >= 240 ? g : (g + d) / 17 * 17);
}

TEST(convert_dither16_keeps_the_mean_grey_over_its_tile)
{
	static u8 d[64 * 64];
	u32 count[17] = { 0 }, g, i, y;

	for (y = 0; y < 64; y++)
		epd_dither16_row(d + y * 64, 0, y);
	for (i = 0; i < 64 * 64; i++) {
		CHECK(d[i] <= 16);
		count[d[i]]++;
	}
	for (i = 0; i <= 16; i++)
		CHECK(count[i] >= 225 && count[i] <= 260);
	for (g = 16; g < 240; g++) {
		u32 sum = 0, lo = g / 17, n_lo = 0;

		for (i = 0; i < 64 * 64; i++) {
			u8 v = epd_dither16((u8)g, d[i]);

			CHECK(v == lo * 17 || v == (lo + 1) * 17);
			n_lo += v == lo * 17;
			sum += v;
		}
		CHECK(sum / 4096.0 > g - 0.6 && sum / 4096.0 < g + 0.6);
		if (g % 17)
			CHECK(n_lo > 0 && n_lo < 4096);
		else
			CHECK_EQ(n_lo, 4096u);
	}
}

TEST(convert_dither16_is_fixed_to_the_screen_and_spares_the_ends)
{
	static u8 rgba[96 * 70 * 4], full[96 * 70], part[96 * 70], plain[96 * 70];
	u32 i, y;

	randomize(rgba, sizeof(rgba), 81);
	epd_convert_update(rgba, 96 * 4, full, 96, 0, 0, 96, 70, false, NULL, true);
	memset(part, 0x5a, sizeof(part));
	epd_convert_update(rgba, 96 * 4, part, 96, 13, 7, 70, 61, false, NULL, true);
	for (y = 7; y < 68; y++)
		CHECK_MEM(part + y * 96 + 13, full + y * 96 + 13, 70);
	epd_convert_update(rgba, 96 * 4, plain, 96, 0, 0, 96, 70, false, NULL, false);
	for (i = 0; i < sizeof(plain); i++) {
		if (plain[i] < 16 || plain[i] >= 240)
			CHECK_EQ(full[i], plain[i]);
		else
			CHECK_EQ(full[i] % 17, 0);
	}
}

TEST(convert_grey8_matches_rgba_of_the_same_grey)
{
	static u8 src[10 * 16], rgba[10 * 16 * 4], a[10 * 16], b[10 * 16], lut[256];
	size_t i;
	int g;

	randomize(src, sizeof(src), 11);
	for (i = 0; i < sizeof(src); i++)
		memset(rgba + 4 * i, src[i], 4);
	for (i = 0; i < 256; i++)
		lut[i] = (u8)(255 - i);
	for (g = 0; g < 4; g++) {
		memset(a, 0x5a, sizeof(a));
		memset(b, 0x5a, sizeof(b));
		epd_convert_update(rgba, 16 * 4, a, 16, 3, 2, 9, 5, false, g & 1 ? lut : NULL, g & 2);
		epd_convert_grey8(src, 16, b, 16, 3, 2, 9, 5, g & 1 ? lut : NULL, g & 2);
		CHECK_MEM(b, a, sizeof(a));
	}
}

#ifdef EPD_NEON
TEST(neon_threshold_matches_scalar)
{
	u8 a[200], b[200], t64[64];
	u32 i, w;

	for (i = 0; i < 64; i++)
		t64[i] = (u8)(i * 4 + 3);
	for (w = 0; w <= 200; w++) {
		randomize(a, sizeof(a), 30 + w);
		memcpy(b, a, sizeof(b));
		for (i = epd_threshold64_neon(a, w, t64); i < w; i++)
			a[i] = a[i] > t64[i & 63] ? 0xff : 0;
		for (i = 0; i < w; i++)
			b[i] = b[i] > t64[i & 63] ? 0xff : 0;
		CHECK_MEM(a, b, sizeof(a));
	}
}

TEST(neon_regal_aa_matches_scalar)
{
	static u8 lv[9 * 70], a[9 * 67], b[9 * 67];
	u32 w, h;

	for (h = 2; h <= 9; h += 7)
		for (w = 2; w <= 67; w++) {
			aa_levels(lv, sizeof(lv), 40 + w);
			memset(a, 0xee, sizeof(a));
			memset(b, 0xee, sizeof(b));
			epd_regal_aa_mark(lv, 70, w, h, a);
			epd_regal_aa_mark_neon(lv, 70, w, h, b);
			CHECK_MEM(b, a, sizeof(a));
		}
}

#define KN	96

static bool bit_of(const u8 *bits, u8 idx)
{
	return bits[idx >> 3] >> (idx & 7) & 1;
}

static void rand_bytes(u8 *p, size_t n, unsigned int *seed)
{
	size_t i;

	for (i = 0; i < n; i++)
		p[i] = (u8)test_rand(seed);
}

/* owners: mostly idle, runs of a LUT, now and then anything */
static void rand_owners(u8 *o, unsigned int *seed, u8 id)
{
	u32 i, run = 0, kind = test_rand(seed) % 4;
	u8 v = EPD_IDLE;

	for (i = 0; i < KN; i++) {
		if (!run) {
			run = 1 + test_rand(seed) % 30;
			v = test_rand(seed) % (kind + 1) ? EPD_IDLE : test_rand(seed) & 1 ? id : (u8)(test_rand(seed) % 128);
		}
		run--;
		o[i] = v;
	}
}

/* the 16 pixels at x as the engine merges them one by one; false if it has to do them itself */
static bool merge_model(struct epd_merge_row *m, u32 x)
{
	bool fb = !m->aa && m->drive_alt;
	u8 kind[16];
	u32 i;

	for (i = 0; i < 16; i++) {
		u8 s = m->state[x + i], cur = s >> 4, idx = (u8)(m->target[x + i] << 4 | cur);
		bool edge = m->aa && m->drive_alt && (m->mask[x + i] & EPD_MASK_EDGE);
		bool d = bit_of(edge ? m->drive_alt : m->drive, idx), alt = edge;

		kind[i] = 0;
		if (!m->mask[x + i])
			continue;
		if (m->owner[x + i] != EPD_IDLE || (m->want && m->want[x + i])) {
			kind[i] = 4;
			continue;
		}
		if (fb && bit_of(m->drive_alt, idx) &&
		    (!d || (m->staged && !(cur == 0 || cur == 15 || cur != (s & 15))))) {
			alt = true;
			d = true;
		}
		if (!d || (!m->full && !edge && cur == (m->target[x + i] & 15))) {
			kind[i] = 1;
			continue;
		}
		if ((alt ? m->lut_alt : m->lut) < 0)
			return false;
		kind[i] = alt ? 3 : 2;
	}
	for (i = 0; i < 16; i++) {
		u8 cur = m->state[x + i] >> 4;

		if (!kind[i])
			continue;
		if (kind[i] == 4) {
			u8 id = m->owner[x + i];

			if (id != EPD_IDLE)
				m->wait[id >> 6] |= 1ull << (id & 63);
			else
				m->wait_any = true;
			m->nb++;
			m->bx0 = x + i < m->bx0 ? x + i : m->bx0;
			m->bx1 = x + i + 1;
			continue;
		}
		m->mask[x + i] = 0;
		if (kind[i] == 1) {
			m->state[x + i] = (u8)(cur << 4 | cur);
			continue;
		}
		m->state[x + i] = (u8)(m->target[x + i] << 4 | cur);
		m->owner[x + i] = (u8)(kind[i] == 3 ? m->lut_alt : m->lut);
		if (kind[i] == 3) {
			m->n_alt++;
			m->ax0 = x + i < m->ax0 ? x + i : m->ax0;
			m->ax1 = x + i + 1;
		} else {
			m->n++;
			m->x0 = x + i < m->x0 ? x + i : m->x0;
			m->x1 = x + i + 1;
		}
	}
	return true;
}

TEST(neon_merge_row_matches_the_engine_rules)
{
	static u8 st[2][KN], ow[2][KN], mk[2][KN], tg[KN], want[KN], bits[2][32];
	unsigned int seed = 5;
	u32 i, k, n, x, stop;
	u64 wait[2][2];

	for (k = 0; k < 4000; k++) {
		struct epd_merge_row a = {
			.state = st[0], .owner = ow[0], .mask = mk[0], .target = tg, .drive = bits[0],
			.full = test_rand(&seed) & 1, .staged = test_rand(&seed) & 1,
			.lut = test_rand(&seed) % 8 ? 3 : -1, .lut_alt = test_rand(&seed) % 4 ? 5 : -1,
			.x0 = ~0u, .ax0 = ~0u, .bx0 = ~0u, .wait = wait[0],
			.want = test_rand(&seed) % 3 ? NULL : want,
		}, b;
		u32 mode = test_rand(&seed) % 3, dense = test_rand(&seed) % 3;

		a.drive_alt = mode ? bits[1] : NULL;
		a.aa = mode == 2;
		rand_bytes(st[0], KN, &seed);
		rand_bytes(bits[0], 64, &seed);
		rand_owners(ow[0], &seed, 9);
		for (i = 0; i < KN; i++) {
			tg[i] = (u8)(test_rand(&seed) % 16);
			if (k & 1)
				st[0][i] = (u8)((test_rand(&seed) % 3 ? tg[i] : st[0][i] >> 4) << 4 | (st[0][i] & 15));
			mk[0][i] = dense && test_rand(&seed) % (dense * 6) ? (u8)(1 | (test_rand(&seed) & 2)) :
				   (u8)(test_rand(&seed) % 5 ? 0 : test_rand(&seed));
			want[i] = test_rand(&seed) % 6 ? 0 : (u8)test_rand(&seed);
		}
		memset(wait, 0, sizeof(wait));
		memcpy(st[1], st[0], KN);
		memcpy(ow[1], ow[0], KN);
		memcpy(mk[1], mk[0], KN);
		b = a;
		b.state = st[1];
		b.owner = ow[1];
		b.mask = mk[1];
		b.wait = wait[1];
		n = 1 + test_rand(&seed) % KN;
		x = test_rand(&seed) % 4 ? 0 : test_rand(&seed) % n;
		for (stop = x; stop + 16 <= n && merge_model(&a, stop); stop += 16)
			;
		CHECK_EQ(epd_merge_row_neon(&b, x, n), stop);
		CHECK_MEM(st[1], st[0], KN);
		CHECK_MEM(ow[1], ow[0], KN);
		CHECK_MEM(mk[1], mk[0], KN);
		CHECK_EQ(b.n, a.n);
		CHECK_EQ(b.n_alt, a.n_alt);
		CHECK_EQ(b.nb, a.nb);
		CHECK_EQ(b.wait_any, a.wait_any);
		CHECK_MEM(wait[1], wait[0], sizeof(wait[0]));
		if (a.nb) {
			CHECK_EQ(b.bx0, a.bx0);
			CHECK_EQ(b.bx1, a.bx1);
		}
		if (a.n) {
			CHECK_EQ(b.x0, a.x0);
			CHECK_EQ(b.x1, a.x1);
		}
		if (a.n_alt) {
			CHECK_EQ(b.ax0, a.ax0);
			CHECK_EQ(b.ax1, a.ax1);
		}
	}
}

TEST(neon_release_row_matches_the_engine_rules)
{
	static u8 st[2][KN], ow[2][KN];
	unsigned int seed = 6;
	u32 i, k, n;

	for (k = 0; k < 2000; k++) {
		bool staged = k & 1;
		u8 id = (u8)(test_rand(&seed) % 127);

		rand_bytes(st[0], KN, &seed);
		rand_owners(ow[0], &seed, id);
		memcpy(st[1], st[0], KN);
		memcpy(ow[1], ow[0], KN);
		n = test_rand(&seed) % (KN + 1);
		for (i = 0; i < n / 16 * 16; i++) {
			u8 s = st[0][i], tgt = s >> 4;

			if (ow[0][i] != id)
				continue;
			st[0][i] = (u8)((staged ? epd_a2_level(tgt, s & 15) : tgt) << 4 | tgt);
			ow[0][i] = EPD_IDLE;
		}
		CHECK_EQ(epd_release_row_neon(st[1], ow[1], n, id, staged), n / 16 * 16);
		CHECK_MEM(st[1], st[0], KN);
		CHECK_MEM(ow[1], ow[0], KN);
	}
}

/* the 16 pixels at x as the engine repeats them one by one, without the touch-ups; false if it has to */
static bool repeat_model(struct epd_repeat_row *m, u32 x)
{
	bool drop = false;
	u64 touch = 0;
	u32 i;

	for (i = 0; i < 16; i++) {
		u8 s = m->state[x + i], idx = (u8)(s << 4 | s >> 4);

		if (m->owner[x + i] != EPD_IDLE || s >> 4 == (s & 15))
			continue;
		if (!bit_of(m->drive, idx))
			drop = true;
		else if (s == 0xef || s == 0x10)
			touch |= 0xfull << (4 * i);
	}
	if (touch && drop)
		return false;
	for (i = 0; i < 16; i++) {
		u8 s = m->state[x + i], idx = (u8)(s << 4 | s >> 4);

		if (m->owner[x + i] != EPD_IDLE || s >> 4 == (s & 15))
			continue;
		if (!bit_of(m->drive, idx)) {
			m->state[x + i] = (u8)((s & 0xf0) | s >> 4);
			continue;
		}
		m->state[x + i] = idx;
		m->owner[x + i] = (u8)m->lut;
		m->n++;
		m->x0 = x + i < m->x0 ? x + i : m->x0;
		m->x1 = x + i + 1;
	}
	m->touch = touch;
	return true;
}

TEST(neon_repeat_row_matches_the_engine_rules)
{
	static const u8 mid[] = { 0xef, 0x10, 0xfc, 0x01, 0xff, 0x00, 0xed, 0x21 };
	static u8 st[2][KN], ow[2][KN], bits[32];
	unsigned int seed = 7;
	u32 i, k, n, x, stop;

	for (k = 0; k < 4000; k++) {
		struct epd_repeat_row a = { .state = st[0], .owner = ow[0], .drive = bits, .lut = 4, .x0 = ~0u }, b;

		rand_bytes(st[0], KN, &seed);
		rand_bytes(bits, 32, &seed);
		if (k % 3 == 0)
			memset(bits, k % 2 ? 0xff : 0, 32);
		if (k % 4 == 0)
			bits[0x01 >> 3] |= 1 << (0x01 & 7);
		if (k % 4 == 1)
			bits[0xfe >> 3] |= 1 << (0xfe & 7);
		rand_owners(ow[0], &seed, 4);
		for (i = 0; i < KN; i++)
			if (test_rand(&seed) % 4 == 0)
				st[0][i] = mid[test_rand(&seed) % sizeof(mid)];
		memcpy(st[1], st[0], KN);
		memcpy(ow[1], ow[0], KN);
		b = a;
		b.state = st[1];
		b.owner = ow[1];
		n = 1 + test_rand(&seed) % KN;
		x = test_rand(&seed) % 4 ? 0 : test_rand(&seed) % n;
		for (stop = x; stop + 16 <= n && repeat_model(&a, stop) && !a.touch; stop += 16)
			;
		if (stop + 16 > n || !a.touch)
			a.touch = 0;
		CHECK_EQ(epd_repeat_row_neon(&b, x, n), stop);
		CHECK_EQ(b.touch, a.touch);
		CHECK_MEM(st[1], st[0], KN);
		CHECK_MEM(ow[1], ow[0], KN);
		CHECK_EQ(b.n, a.n);
		if (a.n) {
			CHECK_EQ(b.x0, a.x0);
			CHECK_EQ(b.x1, a.x1);
		}
	}
}

TEST(neon_regal_marking_rows_match_the_engine_rules)
{
	static u8 st[KN], tg[KN], a[KN], b[KN];
	unsigned int seed = 9;
	u32 i, k, n;

	for (k = 0; k < 200; k++) {
		bool all = k & 1;
		u8 lvl = k & 2 ? 0 : 15;

		rand_bytes(st, KN, &seed);
		for (i = 0; i < KN; i++)
			tg[i] = (u8)(test_rand(&seed) % 3 ? st[i] >> 4 : test_rand(&seed) % 16);
		n = test_rand(&seed) % (KN + 1);
		memset(a, 0x5a, KN);
		memset(b, 0x5a, KN);
		for (i = 0; i < n; i++)
			a[i] = st[i] >> 4 == lvl ? 15 : all || tg[i] != st[i] >> 4 ? 0 : 16;
		for (i = epd_aa_kind_row_neon(st, tg, b, n, all, lvl, 15, 0, 16); i < n; i++)
			b[i] = a[i];
		CHECK_MEM(b, a, KN);
		for (i = 0; i < KN; i++)
			a[i] = b[i] = (u8)(test_rand(&seed) % 3 ? 0 : test_rand(&seed));
		for (i = 0; i < n; i++)
			a[i] = (u8)(EPD_MASK_TODO | (a[i] ? EPD_MASK_EDGE : 0));
		for (i = (u32)epd_aa_mask_neon(b, n); i < n; i++)
			b[i] = a[i];
		CHECK_MEM(b, a, KN);
		rand_bytes(a, KN, &seed);
		memcpy(b, a, KN);
		for (i = 0; i < n; i++)
			a[i] |= st[i];
		epd_or_row_neon(b, st, n);
		CHECK_MEM(b, a, KN);
	}
}

TEST(neon_edge_bits_row_matches_scalar)
{
	static u8 st[KN], tg[KN], a[KN], b[KN];
	unsigned int seed = 12;
	u32 i, k, n;

	for (k = 0; k < 100; k++) {
		rand_bytes(st, KN, &seed);
		for (i = 0; i < KN; i++)
			tg[i] = (u8)(test_rand(&seed) % 2 ? st[i] >> 4 : test_rand(&seed) % 3 ? 15 : test_rand(&seed) % 16);
		n = test_rand(&seed) % (KN + 1);
		memset(a, 0x5a, KN);
		memset(b, 0x5a, KN);
		for (i = 0; i < n; i++)
			a[i] = epd_edge_bits(st[i] >> 4, tg[i]);
		for (i = epd_edge_bits_row_neon(st, tg, b, n); i < n; i++)
			b[i] = a[i];
		CHECK_MEM(b, a, KN);
	}
}

/* the grey diff row in plain C, as the reference for the NEON part */
static bool grey_diff_model(const u8 *src, u8 *grey, u32 w, bool bgr, const u8 *gamma, const u8 *d64, u32 *first,
			    u32 *last)
{
	u32 x, a = ~0u, z = 0;

	for (x = 0; x < w; x++) {
		const u8 *p = src + 4 * x;
		u8 g = (u8)(((bgr ? 28u : 77u) * p[0] + 151u * p[1] + (bgr ? 77u : 28u) * p[2]) >> 8);

		if (gamma)
			g = gamma[g];
		if (d64 && g >= 16 && g < 240)
			g = (u8)((g + d64[x % 64]) / 17 * 17);
		if (g == grey[x])
			continue;
		grey[x] = g;
		if (a == ~0u)
			a = x;
		z = x;
	}
	*first = a;
	*last = z;
	return a != ~0u;
}

TEST(neon_grey_diff_row_matches_the_model)
{
	static u8 src[4 * KN], grey[2][KN], lut[256], d64[64];
	unsigned int seed = 10;
	u32 i, k, n;

	rand_bytes(lut, 256, &seed);
	for (k = 0; k < 2000; k++) {
		const u8 *gamma = k % 3 ? NULL : k % 9 ? lut : epd_lut_invert, *dith = k % 5 > 1 ? d64 : NULL;
		bool bgr = k & 1, a, b;
		u32 fa = 99, la = 99, fb = 99, lb = 99;

		rand_bytes(src, sizeof(src), &seed);
		n = 1 + test_rand(&seed) % KN;
		rand_bytes(grey[0], KN, &seed);
		if (k % 4) {
			/* mostly the row it had, with a few pixels changed */
			epd_dither16_row(d64, k, k / 7);
			(void)grey_diff_model(src, grey[0], n, bgr, gamma, dith, &fa, &la);
			for (i = test_rand(&seed) % 4; i > 0; i--)
				grey[0][test_rand(&seed) % n] ^= 0x10;
		}
		memcpy(grey[1], grey[0], KN);
		epd_dither16_row(d64, k, k / 7);
		a = grey_diff_model(src, grey[0], n, bgr, gamma, dith, &fa, &la);
		b = epd_grey_diff_row(src, grey[1], n, bgr, gamma, dith, &fb, &lb);
		CHECK_EQ(b, a);
		CHECK_MEM(grey[1], grey[0], KN);
		if (a) {
			CHECK_EQ(fb, fa);
			CHECK_EQ(lb, la);
		}
	}
}

TEST(neon_target_row_matches_the_table)
{
	static u8 src[KN], a[KN], b[KN], t[16];
	unsigned int seed = 8;
	u32 i, n;

	rand_bytes(src, KN, &seed);
	rand_bytes(t, 16, &seed);
	for (n = 0; n <= KN; n += 7) {
		memset(a, 0x5a, KN);
		memset(b, 0x5a, KN);
		for (i = 0; i < n; i++)
			a[i] = t[src[i] >> 4];
		for (i = epd_target_row_neon(src, b, n, t); i < n; i++)
			b[i] = a[i];
		CHECK_MEM(b, a, KN);
	}
}

TEST(neon_row_luts_matches_scalar)
{
	static u8 state[160], owner[160], tab[4][256], tab2[4][64], zero[256];
	static const u8 ids[4] = { 9, 0, 126, 77 };
	const u8 *cur[EPD_IDLE + 1], *t2[4];
	u32 a[20], b[20], npix, i, k;
	unsigned int seed = 78;

	for (i = 0; i <= EPD_IDLE; i++)
		cur[i] = zero;
	for (i = 0; i < 4; i++) {
		for (k = 0; k < 256; k++) {
			tab[i][k] = (u8)(test_rand(&seed) % 4);
			tab2[i][k >> 2] |= (u8)(tab[i][k] << 2 * (k & 3));
		}
		cur[ids[i]] = tab[i];
		t2[i] = tab2[i];
	}
	for (k = 0; k < 600; k++) {
		u32 run = 1 + test_rand(&seed) % (k % 3 ? 40 : 3);
		int n = 1 + (int)(test_rand(&seed) % 4);
		u8 o = 0;

		for (i = 0; i < 160; i++) {
			if (i % run == 0)
				o = test_rand(&seed) % 3 ? ids[test_rand(&seed) % (u32)n] : EPD_IDLE;
			owner[i] = o;
			state[i] = (u8)test_rand(&seed);
		}
		npix = 16 * (1 + test_rand(&seed) % 10);
		for (i = 0; i < 20; i++)
			a[i] = b[i] = 0xabcd0000u | (test_rand(&seed) & 0xffff);
		epd_row_scalar(state, owner, cur, a, npix, k & 1);
		epd_row_luts_neon(state, owner, b, npix, ids, t2, n, k & 1);
		CHECK_MEM(b, a, sizeof(a));
	}
}

TEST(neon_row_matches_scalar)
{
	static u8 state[160], owner[160], tab[4][256], zero[256];
	const u8 *cur[EPD_IDLE + 1];
	u32 a[20], b[20], npix, i, k;
	unsigned int seed = 77;
	bool swap;

	for (i = 0; i < 4; i++)
		for (k = 0; k < 256; k++)
			tab[i][k] = (u8)(test_rand(&seed) % 3);
	for (i = 0; i <= EPD_IDLE; i++)
		cur[i] = i < 4 ? tab[i] : zero;
	for (k = 0; k < 200; k++) {
		u32 run = 1 + test_rand(&seed) % 40;
		u8 o = 0;

		for (i = 0; i < 160; i++) {
			if (i % run == 0)
				o = test_rand(&seed) % 3 ? (u8)(test_rand(&seed) % 4) : EPD_IDLE;
			owner[i] = o;
			state[i] = (u8)test_rand(&seed);
		}
		npix = 8 * (1 + test_rand(&seed) % 20);
		for (i = 0; i < 20; i++)
			a[i] = b[i] = 0xabcd0000u | (test_rand(&seed) & 0xffff);
		swap = k & 1;
		epd_row_scalar(state, owner, cur, a, npix, swap);
		epd_row_neon(state, owner, cur, b, npix, swap);
		CHECK_MEM(b, a, sizeof(a));
	}
}
#endif

TEST(convert_update_inverts_through_the_table)
{
	static const u8 in[4] = { 0xff, 0x00, 0x80, 0x0f }, want[4] = { 0x00, 0xff, 0x7f, 0xf0 };
	static u8 rgba[4 * 4], grey[4], lut[256];
	size_t i;

	for (i = 0; i < 4; i++)
		memset(rgba + 4 * i, in[i], 3);
	CHECK(epd_lut_build(lut, NULL, true));
	epd_convert_update(rgba, 4 * 4, grey, 4, 0, 0, 4, 1, false, lut, false);
	CHECK_MEM(grey, want, sizeof(grey));
}
