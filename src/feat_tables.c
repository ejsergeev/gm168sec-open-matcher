/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Construction of the tables T1–T4 of module F from SPEC/F-tables.md v2 (clean-room): formulas, the
 * parameters of that chapter and its five corrections. No table value is written here.
 *
 * This file is not part of the library: tools/gen-feat-tables.c runs it at build time and the output
 * is compiled in as constant arrays (DECISIONS F-3). It uses floor, exp, cos and sin in double; every
 * operation is a separate statement on a double variable, so the result does not depend on expression
 * contraction or on wider intermediate registers more than those four functions do. */
#include "feat_tables.h"

#include <math.h>
#include <string.h>

/* F-tables.md T1: kernel lengths and σ. */
static const struct { const char *name; int n; double sigma; } T1_PAR[GM_T1_KERNELS] = {
	{ "L0", 7, 1.0 },      { "L1", 9, 1.1892 },   { "L2", 7, 0.7654 },   { "L3", 7, 0.9102 },
	{ "L4", 9, 1.0824 },   { "L5", 9, 1.28724 },  { "L6", 11, 1.5306 },  { "L7", 13, 1.8204 },
	{ "L8", 15, 2.16475 }, { "A0", 9, 1.2 },      { "A1", 7, 0.9197 },   { "B0", 9, 1.15 },
	{ "B1", 7, 0.88134 },
};
enum { K_L8 = 8, K_A0 = 9 };

/* F-tables.md T3 */
static const double T3_A = 39.72, T3_SIGMA = 99.45;
static const struct { int d; uint8_t w; } T3_EXC[3] = { { 20, 39 }, { 30, 38 }, { 154, 12 } };

static const double PI = 3.14159265358979323846;

static double dabs(double v) { return v < 0 ? -v : v; }

static void note(double *m, double dist)
{
	if (m && dist < *m) *m = dist;
}

/* Distance of v to the nearest integer. */
static double to_int(double v)
{
	double f = v - floor(v);
	return f < 0.5 ? f : 1.0 - f;
}

/* P.md §3.12: w_k = ⌊65536·e_k / Σ e_j + 0.5⌋, e_k = exp(−k² / (2σ²)), k = −a..a. */
static void kernel(gm_t1_kernel *K, const char *name, int n, double sigma, double *margin)
{
	double e[GM_T1_MAXLEN], den, sum = 0.0;
	int a = (n - 1) / 2;
	den = sigma * sigma;
	den = 2.0 * den;
	for (int i = 0; i < n; i++) {
		double k = (double)(i - a), q;
		q = k * k;
		q = -q / den;
		e[i] = exp(q);
	}
	for (int i = 0; i < n; i++) sum = sum + e[i];
	memset(K, 0, sizeof *K);
	K->name = name;
	K->n = n;
	for (int i = 0; i < n; i++) {
		double v;
		v = 65536.0 * e[i];
		v = v / sum;
		v = v + 0.5;
		note(margin, to_int(v));
		K->w[i] = (uint32_t)floor(v);
	}
}

/* Round to nearest, halves away from zero. */
static int round_away(double v, double *margin)
{
	double m = dabs(v), r;
	r = floor(m + 0.5);
	note(margin, dabs(m - floor(m) - 0.5));
	return v < 0 ? -(int)r : (int)r;
}

static void segments(int8_t t2[12][7][2], double *margin)
{
	for (int j = 0; j < 12; j++) {
		double deg = j <= 6 ? 15.0 * j : 15.0 * j - 180.0, th, ux, uy, m;
		th = deg * PI;
		th = th / 180.0;
		ux = cos(th);
		uy = sin(th);
		m = dabs(ux) > dabs(uy) ? dabs(ux) : dabs(uy);
		for (int i = 0; i < 7; i++) {
			double t = (double)(i - 3), vx, vy;
			vx = t * ux;
			vx = vx / m;
			vy = t * uy;
			vy = vy / m;
			t2[j][i][0] = (int8_t)round_away(vx, margin);
			t2[j][i][1] = (int8_t)round_away(vy, margin);
		}
	}
}

static void weights(uint8_t t3[256], double *margin)
{
	double den;
	den = T3_SIGMA * T3_SIGMA;
	den = 2.0 * den;
	memset(t3, 0, 256);
	for (int d = 1; d <= 255; d++) {
		double q = (double)d, v;
		int exc = 0;
		q = q * q;
		q = -q / den;
		v = exp(q);
		v = T3_A * v;
		for (int i = 0; i < 3; i++)
			if (T3_EXC[i].d == d) { t3[d] = T3_EXC[i].w; exc = 1; }
		if (exc) continue;
		note(margin, to_int(v));
		t3[d] = (uint8_t)floor(v);
	}
}

/* F-tables.md T4. Bits of ν: sides 1 below, 3 left, 4 right, 6 above; corners 0 below-left,
 * 2 below-right, 5 above-left, 7 above-right. */
static void fill_rule(uint8_t t4[256])
{
	/* sides in the order below, left, right, above; OPP[s] is the opposite side */
	static const int SIDE[4] = { 1, 3, 4, 6 }, OPP[4] = { 3, 2, 1, 0 };
	/* the two corners at each side; a corner shared by two adjacent sides is the one between them */
	static const int CORN[4][2] = { { 0, 2 }, { 0, 5 }, { 2, 7 }, { 5, 7 } };
	for (int nu = 0; nu < 256; nu++) {
		int on[4], k = 0, v = 0;
#define BIT(b) ((nu >> (b)) & 1)
		for (int s = 0; s < 4; s++) { on[s] = BIT(SIDE[s]); k += on[s]; }
		if (k == 1) {
			v = 1;
		} else if (k == 2) {
			for (int s = 0; s < 4; s++)
				for (int r = s + 1; r < 4; r++) {
					if (!on[s] || !on[r] || OPP[s] == r) continue;
					for (int i = 0; i < 2; i++)
						for (int j = 0; j < 2; j++)
							if (CORN[s][i] == CORN[r][j]) v = BIT(CORN[s][i]);
				}
		} else if (k == 3) {
			for (int s = 0; s < 4; s++) {
				int p = OPP[s];
				if (on[s]) continue;
				v = BIT(CORN[p][0]) && BIT(CORN[p][1]) && !(BIT(CORN[s][0]) && BIT(CORN[s][1]));
			}
		}
#undef BIT
		t4[nu] = (uint8_t)v;
	}
}

void gm_feat_tables_build(gm_feat_tables *t, gm_feat_tables_margin *margin)
{
	if (margin) margin->t1 = margin->t2 = margin->t3 = 1.0;
	for (int i = 0; i < GM_T1_KERNELS; i++)
		kernel(&t->t1[i], T1_PAR[i].name, T1_PAR[i].n, T1_PAR[i].sigma, margin ? &margin->t1 : 0);
	/* corrections after the formula (F-tables.md T1) */
	t->t1[K_L8].w[(t->t1[K_L8].n - 1) / 2] += 1;            /* L8: the centre tap */
	t->t1[K_A0].w[(t->t1[K_A0].n - 1) / 2 - 1] += 1;        /* A0: the two neighbours of the centre */
	t->t1[K_A0].w[(t->t1[K_A0].n - 1) / 2 + 1] += 1;
	segments(t->t2, margin ? &margin->t2 : 0);
	weights(t->t3, margin ? &margin->t3 : 0);
	fill_rule(t->t4);
}
