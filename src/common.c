/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Helpers shared between modules: P.md §3.12 smoothing, F.md §2.2 ATAN2, §2.6 integer square root. */
#include "gm168clean.h"
#include "internal.h"

int gm_refl(int i, int len)
{
	if (len == 1) return 0;
	while (i < 0 || i >= len) {
		if (i < 0) i = -i;
		if (i >= len) i = 2 * (len - 1) - i;
	}
	return i;
}

void gm_sm16(const uint16_t *in, uint16_t *out, const uint32_t *w, int n)
{
	static uint32_t T[GM_N];
	int a = (n - 1) / 2;
	for (int y = 0; y < GM_H; y++)
		for (int x = 0; x < GM_W; x++) {
			uint32_t s = 0;
			for (int k = 0; k < n; k++)
				s += w[k] * (uint32_t)in[y * GM_W + gm_refl(x + k - a, GM_W)];
			T[y * GM_W + x] = s >> 16;
		}
	for (int y = 0; y < GM_H; y++)
		for (int x = 0; x < GM_W; x++) {
			uint32_t s = 0;
			for (int k = 0; k < n; k++)
				s += w[k] * T[gm_refl(y + k - a, GM_H) * GM_W + x];
			out[y * GM_W + x] = (uint16_t)(s >> 16);
		}
}

/* F.md §2.2 */
static const int32_t CT[13] = { 3217, 1899, 1003, 509, 256, 128, 64, 32, 16, 8, 4, 2, 1 };
static inline int32_t w32(int64_t v) { return (int32_t)(uint32_t)(uint64_t)v; }
static inline int16_t i16(int64_t v) { return (int16_t)(uint16_t)(uint64_t)v; }

static const int32_t CK[13] = { 46341, 41449, 40211, 39901, 39823, 39803, 39799,
				39797, 39797, 39797, 39797, 39797, 39797 };

void gm_atan2(int32_t y, int32_t x, int32_t *ang, int64_t *mod)
{
	if (y == 0) {
		*mod = x < 0 ? -(int64_t)x : x;
		*ang = x <= 0 ? 12868 : 0;
		return;
	}
	if (x == 0) {
		*mod = y < 0 ? -(int64_t)y : y;
		*ang = y <= 0 ? -6434 : 6434;
		return;
	}
	int32_t a = y < 0 ? w32(-(int64_t)y) : y, b = x < 0 ? w32(-(int64_t)x) : x, z = 0;
	int s = 12;
	for (int i = 0; i < 13; i++) {
		int32_t ta = a >> i, tb = b >> i, na, nb;
		if (a <= 0) { nb = w32((int64_t)b - ta); na = w32((int64_t)a + tb); z -= CT[i]; }
		else { nb = w32((int64_t)b + ta); na = w32((int64_t)a - tb); z += CT[i]; }
		a = na;
		b = nb;
		if (a == 0) { s = i; break; }
	}
	int16_t zz = i16(z);
	if (x <= 0) zz = y <= 0 ? i16(zz - 12868) : i16(12868 - zz);
	else if (y < 0) zz = i16(-zz);
	*ang = zz;
	*mod = ((int64_t)CK[s] * b + 32768) >> 16;
}

uint64_t gm_isqrt64(uint64_t v)
{
	uint64_t r = 0, bit = UINT64_C(1) << 62;
	while (bit > v) bit >>= 2;
	while (bit) {
		if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
		else r >>= 1;
		bit >>= 2;
	}
	return r;
}
