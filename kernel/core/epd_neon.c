// SPDX-License-Identifier: GPL-2.0-only
/*
 * NEON kernels
 */
#include "epd_engine.h"
#include "epd_neon.h"
#include "epd_row.h"

#ifdef __KERNEL__
#include <asm/neon-intrinsics.h>
#else
#include <arm_neon.h>
#endif

void epd_threshold16_neon(u8 *buf, u32 w, const u8 *t16)
{
	uint8x16_t t = vld1q_u8(t16);
	u32 x;

	for (x = 0; x + 16 <= w; x += 16)
		vst1q_u8(buf + x, vcgtq_u8(vld1q_u8(buf + x), t));
	for (; x < w; x++)
		buf[x] = buf[x] > t16[x & 15] ? 0xff : 0;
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

void epd_rgba_to_grey_neon(const u8 *src, size_t sstride, u8 *dst, size_t dstride,
			   u32 w, u32 h, u8 mask, bool ggg, bool bgr)
{
	const u8 c0 = bgr ? 28 : 77, c2 = bgr ? 77 : 28;
	const uint8x8_t k0 = vdup_n_u8(c0), kg = vdup_n_u8(151), k2 = vdup_n_u8(c2);
	const uint8x16_t m = vdupq_n_u8(mask);
	u32 x, y;

	for (y = 0; y < h; y++, src += sstride, dst += dstride) {
		for (x = 0; x + 16 <= w; x += 16) {
			uint8x16x4_t p = vld4q_u8(src + 4 * x);
			uint8x16_t g;

			if (ggg) {
				g = p.val[0];
			} else {
				uint16x8_t lo = vmull_u8(vget_low_u8(p.val[0]), k0);
				uint16x8_t hi = vmull_u8(vget_high_u8(p.val[0]), k0);

				lo = vmlal_u8(lo, vget_low_u8(p.val[1]), kg);
				hi = vmlal_u8(hi, vget_high_u8(p.val[1]), kg);
				lo = vmlal_u8(lo, vget_low_u8(p.val[2]), k2);
				hi = vmlal_u8(hi, vget_high_u8(p.val[2]), k2);
				g = vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8));
			}
			vst1q_u8(dst + x, vandq_u8(g, m));
		}
		for (; x < w; x++) {
			const u8 *q = src + 4 * x;

			dst[x] = (u8)((ggg ? q[0] : (c0 * q[0] + 151 * q[1] + c2 * q[2]) >> 8) & mask);
		}
	}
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

void epd_regal_aa_mark_neon(const u8 *levels, size_t stride, u32 w, u32 h, u8 *mark,
			    int shift)
{
	const int8x16_t sh = vdupq_n_s8((int8_t)-shift);
	const uint8x16_t k15 = vdupq_n_u8(15), one = vdupq_n_u8(1), zero = vdupq_n_u8(0);
	const u8 fill = (u8)(15 << shift);
	u32 x, y;

	for (y = 0; y < h; y++) {
		const u8 *r0 = levels + (size_t)(y ? y - 1 : y) * stride;
		const u8 *r1 = levels + (size_t)y * stride;
		const u8 *r2 = levels + (size_t)(y + 1 < h ? y + 1 : y) * stride;
		u8 *m = mark + (size_t)y * w;
		uint8x16_t prev = zero, cur, next;

#define AA_DARK(x, n)	vorrq_u8(vorrq_u8( \
			vcltq_u8(vshlq_u8(load_pad(r0 + (x), (n), fill), sh), k15), \
			vcltq_u8(vshlq_u8(load_pad(r1 + (x), (n), fill), sh), k15)), \
			vcltq_u8(vshlq_u8(load_pad(r2 + (x), (n), fill), sh), k15))
		cur = AA_DARK(0, w);
		for (x = 0; x < w; x += 16) {
			u32 n = w - x;
			uint8x16_t r;

			next = x + 16 < w ? AA_DARK(x + 16, w - x - 16) : zero;
			r = vorrq_u8(vorrq_u8(vextq_u8(prev, cur, 15), cur), vextq_u8(cur, next, 1));
			r = vandq_u8(vandq_u8(r, vceqq_u8(vshlq_u8(load_pad(r1 + x, n, fill), sh), k15)), one);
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
