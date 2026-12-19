/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef EPD_CONVERT_H
#define EPD_CONVERT_H

#include "epd_port.h"

#define EPD_DITHER_FLAGS	0x2000
#define EPD_CONV_Y1_ORDERED	0x80000000u
/* which screen-anchored Y1 dither: +1 thresholds on all greys instead of 16 steps, +2 blue noise instead of Bayer */
#define EPD_CONV_Y1_KIND(flags)	((flags) >> 29 & 3)

extern const u8 epd_blue64[64 * 64];

/*
 * The 16-level dither (stock SurfaceFlinger's blue-noise pass): a grey from 16 up to 239 becomes one of the two
 * levels around it, picked by a threshold fixed to the screen; darker and lighter greys stay as they are.
 */
#define EPD_DITHER16_LO	16
#define EPD_DITHER16_HI	240

static inline u8 epd_dither16(u8 g, u8 d)
{
	u32 lv;

	if (g < EPD_DITHER16_LO || g >= EPD_DITHER16_HI)
		return g;
	lv = ((u32)g + d) * 241 >> 12;	/* (g + d) / 17 */
	return (u8)(lv << 4 | lv);
}

void epd_dither16_row(u8 *d64, u32 x0, u32 y);
bool epd_grey_diff_row(const u8 *src, u8 *grey, u32 w, bool bgr, const u8 *gamma, const u8 *d64, u32 *first,
		       u32 *last);
void epd_gamma(u8 *buf, size_t stride, u32 w, u32 h, const u8 *lut);
void epd_dither_y1(u8 *buf, u32 w, u32 h, size_t stride, int *err, int pix_level, bool grey_white);
int epd_dither(u8 *buf, u32 w, u32 h, size_t stride, u32 flags, int *err);
void epd_dither_y1_mask(u8 *buf, u32 w, u32 h, size_t stride, u32 x0, u32 y0, u32 kind);
void epd_regal_aa_mark(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark);

/* a pixel for epd_regal_edge_mark: dark before, dark after, white both times */
#define EPD_EDGE_BEFORE	1
#define EPD_EDGE_AFTER	2
#define EPD_EDGE_WHITE	4

static inline u8 epd_edge_bits(u8 before, u8 after)
{
	return (u8)((before != 15 ? EPD_EDGE_BEFORE : 0) | (after != 15 ? EPD_EDGE_AFTER : 0) |
		    (before == 15 && after == 15 ? EPD_EDGE_WHITE : 0));
}

static inline u8 epd_edge_mark_px(const u8 *a, const u8 *b, const u8 *c, u32 x)
{
	u8 d = (u8)(a[x] | a[x + 1] | a[x + 2] | b[x] | b[x + 2] | c[x] | c[x + 1] | c[x + 2]);

	return (u8)((b[x + 1] >> 2) & (d ^ d >> 1) & 1);
}

void epd_regal_edge_mark(const u8 *bits, size_t stride, u32 w, u32 h, u8 *mark);
bool epd_quantize_update(u8 *grey, size_t stride, u32 left, u32 top, u32 w, u32 h, u32 flags, int *err);
void epd_convert_update(const u8 *rgba, size_t rgba_stride, u8 *grey, size_t grey_stride, u32 left,
			u32 top, u32 w, u32 h, bool bgr, const u8 *gamma, bool dither);
void epd_convert_grey8(const u8 *src, size_t src_stride, u8 *grey, size_t grey_stride, u32 left, u32 top,
		       u32 w, u32 h, const u8 *gamma, bool dither);

#endif
