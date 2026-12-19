// SPDX-License-Identifier: GPL-2.0-only
/*
 * Input conversion (E3)
 */
#include "epd_convert.h"
#include "epd_neon.h"

/* the dither's offsets 17 t for a row, from screen pixel x0 on: t = (mask + 0.5) / 256, repeating every 64 */
void epd_dither16_row(u8 *d64, u32 x0, u32 y)
{
	u32 i;

	for (i = 0; i < 64; i++)
		d64[i] = (u8)(17 * (2 * (u32)epd_blue64[(y & 63) * 64 + ((x0 + i) & 63)] + 1) >> 9);
}

/*
 * One row to grey, Y = (77 R + 151 G + 28 B) >> 8 (stock's rgb32_to_4bit_32_neon) through gamma and, with d64
 * (epd_dither16_row), the dither, stored where it differs from the row it replaces. Returns whether any pixel did,
 * and the first and the last.
 */
bool epd_grey_diff_row(const u8 *src, u8 *grey, u32 w, bool bgr, const u8 *gamma, const u8 *d64, u32 *first,
		       u32 *last)
{
	const u32 k0 = bgr ? 28 : 77, k2 = bgr ? 77 : 28;
	u32 x = 0, a = ~0u, z = 0;

#ifdef EPD_NEON
	x = epd_grey_diff_row_neon(src, grey, w, bgr, gamma, d64, &a, &z);
#endif
	for (; x < w; x++) {
		const u8 *p = src + 4 * x;
		u8 g = (u8)((k0 * p[0] + 151 * p[1] + k2 * p[2]) >> 8);

		if (gamma)
			g = gamma[g];
		if (d64)
			g = epd_dither16(g, d64[x & 63]);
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

/* onyx_gamma_correction */
void epd_gamma(u8 *buf, size_t stride, u32 w, u32 h, const u8 *lut)
{
	u32 x, y;

	for (y = 0; y < h; y++, buf += stride)
		for (x = 0; x < w; x++)
			buf[x] = lut[buf[x]];
}

#define ERR(row, x)	err[((row) % 3) * (w + 3) + (x) + 1]

/* one Y1 pixel: threshold s, return the error share (an eighth) */
static inline int y1_px(u8 *o, int s, int pix_level, int white)
{
	int dark = s < pix_level;

	*o = dark ? 0 : 0xff;
	return (s - (dark ? 0 : white)) >> 3;
}

struct y1_row {
	u8 *buf;
	int *e0, *e1, *e2;
	int c0, c1, p1, p2;
};

static inline void y1_start(struct y1_row *r, u8 *buf, int *e0, int *e1, int *e2)
{
	r->buf = buf;
	r->e0 = e0;
	r->e1 = e1;
	r->e2 = e2;
	r->c0 = e0[0];
	r->c1 = e0[1];
	r->p1 = 0;
	r->p2 = 0;
}

static inline void y1_step(struct y1_row *r, u32 x, int pix_level, int white)
{
	int v = y1_px(&r->buf[x], r->c0 + r->buf[x], pix_level, white);

	r->c0 = r->c1 + v;
	r->c1 = r->e0[x + 2] + v;
	r->e2[x] = v;
	r->e1[(int)x - 1] += r->p2 + r->p1 + v;
	r->p2 = r->p1;
	r->p1 = v;
}

static inline void y1_finish(struct y1_row *r, u32 w)
{
	r->e1[w - 1] += r->p2 + r->p1;
}

void epd_dither_y1(u8 *buf, u32 w, u32 h, size_t stride, int *err, int pix_level, bool grey_white)
{
	const int white = grey_white ? 0xf0 : 0xff;
	struct y1_row a, b;
	u32 x, y;

	for (y = 0; y + 1 < h; y += 2, buf += 2 * stride) {
		int *ea = &ERR(y, 0), *eb = &ERR(y + 1, 0), *ec = &ERR(y + 2, 0);

		ea[w] = 0;
		ea[w + 1] = 0;
		y1_start(&a, buf, ea, eb, ec);
		for (x = 0; x < w; x++) {
			y1_step(&a, x, pix_level, white);
			if (x == 3)
				y1_start(&b, buf + stride, eb, ec, ea);
			if (x >= 3)
				y1_step(&b, x - 3, pix_level, white);
		}
		y1_finish(&a, w);
		eb[w] = 0;
		eb[w + 1] = 0;
		if (w <= 3)
			y1_start(&b, buf + stride, eb, ec, ea);
		for (x = w > 3 ? w - 3 : 0; x < w; x++)
			y1_step(&b, x, pix_level, white);
		y1_finish(&b, w);
	}
	if (y < h) {
		int *ea = &ERR(y, 0);

		ea[w] = 0;
		ea[w + 1] = 0;
		y1_start(&a, buf, ea, &ERR(y + 1, 0), &ERR(y + 2, 0));
		for (x = 0; x < w; x++)
			y1_step(&a, x, pix_level, white);
	}
}

#undef ERR

static const u8 bayer8[8][8] = {
	{ 0, 32, 8, 40, 2, 34, 10, 42 },	{ 48, 16, 56, 24, 50, 18, 58, 26 },
	{ 12, 44, 4, 36, 14, 46, 6, 38 },	{ 60, 28, 52, 20, 62, 30, 54, 22 },
	{ 3, 35, 11, 43, 1, 33, 9, 41 },	{ 51, 19, 59, 27, 49, 17, 57, 25 },
	{ 15, 47, 7, 39, 13, 45, 5, 37 },	{ 63, 31, 55, 23, 61, 29, 53, 21 },
};

/*
 * The threshold of a pixel: black at 0x0f and below, white from 0xf0 in every kind. Kind 0 is Bayer in 16
 * steps, +1 uses all greys in between, +2 takes the pattern from the blue-noise mask.
 */
static u8 y1_threshold(u32 kind, u32 x, u32 y)
{
	u32 v;

	if (kind & 2) {
		v = epd_blue64[(y & 63) * 64 + (x & 63)];
		return (u8)(kind & 1 ? 15 + v * 224 / 255 : (2 * v + 1) * 15 >> 9 << 4 | 15);
	}
	v = 2 * (u32)bayer8[y & 7][x & 7] + 1;
	return (u8)(kind & 1 ? 15 + (v * 224 >> 7) : v * 15 >> 7 << 4 | 15);
}

void epd_dither_y1_mask(u8 *buf, u32 w, u32 h, size_t stride, u32 x0, u32 y0, u32 kind)
{
	u32 y, i, x;

	for (y = 0; y < h; y++, buf += stride) {
		u8 t[64];

		/* Bayer repeats every 8 pixels */
		for (i = 0; i < (kind & 2 ? 64 : 8); i++)
			t[i] = y1_threshold(kind, x0 + i, y0 + y);
		for (; i < 64; i += 8)
			memcpy(t + i, t, 8);
#ifdef EPD_NEON
		x = epd_threshold64_neon(buf, w, t);
#else
		x = 0;
#endif
		for (; x < w; x++)
			buf[x] = buf[x] > t[x & 63] ? 0xff : 0;
	}
}

int epd_dither(u8 *buf, u32 w, u32 h, size_t stride, u32 flags, int *err)
{
	if (!(flags & 0x2000))
		return 0;
	memset(err, 0, (3 * (size_t)w + 12) * sizeof(*err));
	epd_dither_y1(buf, w, h, stride, err, 0xff, false);
	return 1;
}

void epd_regal_aa_mark(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark)
{
	u32 x, y;

	if (w < 2 || h < 2) {
		memset(mark, 0, (size_t)w * h);
		return;
	}
	for (y = 0; y < h; y++) {
		const u8 *r0 = levels + (size_t)(y ? y - 1 : y) * stride;
		const u8 *r1 = levels + (size_t)y * stride;
		const u8 *r2 = levels + (size_t)(y + 1 < h ? y + 1 : y) * stride;
		u8 *m = mark + (size_t)y * w;

		for (x = 0; x < w; x++)
			m[x] = (r0[x] < 15) | (r1[x] < 15) | (r2[x] < 15);
		{
			u8 left = 0, cur;

			for (x = 0; x < w; x++) {
				cur = m[x];
				m[x] = left | cur | (x + 1 < w ? m[x + 1] : 0);
				left = cur;
			}
		}
		for (x = 0; x < w; x++)
			m[x] = (u8)(m[x] & (r1[x] == 15));
	}
}

/*
 * Stock's Regal edges: a pixel white before and after whose 3 x 3 neighbours have a dark pixel before or after,
 * but not both times. bits (epd_edge_bits) has a border of one pixel all round.
 */
void epd_regal_edge_mark(const u8 *bits, size_t stride, u32 w, u32 h, u8 *mark)
{
	u32 x, y;

	for (y = 0; y < h; y++, bits += stride, mark += w) {
		const u8 *a = bits - stride - 1, *b = bits - 1, *c = bits + stride - 1;

		for (x = 0; x < w; x++)
			mark[x] = epd_edge_mark_px(a, b, c, x);
	}
}

bool epd_quantize_update(u8 *grey, size_t stride, u32 left, u32 top, u32 w, u32 h, u32 flags, int *err)
{
	EPD_SIMD_STATE;
	u8 *dst = grey + top * stride + left;

	if (!(flags & EPD_DITHER_FLAGS))
		return false;
	if ((flags & (EPD_CONV_Y1_ORDERED | 0x2000)) == (EPD_CONV_Y1_ORDERED | 0x2000)) {
		epd_simd_begin();
		epd_dither_y1_mask(dst, w, h, stride, left, top, EPD_CONV_Y1_KIND(flags));
		epd_simd_end();
	} else {
		epd_dither(dst, w, h, stride, flags, err);
	}
	return true;
}

void epd_convert_update(const u8 *rgba, size_t rgba_stride, u8 *grey, size_t grey_stride, u32 left,
			u32 top, u32 w, u32 h, bool bgr, const u8 *gamma, bool dither)
{
	EPD_SIMD_STATE;
	const u8 *src = rgba + top * rgba_stride + 4 * (size_t)left;
	u8 *dst = grey + top * grey_stride + left;
	u32 y, first, last;
	u8 d64[64];

	epd_simd_begin();
	for (y = 0; y < h; y++, src += rgba_stride, dst += grey_stride) {
		if (dither)
			epd_dither16_row(d64, left, top + y);
		(void)epd_grey_diff_row(src, dst, w, bgr, gamma, dither ? d64 : NULL, &first, &last);
	}
	epd_simd_end();
}

void epd_convert_grey8(const u8 *src, size_t src_stride, u8 *grey, size_t grey_stride, u32 left, u32 top,
		       u32 w, u32 h, const u8 *gamma, bool dither)
{
	const u8 *s = src + top * src_stride + left;
	u8 *dst = grey + top * grey_stride + left;
	u32 x, y;
	u8 d64[64];

	for (y = 0; y < h; y++)
		memcpy(dst + y * grey_stride, s + y * src_stride, w);
	if (gamma)
		epd_gamma(dst, grey_stride, w, h, gamma);
	for (y = 0; dither && y < h; y++) {
		epd_dither16_row(d64, left, top + y);
		for (x = 0; x < w; x++)
			dst[y * grey_stride + x] = epd_dither16(dst[y * grey_stride + x], d64[x & 63]);
	}
}
