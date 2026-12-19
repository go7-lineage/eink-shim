/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef EPD_NEON_H
#define EPD_NEON_H

#include "epd_port.h"

/*
 * One row of a request being merged, 16 pixels at a time. The pointers are at the request's left edge.
 * drive and drive_alt have one bit per state index (new << 4 | old). drive_alt is the table of the edge
 * pixels if aa, else the fallback table, or NULL. want, if set, is nonzero where an older request waits for
 * the pixel. n, x0, x1 return the pixels claimed for lut, n_alt, ax0, ax1 those for lut_alt and nb, bx0, bx1
 * those left waiting; the caller sets the counts and x1s to 0 and the x0s to ~0 first.
 */
struct epd_merge_row {
	u8 *state, *owner, *mask;
	const u8 *target, *want;
	const u8 *drive, *drive_alt;
	bool full, staged, aa;
	int lut, lut_alt;
	u64 *wait;
	bool wait_any;
	u32 n, x0, x1;
	u32 n_alt, ax0, ax1;
	u32 nb, bx0, bx1;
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
u32 epd_halo_src_row_neon(const u8 *state, const u8 *owner, u8 *src, u32 n, u8 lut);
u32 epd_halo_row_neon(const u8 *src, const u8 *state, u8 *owner, u32 n, u8 lut, bool beside, u32 *cnt, u32 *x0,
		      u32 *x1);
u32 epd_target_row_neon(const u8 *src, u8 *dst, u32 n, const u8 *target16);
void epd_or_row_neon(u8 *dst, const u8 *src, u32 n);
u32 epd_aa_kind_row_neon(const u8 *state, const u8 *target, u8 *kind, u32 n, bool all, u8 level, u8 edge, u8 near,
			 u8 other);
size_t epd_aa_mask_neon(u8 *mask, size_t n);
void epd_row_luts_neon(const u8 *state, const u8 *owner, u32 *out, u32 npix, const u8 *ids,
		       const u8 *const *t2, int n, bool swap);
void epd_row_neon(const u8 *state, const u8 *owner, const u8 *const *cur, u32 *out, u32 npix, bool swap);
u32 epd_grey_diff_row_neon(const u8 *src, u8 *grey, u32 w, bool bgr, const u8 *gamma, const u8 *d64, u32 *first,
			   u32 *last);
void epd_regal_aa_mark_neon(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark);
u32 epd_edge_bits_row_neon(const u8 *state, const u8 *target, u8 *bits, u32 n);
void epd_regal_edge_mark_neon(const u8 *bits, size_t stride, u32 w, u32 h, u8 *mark);
u32 epd_threshold64_neon(u8 *buf, u32 w, const u8 *t64);

#endif
