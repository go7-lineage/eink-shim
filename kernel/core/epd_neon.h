/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef EPD_NEON_H
#define EPD_NEON_H

#include "epd_port.h"

/*
 * One row of a request being merged, 16 pixels at a time. The pointers are at the request's left edge.
 * drive and drive_alt have one bit per state index (new << 4 | old). drive_alt is the table of the edge
 * pixels if aa, else the fallback table, or NULL. n, x0, x1 (and n_alt, ax0, ax1 for lut_alt) return the
 * pixels claimed; the caller sets n = 0, x0 = ~0, x1 = 0 first.
 */
struct epd_merge_row {
	u8 *state, *owner, *mask;
	const u8 *target;
	const u8 *drive, *drive_alt;
	bool full, staged, aa;
	int lut, lut_alt;
	u32 n, x0, x1;
	u32 n_alt, ax0, ax1;
};

/* touch: 4 bits per pixel of the 16 at the returned x that were claimed and need their neighbours touched up */
struct epd_repeat_row {
	u8 *state, *owner;
	const u8 *drive;
	int lut;
	u32 n, x0, x1;
	u64 touch;
};

u32 epd_merge_row_neon(struct epd_merge_row *m, u32 x, u32 xe);
u32 epd_release_row_neon(u8 *state, u8 *owner, u32 n, u8 id, bool staged);
u32 epd_repeat_row_neon(struct epd_repeat_row *k, u32 x, u32 xe);
void epd_target_row_neon(const u8 *src, u8 *dst, u32 n, const u8 *target16);
void epd_row_luts_neon(const u8 *state, const u8 *owner, u32 *out, u32 npix, const u8 *ids,
		       const u8 *const *t2, int n, bool swap);
void epd_row_neon(const u8 *state, const u8 *owner, const u8 *const *cur, u32 *out, u32 npix, bool swap);
void epd_rgba_to_grey_neon(const u8 *src, size_t sstride, u8 *dst, size_t dstride, u32 w, u32 h, u8 mask, bool ggg,
			   bool bgr);
void epd_regal_aa_mark_neon(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark, int shift);
void epd_threshold16_neon(u8 *buf, u32 w, const u8 *t16);

#endif
