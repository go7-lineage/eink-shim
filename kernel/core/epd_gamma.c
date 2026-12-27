// SPDX-License-Identifier: GPL-2.0-only
#include "epd_gamma.h"

#define BLACK_MAX	127u
#define GAMMA_MIN	25u
#define GAMMA_MAX	400u
#define WHITE_MIN	128u
#define WHITE_MAX	255u
#define LOG_FRAC	28

const u8 epd_lut_invert[256] = {
	255, 254, 253, 252, 251, 250, 249, 248, 247, 246, 245, 244, 243, 242, 241, 240,
	239, 238, 237, 236, 235, 234, 233, 232, 231, 230, 229, 228, 227, 226, 225, 224,
	223, 222, 221, 220, 219, 218, 217, 216, 215, 214, 213, 212, 211, 210, 209, 208,
	207, 206, 205, 204, 203, 202, 201, 200, 199, 198, 197, 196, 195, 194, 193, 192,
	191, 190, 189, 188, 187, 186, 185, 184, 183, 182, 181, 180, 179, 178, 177, 176,
	175, 174, 173, 172, 171, 170, 169, 168, 167, 166, 165, 164, 163, 162, 161, 160,
	159, 158, 157, 156, 155, 154, 153, 152, 151, 150, 149, 148, 147, 146, 145, 144,
	143, 142, 141, 140, 139, 138, 137, 136, 135, 134, 133, 132, 131, 130, 129, 128,
	127, 126, 125, 124, 123, 122, 121, 120, 119, 118, 117, 116, 115, 114, 113, 112,
	111, 110, 109, 108, 107, 106, 105, 104, 103, 102, 101, 100, 99, 98, 97, 96,
	95, 94, 93, 92, 91, 90, 89, 88, 87, 86, 85, 84, 83, 82, 81, 80,
	79, 78, 77, 76, 75, 74, 73, 72, 71, 70, 69, 68, 67, 66, 65, 64,
	63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48,
	47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 32,
	31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16,
	15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
};

static bool is_sep(char c)
{
	return c == ' ' || c == '\t' || c == '\n';
}

static const char *parse_u32(const char *s, u32 *v)
{
	const char *start;
	u32 n = 0;

	while (is_sep(*s))
		s++;
	start = s;
	for (; *s >= '0' && *s <= '9'; s++) {
		if (n > 9999)
			return NULL;
		n = n * 10 + (u32)(*s - '0');
	}
	if (s == start || (*s && !is_sep(*s)))
		return NULL;
	*v = n;
	return s;
}

int epd_levels_parse(const char *s, struct epd_levels *out)
{
	u32 v[3];
	size_t i;

	for (i = 0; i < ARRAY_SIZE(v); i++) {
		s = parse_u32(s, &v[i]);
		if (!s)
			return -EINVAL;
	}
	while (is_sep(*s))
		s++;
	if (*s || v[0] > BLACK_MAX || v[1] < GAMMA_MIN || v[1] > GAMMA_MAX || v[2] < WHITE_MIN || v[2] > WHITE_MAX)
		return -EINVAL;
	out->black = v[0];
	out->gamma = v[1];
	out->white = v[2];
	return 0;
}

bool epd_levels_identity(const struct epd_levels *l)
{
	return l->black == 0 && l->gamma == 100 && l->white == WHITE_MAX;
}

static u64 log2_fix(u32 n)
{
	u64 m, frac = 0;
	u32 ip = 0;
	int i;

	while (n >> (ip + 1))
		ip++;
	m = ((u64)n << LOG_FRAC) >> ip;
	for (i = LOG_FRAC - 1; i >= 0; i--) {
		m = (m * m) >> LOG_FRAC;
		if (m >= 2ull << LOG_FRAC) {
			m >>= 1;
			frac |= 1ull << i;
		}
	}
	return (u64)ip << LOG_FRAC | frac;
}

void epd_gamma_build(u8 *lut, const struct epd_levels *l)
{
	const u64 top = log2_fix(2 * WHITE_MAX);
	const u64 span = log2_fix(l->white - l->black);
	u32 i;

	for (i = 0; i < 256; i++) {
		u32 lo = 0, hi = WHITE_MAX;
		u64 drop;

		if (i <= l->black) {
			lut[i] = 0;
			continue;
		}
		if (i >= l->white) {
			lut[i] = WHITE_MAX;
			continue;
		}
		drop = (span - log2_fix(i - l->black)) * l->gamma / 100;
		while (lo < hi) {
			u32 mid = (lo + hi) / 2;

			if (log2_fix(2 * mid + 1) + drop <= top)
				lo = mid + 1;
			else
				hi = mid;
		}
		lut[i] = (u8)lo;
	}
}

bool epd_lut_build(u8 *lut, const struct epd_levels *l, bool invert)
{
	bool gamma = l && !epd_levels_identity(l);
	u32 i;

	if (!gamma && !invert)
		return false;
	if (gamma)
		epd_gamma_build(lut, l);
	else
		for (i = 0; i < 256; i++)
			lut[i] = (u8)i;
	if (invert)
		for (i = 0; i < 128; i++) {
			u8 t = lut[i];

			lut[i] = lut[255 - i];
			lut[255 - i] = t;
		}
	return true;
}
