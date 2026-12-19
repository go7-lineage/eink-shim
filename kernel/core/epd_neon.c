// SPDX-License-Identifier: GPL-2.0-only
/*
 * NEON kernels
 */
#include "epd_convert.h"
#include "epd_engine.h"
#include "epd_neon.h"
#include "epd_row.h"
#include "epd_tables.h"

#ifdef __KERNEL__
#include <asm/neon-intrinsics.h>
#else
#include <arm_neon.h>
#endif

/* thresholds repeat every 64 pixels */
u32 epd_threshold64_neon(u8 *buf, u32 w, const u8 *t64)
{
	u32 x;

	for (x = 0; x + 16 <= w; x += 16)
		vst1q_u8(buf + x, vcgtq_u8(vld1q_u8(buf + x), vld1q_u8(t64 + (x & 63))));
	return x;
}

static const u8 pow2[16] = { 1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128 };

static __always_inline uint8x16x2_t bitmap(const u8 *b)
{
	const uint8x16x2_t t = { { vld1q_u8(b), vld1q_u8(b + 16) } };

	return t;
}

static __always_inline uint8x16_t bitmap_test(const uint8x16x2_t bits, uint8x16_t idx)
{
	return vtstq_u8(vqtbl2q_u8(bits, vshrq_n_u8(idx, 3)), vqtbl1q_u8(vld1q_u8(pow2), vandq_u8(idx, vdupq_n_u8(7))));
}

/* 4 bits per byte of a comparison result */
static __always_inline u64 lanes(uint8x16_t m)
{
	return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(m), 4)), 0);
}

static __always_inline void span_add(uint8x16_t m, u32 x, u32 *n, u32 *x0, u32 *x1)
{
	u64 bits = lanes(m);
	u32 a, b;

	if (!bits)
		return;
	a = x + (u32)__builtin_ctzll(bits) / 4;
	b = x + 16 - (u32)__builtin_clzll(bits) / 4;
	*n += vaddvq_u8(vshrq_n_u8(m, 7));
	*x0 = a < *x0 ? a : *x0;
	*x1 = b > *x1 ? b : *x1;
}

/*
 * Returns where it stopped: at xe, at 16 pixels the caller has to merge one by one (a table has no free LUT
 * yet), or at the last fewer than 16.
 */
u32 epd_merge_row_neon(struct epd_merge_row *m, u32 x, u32 xe)
{
	const bool aa = m->aa && m->drive_alt, fb = !m->aa && m->drive_alt;
	const uint8x16x2_t dm = bitmap(m->drive), da = bitmap(m->drive_alt ? m->drive_alt : m->drive);
	const uint8x16_t k15 = vdupq_n_u8(15), idle = vdupq_n_u8(EPD_IDLE), zero = vdupq_n_u8(0);
	const uint8x16_t full = vdupq_n_u8(m->full ? 0xff : 0), staged = vdupq_n_u8(m->staged ? 0xff : 0);
	const uint8x16_t lut = vdupq_n_u8((u8)m->lut), lut_alt = vdupq_n_u8((u8)m->lut_alt);
	uint8x16_t noted = idle;

	for (; x + 16 <= xe; x += 16) {
		const uint8x16_t mk = vld1q_u8(m->mask + x), todo = vtstq_u8(mk, mk);
		uint8x16_t o, s, cur, tgt, idx, d, alt = zero, none, cm, ca, owned, busy, act;

		if (!vmaxvq_u8(todo))
			continue;
		o = vld1q_u8(m->owner + x);
		owned = vbicq_u8(todo, vceqq_u8(o, idle));
		busy = owned;
		if (m->want) {
			const uint8x16_t w = vld1q_u8(m->want + x);

			busy = vorrq_u8(busy, vandq_u8(todo, vtstq_u8(w, w)));
		}
		act = vbicq_u8(todo, busy);
		s = vld1q_u8(m->state + x);
		tgt = vld1q_u8(m->target + x);
		cur = vshrq_n_u8(s, 4);
		idx = vorrq_u8(vshlq_n_u8(tgt, 4), cur);
		d = bitmap_test(dm, idx);
		if (aa) {
			alt = vtstq_u8(mk, vdupq_n_u8(EPD_MASK_EDGE));
			d = vbslq_u8(alt, bitmap_test(da, idx), d);
		} else if (fb) {
			/* the fallback where the table has no drive, or is staged and the pixel is at a grey */
			const uint8x16_t stage = vorrq_u8(vorrq_u8(vceqq_u8(cur, zero), vceqq_u8(cur, k15)),
							  vmvnq_u8(vceqq_u8(cur, vandq_u8(s, k15))));

			alt = vandq_u8(bitmap_test(da, idx), vornq_u8(vbicq_u8(staged, stage), d));
			d = vorrq_u8(d, alt);
		}
		/* no drive, or a partial update of a pixel that is there already */
		none = vornq_u8(vbicq_u8(vbicq_u8(vceqq_u8(cur, tgt), full), aa ? alt : zero), d);
		cm = vbicq_u8(vbicq_u8(act, none), alt);
		ca = vandq_u8(vbicq_u8(act, none), alt);
		if ((m->lut < 0 && vmaxvq_u8(cm)) || (m->lut_alt < 0 && vmaxvq_u8(ca)))
			break;
		none = vandq_u8(none, act);
		s = vbslq_u8(none, vorrq_u8(vshlq_n_u8(cur, 4), cur), s);
		vst1q_u8(m->state + x, vbslq_u8(vorrq_u8(cm, ca), idx, s));
		vst1q_u8(m->owner + x, vbslq_u8(cm, lut, vbslq_u8(ca, lut_alt, o)));
		vst1q_u8(m->mask + x, vbicq_u8(mk, act));
		span_add(cm, x, &m->n, &m->x0, &m->x1);
		span_add(ca, x, &m->n_alt, &m->ax0, &m->ax1);
		if (!vmaxvq_u8(busy))
			continue;
		span_add(busy, x, &m->nb, &m->bx0, &m->bx1);
		if (vmaxvq_u8(vbicq_u8(busy, owned)))
			m->wait_any = true;
		/* the LUTs to wait for, unless they are the one noted last */
		if (vmaxvq_u8(vbicq_u8(owned, vceqq_u8(o, noted)))) {
			u32 i;

			for (i = 0; i < 16; i++) {
				const u8 id = m->owner[x + i];

				if (!m->mask[x + i] || id == EPD_IDLE)
					continue;
				m->wait[id >> 6] |= 1ull << (id & 63);
				noted = vdupq_n_u8(id);
			}
		}
	}
	return x;
}

/* the pixels of LUT id go idle at their new level; returns how many pixels it covered */
u32 epd_release_row_neon(u8 *state, u8 *owner, u32 n, u8 id, bool staged)
{
	const uint8x16_t idv = vdupq_n_u8(id), idle = vdupq_n_u8(EPD_IDLE), k15 = vdupq_n_u8(15);
	const uint8x16_t white = vld1q_u8(epd_a2_white), black = vld1q_u8(epd_a2_black);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16) {
		const uint8x16_t o = vld1q_u8(owner + x), mine = vceqq_u8(o, idv);
		uint8x16_t s, tgt, level;

		if (!vmaxvq_u8(mine))
			continue;
		s = vld1q_u8(state + x);
		tgt = vshrq_n_u8(s, 4);
		level = tgt;
		if (staged) {
			const uint8x16_t old = vandq_u8(s, k15);
			const uint8x16_t w = vqtbl1q_u8(white, old), b = vqtbl1q_u8(black, old);

			level = vbslq_u8(vandq_u8(vceqzq_u8(tgt), vtstq_u8(b, b)), b, level);
			level = vbslq_u8(vandq_u8(vceqq_u8(tgt, k15), vtstq_u8(w, w)), w, level);
			level = vorrq_u8(vshlq_n_u8(level, 4), tgt);
		} else {
			level = vorrq_u8(vshlq_n_u8(tgt, 4), tgt);
		}
		vst1q_u8(state + x, vbslq_u8(mine, level, s));
		vst1q_u8(owner + x, vbslq_u8(mine, idle, o));
	}
	return x;
}

/*
 * Returns where it stopped: with k->touch set, after claiming the 16 pixels there, of which those need a
 * touch-up; else at xe, at 16 pixels to do one by one, or at the last fewer than 16.
 */
u32 epd_repeat_row_neon(struct epd_repeat_row *k, u32 x, u32 xe)
{
	const uint8x16x2_t dm = bitmap(k->drive);
	const uint8x16_t k15 = vdupq_n_u8(15), idle = vdupq_n_u8(EPD_IDLE), lut = vdupq_n_u8((u8)k->lut);

	k->touch = 0;
	for (; x + 16 <= xe; x += 16) {
		const uint8x16_t o = vld1q_u8(k->owner + x), s = vld1q_u8(k->state + x);
		const uint8x16_t hi = vshrq_n_u8(s, 4);
		const uint8x16_t cand = vbicq_u8(vceqq_u8(o, idle), vceqq_u8(hi, vandq_u8(s, k15)));
		uint8x16_t idx, claim, drop, touch;

		if (!vmaxvq_u8(cand))
			continue;
		idx = vorrq_u8(vshlq_n_u8(s, 4), hi);
		claim = vandq_u8(cand, bitmap_test(dm, idx));
		drop = vbicq_u8(cand, claim);
		touch = vandq_u8(claim, vorrq_u8(vceqq_u8(s, vdupq_n_u8(0xef)), vceqq_u8(s, vdupq_n_u8(0x10))));
		/* a dropped pixel may come to rest where a touch-up to its left would have passed it by */
		if (vmaxvq_u8(touch) && vmaxvq_u8(drop))
			break;
		vst1q_u8(k->state + x, vbslq_u8(claim, idx, vbslq_u8(drop, vorrq_u8(vshlq_n_u8(hi, 4), hi), s)));
		vst1q_u8(k->owner + x, vbslq_u8(claim, lut, o));
		span_add(claim, x, &k->n, &k->x0, &k->x1);
		k->touch = lanes(touch);
		if (k->touch)
			break;
	}
	return x;
}

/* marks the pixels of LUT lut that turn white from another level; returns how many pixels it covered */
u32 epd_halo_src_row_neon(const u8 *state, const u8 *owner, u8 *src, u32 n, u8 lut)
{
	const uint8x16_t k15 = vdupq_n_u8(15), id = vdupq_n_u8(lut);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16) {
		const uint8x16_t s = vld1q_u8(state + x);
		const uint8x16_t to_white = vbicq_u8(vceqq_u8(vshrq_n_u8(s, 4), k15), vceqq_u8(vandq_u8(s, k15), k15));

		vst1q_u8(src + x, vandq_u8(to_white, vceqq_u8(vld1q_u8(owner + x), id)));
	}
	return x;
}

/*
 * Gives idle pixels at rest on white to lut where src marks the pixel itself or, with beside, the pixel to
 * its left or right (src[-1] and src[n] must be readable). Returns how many pixels it covered.
 */
u32 epd_halo_row_neon(const u8 *src, const u8 *state, u8 *owner, u32 n, u8 lut, bool beside, u32 *cnt, u32 *x0,
		      u32 *x1)
{
	const uint8x16_t idle = vdupq_n_u8(EPD_IDLE), white = vdupq_n_u8(0xff), id = vdupq_n_u8(lut);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16) {
		uint8x16_t t = beside ? vorrq_u8(vld1q_u8(src + x - 1), vld1q_u8(src + x + 1)) : vld1q_u8(src + x);
		uint8x16_t o;

		if (!vmaxvq_u8(t))
			continue;
		o = vld1q_u8(owner + x);
		t = vandq_u8(t, vandq_u8(vceqq_u8(o, idle), vceqq_u8(vld1q_u8(state + x), white)));
		vst1q_u8(owner + x, vbslq_u8(t, id, o));
		span_add(t, x, cnt, x0, x1);
	}
	return x;
}

u32 epd_target_row_neon(const u8 *src, u8 *dst, u32 n, const u8 *target16)
{
	const uint8x16_t t = vld1q_u8(target16);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16)
		vst1q_u8(dst + x, vqtbl1q_u8(t, vshrq_n_u8(vld1q_u8(src + x), 4)));
	return x;
}

static __always_inline int uniform16(const u8 *owner, u8 o)
{
	return vminvq_u8(vceqq_u8(vld1q_u8(owner), vdupq_n_u8(o))) == 0xff;
}

static __always_inline uint32x2_t pack16(uint8x16_t r, const bool swap)
{
	uint16x8_t l = vreinterpretq_u16_u8(r);
	uint16x4_t l2;
	uint8x8_t b;

	b = vmovn_u16(vorrq_u16(vshlq_n_u16(l, 2), vshrq_n_u16(l, 8)));	/* d(2k) << 2 | d(2k+1) */
	l2 = vreinterpret_u16_u8(b);
	l2 = vorr_u16(vshl_n_u16(l2, 4), vshr_n_u16(l2, 8));	/* 4 pixels per byte */
	b = vmovn_u16(vcombine_u16(l2, l2));			/* q1 << 8 | q0, .. */
	if (!swap)
		b = vrev16_u8(b);
	return vget_low_u32(vmovl_u16(vreinterpret_u16_u8(b)));
}

static __always_inline void row_neon(const u8 *state, const u8 *owner, const u8 *const *cur,
				     u32 *out, u32 npix, const bool swap)
{
	const u8 *zero = cur[EPD_IDLE];
	const uint32x2_t ctl = vdup_n_u32(0xffff0000u);
	u32 x = 0, xe;

	while (x + 16 <= npix) {
		const u8 o = owner[x];
		const u8 *tab = cur[o];

		for (xe = x; xe + 16 <= npix && uniform16(owner + xe, o); xe += 16)
			;
		if (xe == x) {
			epd_row_pack(state + x, owner + x, cur, out + x / 8, 16, swap);
			x += 16;
			continue;
		}
		if (tab == zero) {
			for (; x < xe; x += 16)
				vst1_u32(out + x / 8, vand_u32(vld1_u32(out + x / 8), ctl));
			continue;
		}
		{
			const uint8x16x4_t t0 = vld1q_u8_x4(tab), t1 = vld1q_u8_x4(tab + 64);
			const uint8x16x4_t t2 = vld1q_u8_x4(tab + 128), t3 = vld1q_u8_x4(tab + 192);
			const uint8x16_t k64 = vdupq_n_u8(64);

			for (; x + 32 <= xe; x += 32) {
				uint8x16_t s = vld1q_u8(state + x), u = vld1q_u8(state + x + 16), r, q;

				r = vqtbl4q_u8(t0, s);
				q = vqtbl4q_u8(t0, u);
				s = vsubq_u8(s, k64);
				u = vsubq_u8(u, k64);
				r = vqtbx4q_u8(r, t1, s);
				q = vqtbx4q_u8(q, t1, u);
				s = vsubq_u8(s, k64);
				u = vsubq_u8(u, k64);
				r = vqtbx4q_u8(r, t2, s);
				q = vqtbx4q_u8(q, t2, u);
				s = vsubq_u8(s, k64);
				u = vsubq_u8(u, k64);
				r = vqtbx4q_u8(r, t3, s);
				q = vqtbx4q_u8(q, t3, u);
				vst1q_u32(out + x / 8,
					  vorrq_u32(vandq_u32(vld1q_u32(out + x / 8), vcombine_u32(ctl, ctl)),
						    vcombine_u32(pack16(r, swap), pack16(q, swap))));
			}
			for (; x < xe; x += 16) {
				uint8x16_t s = vld1q_u8(state + x), r;

				r = vqtbl4q_u8(t0, s);
				s = vsubq_u8(s, k64);
				r = vqtbx4q_u8(r, t1, s);
				s = vsubq_u8(s, k64);
				r = vqtbx4q_u8(r, t2, s);
				s = vsubq_u8(s, k64);
				r = vqtbx4q_u8(r, t3, s);
				vst1_u32(out + x / 8,
					 vorr_u32(vand_u32(vld1_u32(out + x / 8), ctl), pack16(r, swap)));
			}
		}
	}
	if (x < npix)
		epd_row_pack(state + x, owner + x, cur, out + x / 8, npix - x, swap);
}

void epd_row_neon(const u8 *state, const u8 *owner, const u8 *const *cur, u32 *out, u32 npix, bool swap)
{
	if (swap)
		row_neon(state, owner, cur, out, npix, true);
	else
		row_neon(state, owner, cur, out, npix, false);
}

#define K01	0x0101010101010101ull

static __always_inline u64 load64(const u8 *p)
{
	u64 v;

	memcpy(&v, p, 8);
	return v;
}

/*
 * A row whose pixels belong to at most four LUTs, ids[], or to none: a lookup per LUT, each kept where the
 * LUT owns the pixel. t2[] are their frames as 2-bit tables, four states a byte.
 */
static __always_inline void row_luts(const u8 *state, const u8 *owner, u32 *out, u32 npix, const u8 *ids,
				     const u8 *const *t2, const int n, const bool swap)
{
	const uint32x2_t ctl = vdup_n_u32(0xffff0000u);
	const uint8x16_t k3 = vdupq_n_u8(3);
	uint8x16x4_t t[4];
	uint8x16_t id[4];
	u32 x;
	int k;

	for (k = 0; k < n; k++) {
		t[k] = vld1q_u8_x4(t2[k]);
		id[k] = vdupq_n_u8(ids[k]);
	}
	for (x = 0; x + 16 <= npix; x += 16) {
		uint8x16_t ov, s, idx, r;
		int8x16_t down;

		if (load64(owner + x) == EPD_IDLE * K01 && load64(owner + x + 8) == EPD_IDLE * K01) {
			vst1_u32(out + x / 8, vand_u32(vld1_u32(out + x / 8), ctl));
			continue;
		}
		ov = vld1q_u8(owner + x);
		s = vld1q_u8(state + x);
		idx = vshrq_n_u8(s, 2);
		down = vnegq_s8(vreinterpretq_s8_u8(vshlq_n_u8(vandq_u8(s, k3), 1)));
		r = vandq_u8(vshlq_u8(vqtbl4q_u8(t[0], idx), down), vceqq_u8(ov, id[0]));
		for (k = 1; k < n; k++)
			r = vbslq_u8(vceqq_u8(ov, id[k]), vshlq_u8(vqtbl4q_u8(t[k], idx), down), r);
		vst1_u32(out + x / 8, vorr_u32(vand_u32(vld1_u32(out + x / 8), ctl), pack16(vandq_u8(r, k3), swap)));
	}
}

void epd_row_luts_neon(const u8 *state, const u8 *owner, u32 *out, u32 npix, const u8 *ids,
		       const u8 *const *t2, int n, bool swap)
{
	switch (n + (swap ? 4 : 0)) {
	case 1:
		row_luts(state, owner, out, npix, ids, t2, 1, false);
		break;
	case 2:
		row_luts(state, owner, out, npix, ids, t2, 2, false);
		break;
	case 3:
		row_luts(state, owner, out, npix, ids, t2, 3, false);
		break;
	case 4:
		row_luts(state, owner, out, npix, ids, t2, 4, false);
		break;
	case 5:
		row_luts(state, owner, out, npix, ids, t2, 1, true);
		break;
	case 6:
		row_luts(state, owner, out, npix, ids, t2, 2, true);
		break;
	case 7:
		row_luts(state, owner, out, npix, ids, t2, 3, true);
		break;
	default:
		row_luts(state, owner, out, npix, ids, t2, 4, true);
		break;
	}
}

void epd_or_row_neon(u8 *dst, const u8 *src, u32 n)
{
	u32 x;

	for (x = 0; x + 16 <= n; x += 16)
		vst1q_u8(dst + x, vorrq_u8(vld1q_u8(dst + x), vld1q_u8(src + x)));
	for (; x < n; x++)
		dst[x] |= src[x];
}

/* Regal: pixels at the edge level, the others that change (or all of them), and the rest */
u32 epd_aa_kind_row_neon(const u8 *state, const u8 *target, u8 *kind, u32 n, bool all, u8 level, u8 edge, u8 near,
			 u8 other)
{
	const uint8x16_t every = vdupq_n_u8(all ? 0xff : 0);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16) {
		const uint8x16_t cur = vshrq_n_u8(vld1q_u8(state + x), 4);
		const uint8x16_t moves = vornq_u8(every, vceqq_u8(vld1q_u8(target + x), cur));

		vst1q_u8(kind + x, vbslq_u8(vceqq_u8(cur, vdupq_n_u8(level)), vdupq_n_u8(edge),
					    vbslq_u8(moves, vdupq_n_u8(near), vdupq_n_u8(other))));
	}
	return x;
}

size_t epd_aa_mask_neon(u8 *mask, size_t n)
{
	size_t i;

	for (i = 0; i + 16 <= n; i += 16) {
		const uint8x16_t m = vld1q_u8(mask + i);

		vst1q_u8(mask + i, vorrq_u8(vdupq_n_u8(EPD_MASK_TODO),
					    vandq_u8(vtstq_u8(m, m), vdupq_n_u8(EPD_MASK_EDGE))));
	}
	return i;
}

u32 epd_grey_diff_row_neon(const u8 *src, u8 *grey, u32 w, bool bgr, const u8 *gamma, const u8 *d64, u32 *first,
			   u32 *last)
{
	const uint8x8_t k0 = vdup_n_u8(bgr ? 28 : 77), kg = vdup_n_u8(151), k2 = vdup_n_u8(bgr ? 77 : 28);
	const uint8x16_t k64 = vdupq_n_u8(64);
	uint8x16x4_t t[4];
	u32 x;

	if (gamma) {
		t[0] = vld1q_u8_x4(gamma);
		t[1] = vld1q_u8_x4(gamma + 64);
		t[2] = vld1q_u8_x4(gamma + 128);
		t[3] = vld1q_u8_x4(gamma + 192);
	}
	for (x = 0; x + 16 <= w; x += 16) {
		const uint8x16x4_t p = vld4q_u8(src + 4 * x);
		uint16x8_t lo = vmull_u8(vget_low_u8(p.val[0]), k0);
		uint16x8_t hi = vmull_u8(vget_high_u8(p.val[0]), k0);
		uint8x16_t g;
		u64 bits;

		lo = vmlal_u8(lo, vget_low_u8(p.val[1]), kg);
		hi = vmlal_u8(hi, vget_high_u8(p.val[1]), kg);
		lo = vmlal_u8(lo, vget_low_u8(p.val[2]), k2);
		hi = vmlal_u8(hi, vget_high_u8(p.val[2]), k2);
		g = vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8));
		if (gamma) {
			uint8x16_t i = g;

			g = vqtbl4q_u8(t[0], i);
			i = vsubq_u8(i, k64);
			g = vqtbx4q_u8(g, t[1], i);
			i = vsubq_u8(i, k64);
			g = vqtbx4q_u8(g, t[2], i);
			i = vsubq_u8(i, k64);
			g = vqtbx4q_u8(g, t[3], i);
		}
		if (d64) {
			const uint8x16_t d = vld1q_u8(d64 + (x & 63));
			const uint16x8_t dl = vmulq_n_u16(vaddl_u8(vget_low_u8(g), vget_low_u8(d)), 241);
			const uint16x8_t dh = vmulq_n_u16(vaddl_u8(vget_high_u8(g), vget_high_u8(d)), 241);
			const uint8x16_t lv = vcombine_u8(vmovn_u16(vshrq_n_u16(dl, 12)),
							  vmovn_u16(vshrq_n_u16(dh, 12)));
			const uint8x16_t in = vandq_u8(vcgeq_u8(g, vdupq_n_u8(EPD_DITHER16_LO)),
						       vcltq_u8(g, vdupq_n_u8(EPD_DITHER16_HI)));

			g = vbslq_u8(in, vsliq_n_u8(lv, lv, 4), g);
		}
		bits = lanes(vmvnq_u8(vceqq_u8(g, vld1q_u8(grey + x))));
		if (!bits)
			continue;
		vst1q_u8(grey + x, g);
		if (*first == ~0u)
			*first = x + (u32)__builtin_ctzll(bits) / 4;
		*last = x + 15 - (u32)__builtin_clzll(bits) / 4;
	}
	return x;
}

static __always_inline uint8x16_t load_pad(const u8 *p, u32 n, u8 fill)
{
	u8 t[16];
	u32 i;

	if (n >= 16)
		return vld1q_u8(p);
	for (i = 0; i < 16; i++)
		t[i] = i < n ? p[i] : fill;
	return vld1q_u8(t);
}

void epd_regal_aa_mark_neon(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark)
{
	const uint8x16_t k15 = vdupq_n_u8(15), one = vdupq_n_u8(1), zero = vdupq_n_u8(0);
	u32 x, y;

	for (y = 0; y < h; y++) {
		const u8 *r0 = levels + (size_t)(y ? y - 1 : y) * stride;
		const u8 *r1 = levels + (size_t)y * stride;
		const u8 *r2 = levels + (size_t)(y + 1 < h ? y + 1 : y) * stride;
		u8 *m = mark + (size_t)y * w;
		uint8x16_t prev = zero, cur, next;

#define AA_DARK(x, n)	vorrq_u8(vorrq_u8( \
			vcltq_u8(load_pad(r0 + (x), (n), 15), k15), \
			vcltq_u8(load_pad(r1 + (x), (n), 15), k15)), \
			vcltq_u8(load_pad(r2 + (x), (n), 15), k15))
		cur = AA_DARK(0, w);
		for (x = 0; x < w; x += 16) {
			u32 n = w - x;
			uint8x16_t r;

			next = x + 16 < w ? AA_DARK(x + 16, w - x - 16) : zero;
			r = vorrq_u8(vorrq_u8(vextq_u8(prev, cur, 15), cur), vextq_u8(cur, next, 1));
			r = vandq_u8(vandq_u8(r, vceqq_u8(load_pad(r1 + x, n, 15), k15)), one);
			if (n >= 16) {
				vst1q_u8(m + x, r);
			} else {
				u8 t[16];
				u32 i;

				vst1q_u8(t, r);
				for (i = 0; i < n; i++)
					m[x + i] = t[i];
			}
			prev = cur;
			cur = next;
		}
#undef AA_DARK
	}
}

u32 epd_edge_bits_row_neon(const u8 *state, const u8 *target, u8 *bits, u32 n)
{
	const uint8x16_t k15 = vdupq_n_u8(15);
	u32 x;

	for (x = 0; x + 16 <= n; x += 16) {
		const uint8x16_t before = vceqq_u8(vshrq_n_u8(vld1q_u8(state + x), 4), k15);
		const uint8x16_t after = vceqq_u8(vld1q_u8(target + x), k15);
		const uint8x16_t dark = vorrq_u8(vbicq_u8(vdupq_n_u8(EPD_EDGE_BEFORE), before),
						 vbicq_u8(vdupq_n_u8(EPD_EDGE_AFTER), after));

		vst1q_u8(bits + x, vorrq_u8(dark, vandq_u8(vandq_u8(before, after), vdupq_n_u8(EPD_EDGE_WHITE))));
	}
	return x;
}

void epd_regal_edge_mark_neon(const u8 *bits, size_t stride, u32 w, u32 h, u8 *mark)
{
	const uint8x16_t one = vdupq_n_u8(1);
	u32 x, y;

	for (y = 0; y < h; y++, bits += stride, mark += w) {
		const u8 *a = bits - stride - 1, *b = bits - 1, *c = bits + stride - 1;

		for (x = 0; x + 16 <= w; x += 16) {
			uint8x16_t d = vorrq_u8(vorrq_u8(vld1q_u8(a + x), vld1q_u8(a + x + 1)), vld1q_u8(a + x + 2));

			d = vorrq_u8(d, vorrq_u8(vld1q_u8(b + x), vld1q_u8(b + x + 2)));
			d = vorrq_u8(d, vorrq_u8(vorrq_u8(vld1q_u8(c + x), vld1q_u8(c + x + 1)), vld1q_u8(c + x + 2)));
			d = vandq_u8(veorq_u8(d, vshrq_n_u8(d, 1)), vshrq_n_u8(vld1q_u8(b + x + 1), 2));
			vst1q_u8(mark + x, vandq_u8(d, one));
		}
		for (; x < w; x++)
			mark[x] = epd_edge_mark_px(a, b, c, x);
	}
}
