// SPDX-License-Identifier: GPL-2.0-only
/*
 * Update engine (stock: onyx_epdc_update_wb_sg, mergeWbBySg*Update_*).
 */
#include "epd_convert.h"
#include "epd_engine.h"
#include "epd_neon.h"
#include "epd_row.h"

struct epd_table {
	u8 *t;		/* n x 256, indexed by state */
	u8 *t2;		/* n x 64: the same, 2 bits a state, or NULL */
	u16 n;
	int users;	/* active LUTs */
	bool retired;
	bool staged;
	u8 drive[256];
	u8 dbits[32];		/* drive[], a bit each */
	u8 target[16];
};

struct epd_lut {
	bool active;
	u32 marker;
	struct epd_table *table;
	u16 frame;
	u16 y0, y1, x0, x1;
	u32 seq;
	int mode;
	bool full;
	bool repeat;
	bool quiet;
};

struct epd_req {
	struct epd_req *next;
	struct epd_update upd;
	u8 *target;		/* width x height, 4-bit target grey */
	u8 *mask;		/* 1 = still to merge */
	size_t target_size, mask_size;
	u16 y0, y1, x0, x1;	/* part of the rect that still has mask set */
	u64 wait[2];		/* LUTs this request waits for */
	bool wait_any;		/* ran out of LUTs, retry when any finish */
	u32 seq;
};

#define EPD_SPARES	4

struct epd_engine {
	struct epd_engine_cfg cfg;
	struct epd_wbf wf;
	int t;
	u16 w, h;
	u8 *state;
	u8 *owner;
	u8 *mark;		/* Regal AA scratch */
	u8 *want;		/* a row of pixels older requests wait for */
	u8 *halo_src;		/* a row of pixels turning white, 32 spare bytes on each side */
	bool aa_all;
	bool night_edges;
	bool gu_aa;
	bool defer_a2;
	bool swap;
	bool neon_merge;
	u8 *row_now;		/* rows with data in last_buf */
	u8 *row_act;
	const u32 *last_buf;
	struct epd_table **halo;
	struct epd_lut lut[EPD_NLUTS];
	u32 seq, req_seq;
	int active;
	struct epd_req *wait_head;
	struct epd_table *mode14[2];	/* partial, full */
	struct epd_table **cache;	/* see cache_slot() */
	u8 zero[256];
	const u8 *cur[EPD_IDLE + 1];
	int finished[EPD_NLUTS];
	struct epd_lut done[EPD_NLUTS];
	u8 *spare[EPD_SPARES];		/* buffers of finished requests, for the next ones */
	size_t spare_size[EPD_SPARES];
	size_t spare_total;
};

static bool lut_bit(const u64 *m, int i)
{
	return m[i >> 6] >> (i & 63) & 1;
}

static inline bool neon_merge(const struct epd_engine *e)
{
#ifdef EPD_NEON
	return e->neon_merge;
#else
	(void)e;
	return false;
#endif
}

#define CACHE_VARIANTS	8

static struct epd_table **cache_slot(struct epd_engine *e, int t, int slot, bool full, bool regal, bool aa)
{
	return &e->cache[(t * e->wf.n_modes + slot) * CACHE_VARIANTS + full * 4 + regal * 2 + aa];
}

static void table_free(struct epd_table *t)
{
	epd_free(t->t);
	epd_free(t->t2);
	epd_free(t);
}

static void cache_retire(struct epd_table **slot)
{
	struct epd_table *t = *slot;

	if (!t)
		return;
	*slot = NULL;
	if (t->users)
		t->retired = true;
	else
		table_free(t);
}

static void table_put(struct epd_table *t)
{
	if (--t->users == 0 && t->retired)
		table_free(t);
}

static u8 state_idle(u8 level)
{
	return (u8)(level << 4 | level);
}

static bool stage_level(u8 state)
{
	u8 level = state >> 4;

	return level == 0 || level == 15 || level != (state & 15);
}

static void table_index(struct epd_table *ct)
{
	bool ok[16] = { false }, any = false;
	int f, i, nw, old, lv, d;

	for (i = 0; i < 256; i++) {
		for (f = 0; f < ct->n && !ct->drive[i]; f++)
			ct->drive[i] = ct->t[f * 256 + i] != 0;
		ct->dbits[i >> 3] |= (u8)(ct->drive[i] << (i & 7));
	}
	ct->t2 = epd_zalloc((size_t)ct->n * 64);
	for (i = 0; ct->t2 && i < ct->n * 256; i++) {
		if (ct->t[i] > 3) {
			epd_free(ct->t2);
			ct->t2 = NULL;
			break;
		}
		ct->t2[i >> 2] |= (u8)(ct->t[i] << 2 * (i & 3));
	}
	for (nw = 0; nw < 16; nw++)
		for (old = 0; old < 16; old++)
			if (old != nw && ct->drive[nw << 4 | old]) {
				ok[nw] = true;
				any = true;
			}
	for (lv = 0; lv < 16; lv++) {
		ct->target[lv] = (u8)lv;
		for (d = 0; any && d < 16; d++) {
			if (lv - d >= 0 && ok[lv - d]) {
				ct->target[lv] = (u8)(lv - d);
				break;
			}
			if (lv + d < 16 && ok[lv + d]) {
				ct->target[lv] = (u8)(lv + d);
				break;
			}
		}
	}
}

static int build_table(struct epd_engine *e, struct epd_table **slotp, int slot, bool full,
		       bool regal, int edge_level)
{
	struct epd_table *ct;
	bool mode14 = slot < 0;
	int nfr = mode14 ? 30 : epd_wbf_frames(&e->wf, e->t, slot), n, f, nw, old, fix;
	u8 *src, *p4 = NULL;

	if (nfr < 1)
		return -EINVAL;
	ct = epd_zalloc(sizeof(*ct));
	if (!ct)
		return -ENOMEM;
	src = epd_zalloc((size_t)nfr * 1024);
	ct->t = epd_zalloc((size_t)nfr * 256);
	if (!src || !ct->t) {
		n = -ENOMEM;
		goto out;
	}
	if (mode14) {
		n = epd_mode14_frames(src, (size_t)nfr * 1024);
	} else {
		n = epd_wbf_decode(&e->wf, e->t, slot, src, (size_t)nfr * 1024);
		fix = epd_wbf_fixup_variant(&e->wf, slot);
		if (n > 0 && fix >= 0)
			epd_regal_fixup(src, n, fix);
	}
	if (n < 0)
		goto out;
	if (regal) {
		for (f = 0; f < n; f++)
			for (nw = 0; nw < 16; nw++)
				for (old = 0; old < 16; old++) {
					bool edge = old == edge_level;
					int o5 = 2 * old + edge;

					ct->t[f * 256 + (nw << 4 | old)] = full || nw != old || edge ?
						src[f * 1024 + 2 * nw * 32 + o5] : 0;
				}
	} else {
		p4 = epd_zalloc((size_t)nfr * 256);
		if (!p4) {
			n = -ENOMEM;
			goto out;
		}
		n = epd_tables4(src, nfr, e->wf.levels, slot, &e->cfg.tables, ct->t, p4);
		if (n > 0 && !full)
			memcpy(ct->t, p4, (size_t)n * 256);
		ct->staged = slot == e->cfg.tables.a2_slot && e->cfg.tables.cut >= 3;
	}
	if (n > 0) {
		ct->n = (u16)n;
		table_index(ct);
	}
out:
	if (n < 0)
		table_free(ct);
	else
		*slotp = ct;
	epd_free(p4);
	epd_free(src);
	return n < 0 ? n : 0;
}

static int get_table(struct epd_engine *e, int mode, bool full, bool aa, struct epd_table **out)
{
	int slot = epd_mode_slot(e->wf.mode_version, mode), ret;
	bool regal = epd_mode_is_regal(mode);
	struct epd_table **ct;

	if (mode == 14) {
		ct = &e->mode14[full];
		slot = -1;
		regal = false;
		aa = false;
	} else {
		if (slot < 0 || slot >= e->wf.n_modes)
			return -EINVAL;
		aa &= regal;
		ct = cache_slot(e, e->t, slot, full, regal, aa);
	}
	if (!*ct) {
		ret = build_table(e, ct, slot, full, regal, aa ? epd_mode_edge_level(mode) : -1);
		if (ret)
			return ret;
	}
	*out = *ct;
	return 0;
}

static int build_halo(struct epd_engine *e, struct epd_table **slotp, u16 n_gc16)
{
	int slot = epd_mode_slot(e->wf.mode_version, 5), nfr = 0, n = 0, fix, f, k;
	struct epd_table *ct;
	u8 *src = NULL;

	ct = epd_zalloc(sizeof(*ct));
	if (!ct)
		return -ENOMEM;
	if (slot >= 0 && slot < e->wf.n_modes)
		nfr = epd_wbf_frames(&e->wf, e->t, slot);
	if (nfr > 0) {
		src = epd_zalloc((size_t)nfr * 1024);
		if (!src)
			goto nomem;
		n = epd_wbf_decode(&e->wf, e->t, slot, src, (size_t)nfr * 1024);
		fix = epd_wbf_fixup_variant(&e->wf, slot);
		if (n > 0 && fix >= 0)
			epd_regal_fixup(src, n, fix);
	}
	k = n < n_gc16 ? n : n_gc16;
	k = k < 30 ? k : 30;
	if (k > 0) {
		ct->t = epd_zalloc((size_t)k * 256);
		if (!ct->t)
			goto nomem;
		for (f = 0; f < k; f++)
			ct->t[f * 256 + (15 << 4 | 15)] = src[(size_t)(n - k + f) * 1024 + 30 * 32 + 31];
		ct->n = (u16)k;
		table_index(ct);
	}
	epd_free(src);
	*slotp = ct;
	return 0;
nomem:
	epd_free(src);
	table_free(ct);
	return -ENOMEM;
}

static struct epd_table *get_halo(struct epd_engine *e, const struct epd_update *u, const struct epd_table *table)
{
	struct epd_table **ct = &e->halo[e->t];

	if (!e->gu_aa || u->full || epd_mode_is_regal(u->mode) ||
	    epd_mode_slot(e->wf.mode_version, u->mode) != epd_mode_slot(e->wf.mode_version, EPD_MODE_GC16))
		return NULL;
	if (!*ct && build_halo(e, ct, table->n))
		return NULL;
	return (*ct)->drive[15 << 4 | 15] ? *ct : NULL;
}

/* at least n bytes, not zeroed: the smallest kept buffer that is large enough, or a new one */
static u8 *buf_get(struct epd_engine *e, size_t n, size_t *size)
{
	int i, best = -1;
	u8 *p;

	for (i = 0; i < EPD_SPARES; i++)
		if (e->spare[i] && e->spare_size[i] >= n && (best < 0 || e->spare_size[i] < e->spare_size[best]))
			best = i;
	if (best < 0) {
		*size = n;
		return epd_alloc(n);
	}
	p = e->spare[best];
	*size = e->spare_size[best];
	e->spare[best] = NULL;
	e->spare_total -= *size;
#ifdef EPD_POISON
	memset(p, 0xa5, *size);
#endif
	return p;
}

/* keeps up to two planes' worth; a larger buffer pushes out the smallest kept one */
static void buf_put(struct epd_engine *e, u8 *p, size_t size)
{
	size_t out = 0;
	int i, slot = -1;

	if (!p)
		return;
	for (i = 0; i < EPD_SPARES; i++) {
		if (!e->spare[i]) {
			slot = i;
			break;
		}
		if (e->spare_size[i] < size && (slot < 0 || e->spare_size[i] < e->spare_size[slot]))
			slot = i;
	}
	if (slot >= 0 && e->spare[slot])
		out = e->spare_size[slot];
	if (slot < 0 || e->spare_total - out + size > 2 * (size_t)e->w * e->h) {
		epd_free(p);
		return;
	}
	if (e->spare[slot]) {
		e->spare_total -= out;
		epd_free(e->spare[slot]);
	}
	e->spare[slot] = p;
	e->spare_size[slot] = size;
	e->spare_total += size;
}

static void req_free(struct epd_engine *e, struct epd_req *r)
{
	buf_put(e, r->target, r->target_size);
	buf_put(e, r->mask, r->mask_size);
	epd_free(r);
}

static void marker_complete(struct epd_engine *e, u32 marker)
{
	struct epd_req *r;
	int i;

	for (i = 0; i < EPD_NLUTS; i++)
		if (e->lut[i].active && e->lut[i].marker == marker)
			return;
	for (r = e->wait_head; r; r = r->next)
		if (r->upd.marker == marker)
			return;
	if (e->cfg.marker_done)
		e->cfg.marker_done(e->cfg.ctx, marker);
}

static void wait_append(struct epd_engine *e, struct epd_req *r)
{
	struct epd_req **pp = &e->wait_head;

	while (*pp && (*pp)->seq < r->seq)
		pp = &(*pp)->next;
	r->next = *pp;
	*pp = r;
}

static bool older_overlaps(const struct epd_engine *e, const struct epd_req *r)
{
	const struct epd_update *u = &r->upd;
	const struct epd_req *w;

	for (w = e->wait_head; w && w->seq < r->seq; w = w->next) {
		const struct epd_update *o = &w->upd;

		if ((u32)o->left + w->x0 < (u32)u->left + r->x1 && (u32)u->left + r->x0 < (u32)o->left + w->x1 &&
		    (u32)o->top + w->y0 < (u32)u->top + r->y1 && (u32)u->top + r->y0 < (u32)o->top + w->y1)
			return true;
	}
	return false;
}

struct claim {
	int lut;
	int n;
	u16 y0, y1, x0, x1;
};

static int free_lut(const struct epd_engine *e, int skip)
{
	int i;

	for (i = 0; i < EPD_NLUTS; i++)
		if (!e->lut[i].active && i != skip)
			return i;
	return -1;
}

static void claim_span(struct claim *c, u32 n, u32 x0, u32 x1, u32 y)
{
	if (!n)
		return;
	c->n += (int)n;
	c->y0 = (u16)(y < c->y0 ? y : c->y0);
	c->y1 = (u16)(y + 1 > c->y1 ? y + 1 : c->y1);
	c->x0 = (u16)(x0 < c->x0 ? x0 : c->x0);
	c->x1 = (u16)(x1 > c->x1 ? x1 : c->x1);
}

static void claim_add(struct claim *c, u32 x, u32 y)
{
	claim_span(c, 1, x, x + 1, y);
}

static struct epd_lut *activate(struct epd_engine *e, const struct claim *c, struct epd_table *table,
				u32 left, u32 top, u32 marker)
{
	struct epd_lut *l = &e->lut[c->lut];

	memset(l, 0, sizeof(*l));
	l->active = true;
	l->marker = marker;
	l->table = table;
	table->users++;
	l->y0 = (u16)(top + c->y0);
	l->y1 = (u16)(top + c->y1);
	l->x0 = (u16)(left + c->x0);
	l->x1 = (u16)(left + c->x1);
	l->seq = e->seq++;
	e->active++;
	return l;
}

static void activate_update(struct epd_engine *e, const struct claim *c, struct epd_table *table,
			    const struct epd_update *u, int mode, bool repeat)
{
	struct epd_lut *l = activate(e, c, table, u->left, u->top, u->marker);

	l->mode = mode;
	l->full = mode == u->mode ? u->full : true;
	l->repeat = repeat && table->staged;
}

#define MASK_TODO	EPD_MASK_TODO
#define MASK_EDGE	EPD_MASK_EDGE
#define AA_NEAR		0
#define AA_EDGE		15
#define AA_OTHER	16

static bool has_edges(const struct epd_engine *e, int mode)
{
	return epd_mode_is_regal(mode) && (epd_mode_edge_level(mode) == 15 || e->night_edges);
}

static bool enter_leave(const struct epd_engine *e, int mode)
{
	return !e->aa_all && epd_mode_is_regal(mode) && epd_mode_edge_level(mode) == 15;
}

/* a pixel more on each side, within the screen; grey8 holds the frame there too (the plane does) */
static void grow(const struct epd_engine *e, struct epd_update *u)
{
	u32 x0 = u->left ? u->left - 1u : 0, y0 = u->top ? u->top - 1u : 0;
	u32 x1 = (u32)u->left + u->width, y1 = (u32)u->top + u->height;

	x1 = x1 < e->w ? x1 + 1 : x1;
	y1 = y1 < e->h ? y1 + 1 : y1;
	u->left = (u16)x0;
	u->top = (u16)y0;
	u->width = (u16)(x1 - x0);
	u->height = (u16)(y1 - y0);
}

/* the pixel of the border grow() added at x, y takes part only for a pulse or a change */
static void border_px(const struct epd_engine *e, struct epd_req *r, u32 x, u32 y)
{
	const struct epd_update *u = &r->upd;
	size_t i = (size_t)y * u->width + x;

	if (!(r->mask[i] & MASK_EDGE) && r->target[i] == e->state[(size_t)(u->top + y) * e->w + u->left + x] >> 4)
		r->mask[i] = 0;
}

/*
 * Stock's Regal edges (onyx_do_aa_processing_v2 marks white targets next to dark ones and keeps the mark per
 * pixel): a pixel white before and after is pulsed when it gets its first dark neighbour or loses its last.
 * Neighbours outside the request count at their current level. in is the request before grow().
 */
static void regal_edge_mark(struct epd_engine *e, struct epd_req *r, const struct epd_update *in)
{
	EPD_SIMD_STATE;
	const struct epd_update *u = &r->upd;
	u32 bw = u->width + 2u, ix0 = in->left - u->left, ix1 = ix0 + in->width, x, y;
	size_t n = (size_t)u->width * u->height, i = 0;
	bool neon = neon_merge(e);
	u8 *bits = e->mark;

	if (neon)
		epd_simd_begin();
	for (y = 0; y < u->height + 2u; y++) {
		int ay = (int)u->top + (int)y - 1;
		u8 *b = bits + (size_t)y * bw;
		const u8 *state;

		if (ay < 0 || ay >= (int)e->h) {
			memset(b, 0, bw);
			continue;
		}
		state = e->state + (size_t)ay * e->w + u->left;
		b[0] = u->left ? epd_edge_bits(state[-1] >> 4, state[-1] >> 4) : 0;
		b[bw - 1] = 0;
		if ((u32)u->left + u->width < e->w)
			b[bw - 1] = epd_edge_bits(state[u->width] >> 4, state[u->width] >> 4);
		x = 0;
		if (y && y <= u->height) {
			const u8 *target = r->target + (size_t)(y - 1) * u->width;

#ifdef EPD_NEON
			if (neon)
				x = epd_edge_bits_row_neon(state, target, b + 1, u->width);
#endif
			for (; x < u->width; x++)
				b[1 + x] = epd_edge_bits(state[x] >> 4, target[x]);
		} else {
			for (; x < u->width; x++)
				b[1 + x] = epd_edge_bits(state[x] >> 4, state[x] >> 4);
		}
	}
#ifdef EPD_NEON
	if (neon) {
		epd_regal_edge_mark_neon(bits + bw + 1, bw, u->width, u->height, r->mask);
		i = epd_aa_mask_neon(r->mask, n);
	} else {
		epd_regal_edge_mark(bits + bw + 1, bw, u->width, u->height, r->mask);
	}
#else
	epd_regal_edge_mark(bits + bw + 1, bw, u->width, u->height, r->mask);
#endif
	if (neon)
		epd_simd_end();
	for (; i < n; i++)
		r->mask[i] = (u8)(MASK_TODO | (r->mask[i] ? MASK_EDGE : 0));
	for (y = 0; y < u->height; y++) {
		if (u->top + y < in->top || u->top + y >= in->top + in->height) {
			for (x = 0; x < u->width; x++)
				border_px(e, r, x, y);
			continue;
		}
		if (ix0)
			border_px(e, r, 0, y);
		if (ix1 < u->width)
			border_px(e, r, u->width - 1u, y);
	}
}

static void regal_aa_mark(struct epd_engine *e, struct epd_req *r)
{
	EPD_SIMD_STATE;
	const struct epd_update *u = &r->upd;
	size_t n = (size_t)u->width * u->height, i = 0;
	u8 edge = epd_mode_edge_level(u->mode);
	u32 x, y;

	if (neon_merge(e))
		epd_simd_begin();
	for (y = 0; y < u->height; y++) {
		const u8 *state = e->state + (size_t)(u->top + y) * e->w + u->left;
		const u8 *target = r->target + (size_t)y * u->width;
		u8 *kind = e->mark + (size_t)y * u->width;

		x = 0;
#ifdef EPD_NEON
		if (neon_merge(e))
			x = epd_aa_kind_row_neon(state, target, kind, u->width, e->aa_all, edge, AA_EDGE, AA_NEAR,
						 AA_OTHER);
#endif
		for (; x < u->width; x++) {
			u8 level = state[x] >> 4;

			kind[x] = level == edge ? AA_EDGE : e->aa_all || target[x] != level ? AA_NEAR : AA_OTHER;
		}
	}
	if (neon_merge(e))
		epd_simd_end();
#ifdef EPD_NEON
	if (u->width >= 2 && u->height >= 2) {
		epd_simd_begin();
		epd_regal_aa_mark_neon(e->mark, u->width, u->width, u->height, r->mask);
		epd_simd_end();
	} else {
		epd_regal_aa_mark(e->mark, u->width, u->width, u->height, r->mask);
	}
	if (neon_merge(e)) {
		epd_simd_begin();
		i = epd_aa_mask_neon(r->mask, n);
		epd_simd_end();
	}
#else
	epd_regal_aa_mark(e->mark, u->width, u->width, u->height, r->mask);
#endif
	for (; i < n; i++)
		r->mask[i] = (u8)(MASK_TODO | (r->mask[i] ? MASK_EDGE : 0));
}

struct merge_run {
	struct epd_table *table, *aat, *fallback;
	struct claim c, ca, busy;
	const u8 *want;
	bool aa, older;
};

/* the pixels of row ay, from x0 to x1, that src (or src beside them) marks: to the halo if idle and white */
static void halo_row(struct epd_engine *e, struct claim *h, const u8 *src, u32 ay, u32 x0, u32 x1, bool beside)
{
	const u8 *state = e->state + (size_t)ay * e->w;
	u8 *owner = e->owner + (size_t)ay * e->w;
	u32 x = x0;

#ifdef EPD_NEON
	if (neon_merge(e)) {
		u32 n = 0, a = ~0u, b = 0;

		x += epd_halo_row_neon(src + x0, state + x0, owner + x0, x1 - x0, (u8)h->lut, beside, &n, &a, &b);
		claim_span(h, n, x0 + a, x0 + b, ay);
	}
#endif
	for (; x < x1; x++) {
		if (!(beside ? src[(int)x - 1] | src[x + 1] : src[x]) || owner[x] != EPD_IDLE || state[x] != 0xff)
			continue;
		owner[x] = (u8)h->lut;
		claim_add(h, x, ay);
	}
}

/*
 * The sources are c's pixels turning white; a row of them at a time, the idle white pixels above, below and beside
 * each go to the halo h
 */
static void halo_claim(struct epd_engine *e, const struct epd_req *r, const struct claim *c, struct claim *h)
{
	EPD_SIMD_STATE;
	const struct epd_update *u = &r->upd;
	u32 x0 = (u32)u->left + c->x0, x1 = (u32)u->left + c->x1, y;
	u8 *src = e->halo_src + 32;

	memset(e->halo_src, 0, e->w + 64u);
	epd_simd_begin();
	for (y = c->y0; y < c->y1; y++) {
		u32 ay = (u32)u->top + y, x = x0;
		const u8 *state = e->state + (size_t)ay * e->w, *owner = e->owner + (size_t)ay * e->w;

#ifdef EPD_NEON
		if (neon_merge(e))
			x += epd_halo_src_row_neon(state + x0, owner + x0, src + x0, x1 - x0, (u8)c->lut);
#endif
		for (; x < x1; x++)
			src[x] = owner[x] == c->lut && state[x] >> 4 == 15 && (state[x] & 15) != 15 ? 0xff : 0;
		if (ay)
			halo_row(e, h, src, ay - 1, x0, x1, false);
		halo_row(e, h, src, ay, x0 ? x0 - 1 : 0, x1 < e->w ? x1 + 1 : e->w, true);
		if (ay + 1 < e->h)
			halo_row(e, h, src, ay + 1, x0, x1, false);
	}
	epd_simd_end();
}

static void merge_span(struct epd_engine *e, struct epd_req *r, struct merge_run *m, u32 y, u32 x, u32 xe)
{
	const struct epd_update *u = &r->upd;
	size_t row = (size_t)(u->top + y) * e->w + u->left;
	size_t rrow = (size_t)y * u->width;

	for (; x < xe; x++) {
		size_t p = row + x;
		bool edge = m->aa && (r->mask[rrow + x] & MASK_EDGE);
		struct epd_table *tab = edge ? m->aat : m->table;
		struct claim *cl = edge ? &m->ca : &m->c;
		u8 o, tgt, cur, idx;

		if (!r->mask[rrow + x])
			continue;
		o = e->owner[p];
		if (o != EPD_IDLE) {
			r->wait[o >> 6] |= 1ull << (o & 63);
			claim_add(&m->busy, x, y);
			continue;
		}
		if (m->want && m->want[x]) {
			r->wait_any = true;
			claim_add(&m->busy, x, y);
			continue;
		}
		tgt = r->target[rrow + x];
		cur = e->state[p] >> 4;
		idx = (u8)(tgt << 4 | cur);
		if (m->fallback && m->fallback->drive[idx] &&
		    (!tab->drive[idx] || (tab->staged && !stage_level(e->state[p])))) {
			tab = m->fallback;
			cl = &m->ca;
		}
		if (!tab->drive[idx] || (!u->full && !edge && cur == tgt)) {
			e->state[p] = state_idle(cur);
			r->mask[rrow + x] = 0;
			continue;
		}
		if (cl == &m->ca && m->ca.lut < 0)
			m->ca.lut = free_lut(e, m->c.lut);
		if (cl->lut < 0) {
			r->wait_any = true;
			claim_add(&m->busy, x, y);
			continue;
		}
		e->state[p] = idx;
		e->owner[p] = (u8)cl->lut;
		r->mask[rrow + x] = 0;
		claim_add(cl, x, y);
	}
}

/* where requests older than r still wait for a pixel of its row y, in e->want */
static const u8 *want_row(struct epd_engine *e, const struct epd_req *r, u32 y)
{
	const struct epd_update *u = &r->upd;
	u32 ay = (u32)u->top + y, ax0 = (u32)u->left + r->x0, ax1 = (u32)u->left + r->x1, i;
	const struct epd_req *w;

	memset(e->want + r->x0, 0, (size_t)r->x1 - r->x0);
	for (w = e->wait_head; w && w->seq < r->seq; w = w->next) {
		const struct epd_update *o = &w->upd;
		u32 a = (u32)o->left + w->x0, b = (u32)o->left + w->x1;
		const u8 *src;
		u8 *dst;

		a = a > ax0 ? a : ax0;
		b = b < ax1 ? b : ax1;
		if (a >= b || ay < (u32)o->top + w->y0 || ay >= (u32)o->top + w->y1)
			continue;
		dst = e->want + (a - u->left);
		src = w->mask + (size_t)(ay - o->top) * o->width + (a - o->left);
#ifdef EPD_NEON
		if (neon_merge(e)) {
			epd_or_row_neon(dst, src, b - a);
			continue;
		}
#endif
		for (i = 0; i < b - a; i++)
			dst[i] |= src[i];
	}
	return e->want;
}

#ifdef EPD_NEON

static void merge_row_neon(struct epd_engine *e, struct epd_req *r, struct merge_run *m, u32 y)
{
	const struct epd_update *u = &r->upd;
	size_t row = (size_t)(u->top + y) * e->w + u->left;
	size_t rrow = (size_t)y * u->width;
	struct epd_merge_row k = {
		.state = e->state + row, .owner = e->owner + row,
		.mask = r->mask + rrow, .target = r->target + rrow,
		.want = m->want,
		.drive = m->table->dbits,
		.drive_alt = m->aa ? m->aat->dbits : m->fallback ? m->fallback->dbits : NULL,
		.full = u->full, .staged = m->table->staged, .aa = m->aa,
		.wait = r->wait,
	};
	u32 x = r->x0, x1 = r->x1, stop;

	while (x < x1) {
		k.lut = m->c.lut;
		k.lut_alt = m->ca.lut;
		k.n = 0;
		k.n_alt = 0;
		k.nb = 0;
		k.x0 = ~0u;
		k.ax0 = ~0u;
		k.bx0 = ~0u;
		k.x1 = 0;
		k.ax1 = 0;
		k.bx1 = 0;
		stop = epd_merge_row_neon(&k, x, x1);
		claim_span(&m->c, k.n, k.x0, k.x1, y);
		claim_span(&m->ca, k.n_alt, k.ax0, k.ax1, y);
		claim_span(&m->busy, k.nb, k.bx0, k.bx1, y);
		x = stop + 16 < x1 ? stop + 16 : x1;
		merge_span(e, r, m, y, stop, x);
	}
	r->wait_any |= k.wait_any;
}
#endif

static int merge(struct epd_engine *e, struct epd_req *r)
{
	EPD_SIMD_STATE;
	const struct epd_update *u = &r->upd;
	struct epd_table *halo;
	struct merge_run m = {
		.c = { .y0 = 0xffff, .x0 = 0xffff }, .ca = { .lut = -1, .y0 = 0xffff, .x0 = 0xffff },
		.busy = { .lut = -1, .y0 = 0xffff, .x0 = 0xffff },
		.aa = has_edges(e, u->mode), .older = older_overlaps(e, r),
	};
	struct claim h = { .lut = -1, .y0 = 0xffff, .x0 = 0xffff };
	bool neon;
	int ret;
	u32 y;

	ret = get_table(e, u->mode, u->full, false, &m.table);
	if (!ret && m.aa)
		ret = get_table(e, u->mode, u->full, true, &m.aat);
	if (ret) {
		req_free(e, r);
		return ret;
	}
	if (u->mode == EPD_MODE_A2 && get_table(e, EPD_MODE_DU, true, false, &m.fallback))
		m.fallback = NULL;
	halo = get_halo(e, u, m.table);
	m.c.lut = free_lut(e, -1);
	r->wait[0] = 0;
	r->wait[1] = 0;
	r->wait_any = false;

	neon = neon_merge(e);
	if (neon)
		epd_simd_begin();
	for (y = r->y0; y < r->y1; y++) {
		m.want = m.older ? want_row(e, r, y) : NULL;
#ifdef EPD_NEON
		if (neon) {
			merge_row_neon(e, r, &m, y);
			continue;
		}
#endif
		merge_span(e, r, &m, y, r->x0, r->x1);
	}
	if (neon)
		epd_simd_end();

	if (halo && m.c.n && m.ca.lut < 0) {
		h.lut = free_lut(e, m.c.lut);
		if (h.lut >= 0)
			halo_claim(e, r, &m.c, &h);
	}
	if (m.c.n)
		activate_update(e, &m.c, m.table, u, u->mode, u->repeat);
	if (m.ca.n)
		activate_update(e, &m.ca, m.aa ? m.aat : m.fallback, u, m.aa ? u->mode : EPD_MODE_DU, false);
	if (h.n)
		activate(e, &h, halo, 0, 0, u->marker)->mode = u->mode;
	if (m.busy.n) {
		r->y0 = m.busy.y0;
		r->y1 = m.busy.y1;
		r->x0 = m.busy.x0;
		r->x1 = m.busy.x1;
		wait_append(e, r);
	} else {
		u32 marker = u->marker;

		req_free(e, r);
		if (!m.c.n && !m.ca.n)
			marker_complete(e, marker);
	}
	return 0;
}

static void supersede(struct epd_engine *e, const struct epd_update *u)
{
	u32 ux1 = (u32)u->left + u->width, uy1 = (u32)u->top + u->height;
	struct epd_req **pp, *w;

	for (pp = &e->wait_head; (w = *pp);) {
		const struct epd_update *o = &w->upd;
		u32 wx0 = (u32)o->left + w->x0, wx1 = (u32)o->left + w->x1;
		u32 wy0 = (u32)o->top + w->y0, wy1 = (u32)o->top + w->y1;
		u32 x0 = wx0 > u->left ? wx0 : u->left, x1 = wx1 < ux1 ? wx1 : ux1;
		u32 y0 = wy0 > u->top ? wy0 : u->top, y1 = wy1 < uy1 ? wy1 : uy1;
		u32 y;

		if (o->mode != u->mode || o->full != u->full || x0 >= x1 || y0 >= y1) {
			pp = &w->next;
			continue;
		}
		if (x0 == wx0 && x1 == wx1 && y0 == wy0 && y1 == wy1) {
			u32 marker = o->marker;

			*pp = w->next;
			req_free(e, w);
			marker_complete(e, marker);
			continue;
		}
		for (y = y0; y < y1; y++)
			memset(w->mask + (size_t)(y - o->top) * o->width + (x0 - o->left), 0, x1 - x0);
		pp = &w->next;
	}
}

static bool defer_a2(struct epd_engine *e, struct epd_req *r)
{
	const struct epd_update *u = &r->upd;
	u32 x1 = (u32)u->left + u->width, y1 = (u32)u->top + u->height;
	bool any = false;
	int i;

	if (!e->defer_a2 || u->mode != EPD_MODE_A2)
		return false;
	for (i = 0; i < EPD_NLUTS; i++) {
		const struct epd_lut *l = &e->lut[i];

		if (!l->active || l->mode != EPD_MODE_A2 || l->x0 >= x1 || l->x1 <= u->left ||
		    l->y0 >= y1 || l->y1 <= u->top)
			continue;
		r->wait[i >> 6] |= 1ull << (i & 63);
		any = true;
	}
	return any;
}

int epd_engine_submit(struct epd_engine *e, const struct epd_update *in, const u8 *grey8,
		      size_t stride)
{
	EPD_SIMD_STATE;
	struct epd_update g = *in;
	const struct epd_update *u = &g;
	struct epd_table *table;
	struct epd_req *r;
	size_t n;
	u32 x, y;
	int ret;

	if ((u32)in->top + in->height > e->h || (u32)in->left + in->width > e->w)
		return -EINVAL;
	ret = get_table(e, in->mode, in->full, false, &table);
	if (ret)
		return ret;
	if (enter_leave(e, in->mode) && !in->full)
		grow(e, &g);
	n = (size_t)u->width * u->height;
	r = epd_zalloc(sizeof(*r));
	if (!r)
		return -ENOMEM;
	r->upd = *u;
	r->target = buf_get(e, n, &r->target_size);
	r->mask = buf_get(e, n, &r->mask_size);
	if (!r->target || !r->mask) {
		req_free(e, r);
		return -ENOMEM;
	}
	if (neon_merge(e))
		epd_simd_begin();
	for (y = 0; y < u->height; y++) {
		const u8 *src = grey8 + (size_t)(u->top + y) * stride + u->left;
		u8 *dst = r->target + (size_t)y * u->width;

		x = 0;
#ifdef EPD_NEON
		if (neon_merge(e))
			x = epd_target_row_neon(src, dst, u->width, table->target);
#endif
		for (; x < u->width; x++)
			dst[x] = table->target[src[x] >> 4];
	}
	if (neon_merge(e))
		epd_simd_end();
	if (enter_leave(e, u->mode))
		regal_edge_mark(e, r, in);
	else if (has_edges(e, u->mode))
		regal_aa_mark(e, r);
	else
		memset(r->mask, MASK_TODO, n);
	r->y1 = u->height;
	r->x1 = u->width;
	r->seq = e->req_seq++;
	supersede(e, u);
	if (defer_a2(e, r)) {
		wait_append(e, r);
		return 0;
	}
	return merge(e, r);
}

bool epd_engine_busy(const struct epd_engine *e)
{
	return e->active || e->wait_head;
}

bool epd_engine_busy_at(const struct epd_engine *e, const struct epd_update *u)
{
	u32 x0 = u->left, y0 = u->top, x1 = x0 + u->width, y1 = y0 + u->height;
	const struct epd_req *w;
	int i;

	for (i = 0; i < EPD_NLUTS; i++) {
		const struct epd_lut *l = &e->lut[i];

		if (l->active && l->x0 < x1 && x0 < l->x1 && l->y0 < y1 && y0 < l->y1)
			return true;
	}
	for (w = e->wait_head; w; w = w->next) {
		const struct epd_update *o = &w->upd;

		if ((u32)o->left + w->x0 < x1 && x0 < (u32)o->left + w->x1 && (u32)o->top + w->y0 < y1 &&
		    y0 < (u32)o->top + w->y1)
			return true;
	}
	return false;
}

static void release_owner(struct epd_engine *e, const struct epd_lut *l, u8 id)
{
	EPD_SIMD_STATE;
	u32 y, x, n = l->x1 - l->x0;
	bool staged = l->table->staged;

	if (neon_merge(e))
		epd_simd_begin();
	for (y = l->y0; y < l->y1; y++) {
		u8 *o = e->owner + (size_t)y * e->w + l->x0;
		u8 *s = e->state + (size_t)y * e->w + l->x0;

		x = 0;
#ifdef EPD_NEON
		if (neon_merge(e))
			x = epd_release_row_neon(s, o, n, id, staged);
#endif
		if (!staged) {
			for (; x < n; x++) {
				bool mine = o[x] == id;

				s[x] = mine ? (u8)((s[x] & 0xf0) | s[x] >> 4) : s[x];
				o[x] = mine ? EPD_IDLE : o[x];
			}
			continue;
		}
		for (; x < n; x++) {
			u8 tgt = s[x] >> 4, level;

			if (o[x] != id)
				continue;
			level = epd_a2_level(tgt, s[x] & 15);
			s[x] = (u8)(level << 4 | tgt);
			o[x] = EPD_IDLE;
		}
	}
	if (neon_merge(e))
		epd_simd_end();
}

static void touch_up(struct epd_engine *e, const struct epd_table *table, struct claim *c, u32 x, u32 y,
		     bool white)
{
	u8 at = white ? 0xff : 0x00, idx = white ? 0xf8 : 0x07;
	u32 qx, qy;

	if (!table->drive[idx])
		return;
	for (qy = y ? y - 1 : y; qy <= y + 1 && qy < e->h; qy++)
		for (qx = x ? x - 1 : x; qx <= x + 1 && qx < e->w; qx++) {
			size_t q = (size_t)qy * e->w + qx;

			if (e->owner[q] != EPD_IDLE || e->state[q] != at)
				continue;
			e->state[q] = idx;
			e->owner[q] = (u8)c->lut;
			claim_add(c, qx, qy);
		}
}

static void repeat_span(struct epd_engine *e, const struct epd_table *table, struct claim *c, u32 y, u32 x, u32 xe)
{
	size_t row = (size_t)y * e->w;

	for (; x < xe; x++) {
		u8 s = e->state[row + x], idx = (u8)(s << 4 | s >> 4);

		if (e->owner[row + x] != EPD_IDLE || s >> 4 == (s & 15))
			continue;
		if (c->lut < 0 || !table->drive[idx]) {
			e->state[row + x] = state_idle(s >> 4);
			continue;
		}
		e->state[row + x] = idx;
		e->owner[row + x] = (u8)c->lut;
		claim_add(c, x, y);
		if (s == 0xef || s == 0x10)
			touch_up(e, table, c, x, y, s == 0xef);
	}
}

#ifdef EPD_NEON
static void repeat_row_neon(struct epd_engine *e, const struct epd_table *table, struct claim *c, u32 y, u32 x,
			    u32 xe)
{
	size_t row = (size_t)y * e->w;
	struct epd_repeat_row k = {
		.state = e->state + row, .owner = e->owner + row,
		.drive = c->lut < 0 ? e->zero : table->dbits, .lut = c->lut,
	};
	u32 stop, i;

	while (x < xe) {
		k.n = 0;
		k.x0 = ~0u;
		k.x1 = 0;
		stop = epd_repeat_row_neon(&k, x, xe);
		claim_span(c, k.n, k.x0, k.x1, y);
		x = stop + 16 < xe ? stop + 16 : xe;
		if (!k.touch) {
			repeat_span(e, table, c, y, stop, x);
			continue;
		}
		for (i = 0; i < 16; i++)
			if (k.touch >> (4 * i) & 1)
				touch_up(e, table, c, stop + i, y, e->state[row + stop + i] == 0xfe);
	}
}
#endif

static void repeat(struct epd_engine *e, const struct epd_lut *l)
{
	EPD_SIMD_STATE;
	struct claim c = { .lut = free_lut(e, -1), .y0 = 0xffff, .x0 = 0xffff };
	struct epd_table *table = NULL;
	struct epd_lut *next;
	u32 y;

	if (c.lut >= 0 && get_table(e, l->mode, l->full, false, &table))
		c.lut = -1;
	if (neon_merge(e))
		epd_simd_begin();
	for (y = l->y0; y < l->y1; y++) {
#ifdef EPD_NEON
		if (neon_merge(e)) {
			repeat_row_neon(e, table, &c, y, l->x0, l->x1);
			continue;
		}
#endif
		repeat_span(e, table, &c, y, l->x0, l->x1);
	}
	if (neon_merge(e))
		epd_simd_end();
	if (!c.n || !table)
		return;
	next = activate(e, &c, table, 0, 0, l->marker);
	next->mode = l->mode;
	next->full = l->full;
	next->repeat = true;
	next->quiet = true;
}

static void clear_words(u32 *row, u32 from, u32 to)
{
	for (; from < to; from++)
		row[from] &= ~0xffffu;
}

void epd_row_scalar(const u8 *state, const u8 *owner, const u8 *const *cur, u32 *out, u32 npix, bool swap)
{
	epd_row_pack(state, owner, cur, out, npix, swap);
}

#ifdef EPD_NEON
#define epd_row epd_row_neon
#else
#define epd_row epd_row_scalar
#endif

#define ROW_LUTS	4

/* packs the row with a lookup per LUT if at most ROW_LUTS of the active LUTs on[] reach it; false if it can't */
static bool row_luts(const struct epd_engine *e, const u8 *on, int non, u32 y, const u8 *state, const u8 *owner,
		     u32 *out, u32 npix)
{
#ifdef EPD_NEON
	const u8 *t2[ROW_LUTS];
	u8 ids[ROW_LUTS];
	int i, n = 0;

	if (npix % 16)
		return false;
	for (i = 0; i < non; i++) {
		const struct epd_lut *l = &e->lut[on[i]];

		if (y < l->y0 || y >= l->y1)
			continue;
		if (n == ROW_LUTS || !l->table->t2)
			return false;
		ids[n] = on[i];
		t2[n++] = l->table->t2 + (size_t)l->frame * 64;
	}
	if (!n)
		return false;
	epd_row_luts_neon(state, owner, out, npix, ids, t2, n, e->swap);
	return true;
#else
	(void)e;
	(void)on;
	(void)non;
	(void)y;
	(void)state;
	(void)owner;
	(void)out;
	(void)npix;
	return false;
#endif
}

int epd_engine_tick(struct epd_engine *e, u32 *buf)
{
	EPD_SIMD_STATE;
	const struct epd_timing *t = e->cfg.timing;
	u32 lt = epd_lt(t), start = epd_data_start(t), y;
	const u8 **cur = e->cur;
	int *finished = e->finished;
	u32 x0 = 0xffff, x1 = 0;
	int nfin = 0, i, j;
	struct epd_req *ready = NULL, **ready_tail = &ready, **pp, *r;
	u8 *act = e->row_act, *had = e->row_now;
	u8 on[EPD_NLUTS];
	int non = 0;
	bool all;

	if (!epd_engine_busy(e))
		return 0;

	all = buf != e->last_buf;
	memset(act, 0, e->h);
	for (i = 0; i <= EPD_IDLE; i++)
		cur[i] = e->zero;
	for (i = 0; i < EPD_NLUTS; i++) {
		struct epd_lut *l = &e->lut[i];

		if (!l->active)
			continue;
		cur[i] = l->table->t + (size_t)l->frame * 256;
		on[non++] = (u8)i;
		memset(act + l->y0, 1, (size_t)l->y1 - l->y0);
		x0 = l->x0 < x0 ? l->x0 : x0;
		x1 = l->x1 > x1 ? l->x1 : x1;
	}
	x0 &= ~15u;
	x1 = (x1 + 15) & ~15u;
	if (x1 > e->w)
		x1 = e->w;
	e->row_act = had;
	e->row_now = act;
	e->last_buf = buf;
	epd_simd_begin();
	for (y = 0; y < e->h; y++) {
		u32 *row = buf + start + (size_t)y * lt;
		size_t p = (size_t)y * e->w;

		if (!act[y]) {
			if (all || had[y])
				clear_words(row, 0, e->w / 8u);
			continue;
		}
		clear_words(row, 0, x0 / 8);
		if (!row_luts(e, on, non, y, e->state + p + x0, e->owner + p + x0, row + x0 / 8, x1 - x0))
			epd_row(e->state + p + x0, e->owner + p + x0, cur, row + x0 / 8, x1 - x0, e->swap);
		clear_words(row, x1 / 8, e->w / 8u);
	}
	epd_simd_end();

	for (i = 0; i < EPD_NLUTS; i++) {
		struct epd_lut *l = &e->lut[i];

		if (l->active && ++l->frame == l->table->n)
			finished[nfin++] = i;
	}
	for (i = 1; i < nfin; i++)
		for (j = i; j > 0 && e->lut[finished[j]].seq < e->lut[finished[j - 1]].seq; j--) {
			int tmp = finished[j];

			finished[j] = finished[j - 1];
			finished[j - 1] = tmp;
		}
	for (i = 0; i < nfin; i++) {
		struct epd_lut *l = &e->lut[finished[i]];

		release_owner(e, l, (u8)finished[i]);
		table_put(l->table);
		l->active = false;
		e->active--;
		e->done[i] = *l;
		if (!l->quiet)
			marker_complete(e, l->marker);
	}
	if (!nfin)
		return 1;

	for (pp = &e->wait_head; (r = *pp);) {
		bool wait = false;

		for (i = 0; i < EPD_NLUTS && !wait; i++)
			wait = lut_bit(r->wait, i) && e->lut[i].active;
		if (wait) {
			pp = &r->next;
			continue;
		}
		*pp = r->next;
		r->next = NULL;
		*ready_tail = r;
		ready_tail = &r->next;
	}
	while (ready) {
		u32 marker;

		r = ready;
		ready = r->next;
		marker = r->upd.marker;
		if (merge(e, r))
			marker_complete(e, marker);
	}
	for (i = 0; i < nfin; i++)
		if (e->done[i].repeat)
			repeat(e, &e->done[i]);
	return 1;
}

int epd_engine_mode_frames(struct epd_engine *e, int mode, bool full)
{
	struct epd_table *table;
	int ret = get_table(e, mode, full, false, &table);

	return ret ? ret : table->n;
}

int epd_engine_frame_rate(const struct epd_engine *e)
{
	return e->wf.frame_rate;
}

int epd_engine_level(const struct epd_engine *e, u32 x, u32 y)
{
	return x < e->w && y < e->h ? e->state[(size_t)y * e->w + x] >> 4 : -EINVAL;
}

int epd_engine_set_temp_mc(struct epd_engine *e, int temp_mc)
{
	int t = epd_temp_index_hyst(&e->wf, e->t, temp_mc);
	size_t per_t = (size_t)e->wf.n_modes * CACHE_VARIANTS, i;

	if (t != e->t) {
		for (i = 0; i < (size_t)e->wf.n_temps * per_t; i++)
			if (i / per_t == (size_t)e->t)
				cache_retire(&e->cache[i]);
		cache_retire(&e->halo[e->t]);
		e->t = t;
	}
	return 0;
}

void epd_engine_temp_range(const struct epd_engine *e, int *lo, int *hi)
{
	*lo = e->wf.temp_bounds[e->t];
	*hi = e->wf.temp_bounds[e->t + 1];
}

int epd_engine_set_cut(struct epd_engine *e, int cut)
{
	int slots[2] = { e->cfg.tables.a2_slot, e->cfg.tables.du_slot }, t, k, v;

	if (cut < 0 || cut > 255)
		return -EINVAL;
	e->cfg.tables.cut = (u8)cut;
	for (t = 0; t < e->wf.n_temps; t++)
		for (k = 0; k < 2; k++)
			if (slots[k] >= 0 && slots[k] < e->wf.n_modes)
				for (v = 0; v < CACHE_VARIANTS; v++)
					cache_retire(&e->cache[(t * e->wf.n_modes + slots[k]) * CACHE_VARIANTS + v]);
	return 0;
}

void epd_engine_set_aa_all(struct epd_engine *e, bool all)
{
	e->aa_all = all;
}

void epd_engine_set_night_edges(struct epd_engine *e, bool on)
{
	e->night_edges = on;
}

void epd_engine_set_gu_aa(struct epd_engine *e, bool on)
{
	e->gu_aa = on;
}

void epd_engine_set_defer_a2(struct epd_engine *e, bool on)
{
	e->defer_a2 = on;
}

void epd_engine_set_swap(struct epd_engine *e, bool on)
{
	e->swap = on;
}

void epd_engine_set_neon_merge(struct epd_engine *e, bool on)
{
	e->neon_merge = on;
}

const u8 *epd_engine_rows(const struct epd_engine *e)
{
	return e->row_now;
}

struct epd_engine *epd_engine_create(const struct epd_engine_cfg *cfg, const u8 *wbf, size_t size,
				     int *err)
{
	struct epd_engine *e;
	size_t px;
	int ret;

	e = epd_zalloc(sizeof(*e));
	if (!e) {
		*err = -ENOMEM;
		return NULL;
	}
	e->cfg = *cfg;
	ret = epd_wbf_parse(&e->wf, wbf, size);
	if (ret)
		goto err_free;
	ret = -EINVAL;
	if (e->wf.levels != 32 || cfg->timing->width % 8)
		goto err_wbf;
	e->cfg.tables.a2_slot = epd_mode_slot(e->wf.mode_version, 4);
	e->cfg.tables.du_slot = epd_mode_slot(e->wf.mode_version, 1);
	e->t = epd_temp_index(&e->wf, cfg->temp_c);
	e->w = cfg->timing->width;
	e->h = cfg->timing->height;
	px = (size_t)e->w * e->h;
	ret = -ENOMEM;
	e->state = epd_zalloc(px);
	e->owner = epd_zalloc(px);
	e->cache = epd_zalloc(sizeof(*e->cache) * e->wf.n_temps * e->wf.n_modes * CACHE_VARIANTS);
	e->halo = epd_zalloc(sizeof(*e->halo) * e->wf.n_temps);
	e->mark = epd_zalloc((size_t)(e->w + 2) * (e->h + 2));
	e->row_now = epd_zalloc(e->h);
	e->row_act = epd_zalloc(e->h);
	e->want = epd_zalloc(e->w);
	e->halo_src = epd_zalloc(e->w + 64u);
	if (!e->state || !e->owner || !e->cache || !e->halo || !e->mark || !e->row_now || !e->row_act || !e->want ||
	    !e->halo_src)
		goto err_mem;
	memset(e->owner, EPD_IDLE, px);
	return e;

err_mem:
	epd_free(e->state);
	epd_free(e->owner);
	epd_free(e->mark);
	epd_free(e->row_now);
	epd_free(e->row_act);
	epd_free(e->want);
	epd_free(e->halo_src);
	epd_free(e->cache);
	epd_free(e->halo);
err_wbf:
	epd_wbf_release(&e->wf);
err_free:
	epd_free(e);
	*err = ret;
	return NULL;
}

void epd_engine_destroy(struct epd_engine *e)
{
	struct epd_req *r;
	size_t k, n;
	int i;

	if (!e)
		return;
	while ((r = e->wait_head)) {
		e->wait_head = r->next;
		req_free(e, r);
	}
	for (i = 0; i < EPD_SPARES; i++)
		epd_free(e->spare[i]);
	for (i = 0; i < EPD_NLUTS; i++)
		if (e->lut[i].active)
			table_put(e->lut[i].table);
	n = (size_t)e->wf.n_temps * e->wf.n_modes * CACHE_VARIANTS;
	for (k = 0; k < n; k++)
		cache_retire(&e->cache[k]);
	for (k = 0; k < e->wf.n_temps; k++)
		cache_retire(&e->halo[k]);
	cache_retire(&e->mode14[0]);
	cache_retire(&e->mode14[1]);
	epd_free(e->cache);
	epd_free(e->halo);
	epd_free(e->state);
	epd_free(e->owner);
	epd_free(e->mark);
	epd_free(e->row_now);
	epd_free(e->row_act);
	epd_free(e->want);
	epd_free(e->halo_src);
	epd_wbf_release(&e->wf);
	epd_free(e);
}
