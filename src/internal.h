/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Helpers shared between modules (not part of the public interface). */
#ifndef GM168CLEAN_INTERNAL_H
#define GM168CLEAN_INTERNAL_H

#include <stdint.h>

/* P.md §3.12: mirror index without repeating the edge sample; length 1 gives 0. */
int gm_refl(int i, int len);
/* P.md §3.12: separable smoothing of an 80×64 u16 image with an odd kernel w[0..n−1]
 * (rows, then columns; u32 sums, >> 16). in and out may alias. */
void gm_sm16(const uint16_t *in, uint16_t *out, const uint32_t *w, int n);
/* Floor integer square root. */
uint64_t gm_isqrt64(uint64_t v);

/* F.md §2.2: CORDIC angle (Q12, i16, in (−π, π]) and modulus of (x, y). */
void gm_atan2(int32_t y, int32_t x, int32_t *ang, int64_t *mod);

#endif
