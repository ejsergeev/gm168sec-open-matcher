/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Tables T1–T4 of module F (SPEC/F-tables.md v2). The numbers are not written in the sources: they
 * are computed by gm_feat_tables_build() (src/feat_tables.c) from the formulas and parameters of that
 * chapter. The build runs it once (tools/gen-feat-tables.c) and compiles the result into the library
 * as the constant arrays declared below; see DECISIONS F-3. */
#ifndef GM168CLEAN_FEAT_TABLES_H
#define GM168CLEAN_FEAT_TABLES_H

#include <stdint.h>

/* T1: smoothing kernels, 65536-scaled, lengths 7 9 7 7 9 9 11 13 15 | 9 7 | 9 7 */
extern const uint32_t GM_T1_L0[7];
extern const uint32_t GM_T1_L1[9];
extern const uint32_t GM_T1_L2[7];
extern const uint32_t GM_T1_L3[7];
extern const uint32_t GM_T1_L4[9];
extern const uint32_t GM_T1_L5[9];
extern const uint32_t GM_T1_L6[11];
extern const uint32_t GM_T1_L7[13];
extern const uint32_t GM_T1_L8[15];
extern const uint32_t GM_T1_A0[9];
extern const uint32_t GM_T1_A1[7];
extern const uint32_t GM_T1_B0[9];
extern const uint32_t GM_T1_B1[7];
extern const int8_t GM_T2[12][7][2];   /* directional segments (dx, dy), weights 1 2 4 8 4 2 1 */
extern const uint8_t GM_T3[256];        /* neighbourhood weight ω(D), D = 1..255; [0] is unused and 0 */
extern const uint8_t GM_T4[256];        /* fill table Λ */

/* ---- construction (build time and tests only; the library itself has no floating point) ---- */

#define GM_T1_KERNELS 13
#define GM_T1_MAXLEN 15

typedef struct {
	const char *name;                   /* "L0" … "B1", in the order of the declarations above */
	int n;                              /* kernel length */
	uint32_t w[GM_T1_MAXLEN];           /* w[0..n−1] */
} gm_t1_kernel;

typedef struct {
	gm_t1_kernel t1[GM_T1_KERNELS];
	int8_t t2[12][7][2];
	uint8_t t3[256];
	uint8_t t4[256];
} gm_feat_tables;

/* Distance of the values to the nearest rounding boundary while building: how far the double results
 * are from the point where one more or one less unit in the last place could change a table entry. */
typedef struct {
	double t1;                          /* min |65536·e/Σe + 0.5 − nearest integer| over all taps */
	double t2;                          /* min ||t·u/m| − (integer + 0.5)| over all offsets */
	double t3;                          /* min |A·e − nearest integer| over D = 1..255 without the exceptions */
} gm_feat_tables_margin;

/* Fill *t by F-tables.md v2. margin may be NULL. Uses floor, exp, cos, sin in double. */
void gm_feat_tables_build(gm_feat_tables *t, gm_feat_tables_margin *margin);

#endif
