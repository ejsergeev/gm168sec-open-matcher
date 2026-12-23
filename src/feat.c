/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module F — feature extraction. Written from SPEC/F.md v1 (clean-room); section numbers in
 * comments (Ф0..Ф14, §2.x) refer to that chapter. The tables T1–T4 are computed from the formulas of
 * SPEC/F-tables.md v2 (feat_tables.c, feat_tables.h). */
#include "gm168clean.h"
#include "internal.h"
#include "feat_tables.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W GM_W
#define H GM_H
#define N GM_N
#define HW (GM_W / 2)
#define HH (GM_H / 2)
#define PI12 12868
#define TWOPI12 25736

#define MAXDET 300  /* points during the search, 6.3 */
#define MAXDEF 600  /* deferred candidates, 6.3 */

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int32_t w32(int64_t v) { return (int32_t)(uint32_t)(uint64_t)v; }  /* low 32 bits */
static inline int16_t i16(int64_t v) { return (int16_t)(uint16_t)(uint64_t)v; }
static inline int8_t i8(int64_t v) { return (int8_t)(uint8_t)(uint64_t)v; }

/* P.md §3.12 kernels used by F: Г5(1,0) and Я3 (F-tables.md v2, end of T1). */
static const uint32_t K_G5_10[5] = { 3571, 16004, 26386, 16004, 3571 };
static const uint32_t K_BOX3[3] = { 21845, 21845, 21845 };

struct gm_feat {
	/* §6.1 enrolment state (Ф5) */
	int k, Hs;
	uint8_t K[3][N];
	/* §6.2 verification state */
	int pos, dens, neg;
	uint8_t coh[GM_FEAT_COH];
};

/* ------------------------------------------------------------------------------------------ */
/* §2.2 ATAN2, §2.3 SINCOS, §2.4 EXP2, §2.5 GW                                                  */

static const int32_t CT[13] = { 3217, 1899, 1003, 509, 256, 128, 64, 32, 16, 8, 4, 2, 1 };
static void cr_sincos(int32_t th, int32_t *S, int32_t *C)
{
	int32_t m = (th < 0 ? -th : th) % TWOPI12, tp, a, s, c;
	if (m < 12869) tp = th <= 0 ? -m : m;
	else tp = th < 0 ? TWOPI12 - m : m - TWOPI12;
	if (tp >= 6435) a = PI12 - tp;
	else if (tp < -6434) a = tp + PI12;
	else a = tp < 0 ? -tp : tp;
	if (a == 0) { s = 0; c = 16384; }
	else if (a == 6434) { s = 16384; c = 0; }
	else {
		int16_t x = 16384, y = 0;
		int32_t z = 0;
		for (int i = 0; i < 13; i++) {
			int32_t nx, ny;
			if (a - z >= 0) { ny = y + (x >> i); nx = x - (y >> i); z += CT[i]; }
			else { ny = y - (x >> i); nx = x + (y >> i); z -= CT[i]; }
			x = i16(nx);
			y = i16(ny);
		}
		c = ((int32_t)x * 39797 + 32768) >> 16;
		s = ((int32_t)y * 39797 + 32768) >> 16;
	}
	if (tp > 6434) c = -c;
	else if (tp < -6434) { c = -c; s = -s; }
	else if (tp < 0) s = -s;
	*S = s;
	*C = c;
}

static const uint32_t CE[16] = { 38336, 21098, 11136, 5732, 2909, 1466, 736, 369,
				 184, 92, 46, 23, 12, 6, 3, 1 };

static uint32_t cr_exp2(int32_t a)
{
	uint32_t aa = a < 0 ? (uint32_t)-(int64_t)a : (uint32_t)a;
	uint32_t f = aa & 65535, r = 65536u << (aa >> 16);
	for (int i = 0; i < 16; i++)
		if (CE[i] <= f) { f -= CE[i]; r += r >> (i + 1); }
	return a > 0 ? r : (uint32_t)((UINT64_C(1) << 32) / r);
}

static uint32_t gw_u(uint32_t u)
{
	if (u >= 454262) return 0;
	uint32_t t6 = (u >> 8) * (u >> 8), t1 = t6 >> 8;
	uint32_t Dd = (((t1 * t1) >> 8) * ((u / 5 + 65536) >> 8)) / 3072 + 512 +
		      ((((u / 6 + 32768) >> 8) * t6) >> 15) + (u >> 7);
	return ((Dd >> 1) + 262144) / Dd;
}

static inline uint32_t gw(int i, int j, uint32_t p) { return gw_u((uint32_t)(i * i + j * j) * p); }

/* Rounding of a Q16 value to an integer, half away from zero. */
static inline int32_t rho16(int64_t v) { return (int32_t)(v >= 0 ? (v + 32768) >> 16 : -((-v + 32768) >> 16)); }

/* ------------------------------------------------------------------------------------------ */
/* Ф0 service label                                                                            */

typedef struct {
	int has, kappa, phi, alpha, beta;
	uint8_t Zm[N];  /* label map: 0 = marked pixel (only when phi) */
} label_t;

static void f0_label(const uint8_t *img, label_t *L)
{
	memset(L, 0, sizeof *L);
	for (int i = 0; i <= W - 9; i++)
		if ((img[i] & 1) != (i & 1)) return;
	static const int zeta[4] = { 0, 1, 3, 2 };
	int a = zeta[(img[72] & 1) + 2 * (img[73] & 1)];
	int b = (img[75] & 1) + 2 * (img[76] & 1) + 4 * (img[77] & 1);
	L->has = 1;
	L->kappa = a + 256 * b;
	L->phi = img[74] & 1;
	if (L->phi)
		for (int i = 0; i < N; i++) L->Zm[i] = i < W ? 1 : img[i] & 1;
	static const int ta[4] = { 0, 2, 2, 3 };
	static const int tb[8] = { 0, 1, 2, 4, 5, 5, 0, 0 };
	L->alpha = ta[a];
	L->beta = tb[b];
}

/* ------------------------------------------------------------------------------------------ */
/* Ф1 mask, Ф2 directional smoothing, Ф3 smoothing                                              */

static void f1_mask(const uint8_t *img, uint8_t *M)
{
	static uint16_t t[N];
	static int32_t E[N];
	int G[N];
	for (int i = 0; i < N; i++) t[i] = (uint16_t)(img[i] << 8);
	gm_sm16(t, t, K_G5_10, 5);
	for (int i = 0; i < N; i++) G[i] = t[i] >> 8;
#define DX(x, y) (G[(y) * W + (x) + 1] - G[(y) * W + (x) - 1])
#define DY(x, y) (G[((y) + 1) * W + (x)] - G[((y) - 1) * W + (x)])
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int gx = 0, gy = 0;
			if (x >= 1 && x <= W - 2)
				gx = DX(x, gm_refl(y - 1, H)) + 2 * DX(x, y) + DX(x, gm_refl(y + 1, H));
			if (y >= 1 && y <= H - 2)
				gy = DY(gm_refl(x - 1, W), y) + 2 * DY(x, y) + DY(gm_refl(x + 1, W), y);
			E[y * W + x] = abs(gx) / 2 + abs(gy) / 2;
		}
#undef DX
#undef DY
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			uint32_t s = 0;
			for (int dy = -7; dy <= 7; dy++)
				for (int dx = -7; dx <= 7; dx++)
					s += (uint32_t)E[gm_refl(y + dy, H) * W + gm_refl(x + dx, W)];
			M[y * W + x] = ((s * 291) >> 16) > 110;
		}
}

static void f2_dir(const uint8_t *I, uint8_t *D)
{
	static int32_t P[N], R[N];
	memset(P, 0, sizeof P);
	memset(R, 0, sizeof R);
	for (int y = 1; y <= H - 2; y++)
		for (int x = 1; x <= W - 2; x++) {
#define PX(xx, yy) ((int32_t)I[(yy) * W + (xx)])
			int32_t A = 2 * (PX(x + 1, y) - PX(x - 1, y)) - PX(x - 1, y - 1) - PX(x - 1, y + 1) +
				    PX(x + 1, y - 1) + PX(x + 1, y + 1);
			int32_t B = 2 * (PX(x, y + 1) - PX(x, y - 1)) - PX(x - 1, y - 1) - PX(x + 1, y - 1) +
				    PX(x - 1, y + 1) + PX(x + 1, y + 1);
#undef PX
			P[y * W + x] = 2 * A * B;
			R[y * W + x] = A * A - B * B;
		}
	static const int wt[7] = { 1, 2, 4, 8, 4, 2, 1 };
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			uint32_t sp = 0, sr = 0;
			for (int yy = imax(y - 6, 1); yy <= imin(y + 6, H - 1); yy++)
				for (int xx = imax(x - 6, 1); xx <= imin(x + 6, W - 1); xx++) {
					sp += (uint32_t)P[yy * W + xx];
					sr += (uint32_t)R[yy * W + xx];
				}
			int32_t a;
			int64_t mod;
			gm_atan2((int32_t)sr, (int32_t)sp, &a, &mod);
			if (a < 0) a += TWOPI12;
			int deg = (a * 7334) >> 20;
			int v = deg - 135;
			if (v < 1) v = deg + 45;
			int O = 180 - v;
			int j = (O >= 8 && O <= 172) ? (O - 8) / 15 + 1 : 0;
			int s = 0, sw = 0;
			for (int k = 0; k < 7; k++) {
				int xx = x + GM_T2[j][k][0], yy = y + GM_T2[j][k][1];
				if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
				s += wt[k] * I[yy * W + xx];
				sw += wt[k];
			}
			D[y * W + x] = (uint8_t)(s / sw);
		}
}

static void f3_smooth(const uint8_t *img, uint8_t *S)
{
	static uint16_t t[N];
	for (int i = 0; i < N; i++) t[i] = (uint16_t)(img[i] << 8);
	gm_sm16(t, t, K_BOX3, 3);
	for (int i = 0; i < N; i++) S[i] = (uint8_t)(t[i] >> 8);
}

/* ------------------------------------------------------------------------------------------ */
/* Ф4 half-resolution planes                                                                   */

static void f4_planes(const uint8_t *S, const uint8_t *D, const uint8_t *M, gm_feature *f)
{
	int hist[256] = { 0 }, n = 0;
	for (int y = 0; y < HH; y++)
		for (int x = 0; x < HW; x++) {
			int i = 2 * y * W + 2 * x;
			f->hi[y * HW + x] = S[i] >= 201;
			f->lo[y * HW + x] = S[i] >= 56;
			if (M[i]) { hist[D[i]]++; n++; }
		}
	int g = (205 * n + 128) >> 8, t = 0, c[256];
	c[0] = hist[0];
	for (int v = 1; v < 256; v++) c[v] = c[v - 1] + hist[v];
	for (int v = 1; v < 256; v++)
		if (g <= c[v]) {
			t = (g - c[v - 1] < c[v] - g) ? v - 1 : v;
			break;
		}
	for (int y = 0; y < HH; y++)
		for (int x = 0; x < HW; x++) f->orient[y * HW + x] = D[2 * y * W + 2 * x] > t;
}

/* ------------------------------------------------------------------------------------------ */
/* Ф5 level                                                                                    */

/* 5.1: SEL receives the pixels of the (up to three) chosen components. */
static void select_comp(const uint8_t *B, int Lmax, uint8_t *SEL)
{
	static int lab[N], q[N];
	static int size[N + 2];
	for (int i = 0; i < N; i++) lab[i] = -1;
	int next = 1;
	static const int nb[4][2] = { { -1, 0 }, { 0, -1 }, { 1, 0 }, { 0, 1 } };
	for (int i = 0; i < N && next <= Lmax + 1; i++) {
		if (lab[i] != -1) continue;
		if (!B[i]) { lab[i] = 0; continue; }
		int qh = 0, qt = 0, cnt = 0;
		lab[i] = next;
		q[qt++] = i;
		while (qh < qt) {
			int p = q[qh++], px = p % W, py = p / W;
			cnt++;
			for (int k = 0; k < 4; k++) {
				int xx = px + nb[k][0], yy = py + nb[k][1];
				if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
				int j = yy * W + xx;
				if (lab[j] != -1) continue;
				if (!B[j]) lab[j] = 0;
				else { lab[j] = next; q[qt++] = j; }
			}
		}
		size[next] = cnt;
		next++;
	}
	int chosen[3] = { 0, 0, 0 };
	for (int t = 0; t < 3; t++) {
		int best = 0;
		for (int l = 1; l < next; l++) {
			if (l == chosen[0] || l == chosen[1]) continue;
			if (size[l] > 350 && (best == 0 || size[l] > size[best])) best = l;
		}
		chosen[t] = best;
	}
	for (int i = 0; i < N; i++)
		SEL[i] = lab[i] > 0 && (lab[i] == chosen[0] || lab[i] == chosen[1] || lab[i] == chosen[2]);
}

static int f5_level(gm_feat *st, const uint8_t *D, const uint8_t *M, const label_t *L, int C)
{
	static uint8_t B[N], S1[N], S2[N], R1[N], R2[N], T[N], Kc[N], F[N];
	for (int i = 0; i < N; i++) B[i] = D[i] < 128;
	select_comp(B, 70, S1);
	for (int i = 0; i < N; i++) B[i] = D[i] >= 128 && M[i];
	select_comp(B, 70, S2);
	memset(R1, 0, N);
	memset(R2, 0, N);
	if (st->k == 3) {
		for (int i = 0; i < N; i++) T[i] = S1[i] && st->K[0][i] == 1 && st->K[1][i] == 1 && st->K[2][i] == 1;
		select_comp(T, 30, R1);
		for (int i = 0; i < N; i++) T[i] = S2[i] && st->K[0][i] == 2 && st->K[1][i] == 2 && st->K[2][i] == 2;
		select_comp(T, 30, R2);
	}
	for (int i = 0; i < N; i++) Kc[i] = S1[i] ? 1 : S2[i] ? 2 : 0;
	int n1 = 0, n2 = 0;
	for (int i = 0; i < N; i++) {
		n1 += R1[i];
		n2 += R2[i] && !R1[i];
	}
	int flag = n1 > 300 || n2 > 300 || n1 + n2 > 400;

	for (int i = 0; i < N; i++) F[i] = D[i] > 127;
#define FF(x, y) F[(y) * W + (x)]
#define NU(x, y) (FF(x - 1, y + 1) + 2 * FF(x, y + 1) + 4 * FF(x + 1, y + 1) + 8 * FF(x - 1, y) + \
		  16 * FF(x + 1, y) + 32 * FF(x - 1, y - 1) + 64 * FF(x, y - 1) + 128 * FF(x + 1, y - 1))
	int changed;
	do {
		changed = 0;
		for (int y = 1; y <= H - 2; y++)
			for (int x = 1; x <= W - 2; x++)
				if (!FF(x, y) && (FF(x - 1, y) || FF(x + 1, y)) && GM_T4[NU(x, y)]) {
					FF(x, y) = 1;
					changed = 1;
					x++;
				}
		for (int x = 1; x <= W - 2; x++)
			for (int y = 1; y <= H - 2; y++)
				if (!FF(x, y) && (FF(x, y - 1) || FF(x, y + 1)) && GM_T4[NU(x, y)]) {
					FF(x, y) = 1;
					changed = 1;
					y++;
				}
	} while (changed);
#undef NU
#undef FF
	int r0 = 0;
	for (int i = 0; i < N; i++) r0 += !F[i] && D[i] < 30;
	int z = r0 == 0;

	int i = L->beta, j = 0;
	if (flag) {
		j = z ? 6 : 3;
		if (L->beta < 4) i = 4;
	} else if (z)
		j = 2;
	if (st->Hs < 5 && (i > 1 || j > 1)) st->Hs++;
	if (st->Hs > 0 && i < 2 && j < 2) st->Hs--;
	int l = i;
	if (st->Hs > 2 && l < 2) l = 2;
	int level = l * 256 + L->alpha;

	if (C > 74) {
		if (st->k < 3) memcpy(st->K[st->k], Kc, N);
		else {
			memcpy(st->K[0], st->K[1], N);
			memcpy(st->K[1], st->K[2], N);
			memcpy(st->K[2], Kc, N);
		}
		st->k = imin(st->k + 1, 3);
	}
	return level;
}

/* ------------------------------------------------------------------------------------------ */
/* Ф6 anchor points and descriptors                                                            */

typedef struct {
	int type, x, y;            /* integer position */
	int32_t xQ, yQ, theta;     /* Q8 position and Q12 angle before rounding (6.9) */
	uint32_t strength;
	int flag;
	uint32_t h[4], m128, g32, m32;
	/* after 6.9 */
	uint16_t xr, yr;
	int16_t thr;
	int band;
	int nbr;
} fpt;

typedef struct {
	uint16_t L[9][N];
	int32_t MAG[N], ANG[N];
} pyr_t;

static inline int32_t dog(const pyr_t *P, int s, int i) { return (int32_t)P->L[s + 1][i] - (int32_t)P->L[s][i]; }

static void f6_pyramid(const uint8_t *S, pyr_t *P)
{
	static const uint32_t *K[9] = { GM_T1_L0, GM_T1_L1, GM_T1_L2, GM_T1_L3, GM_T1_L4,
					GM_T1_L5, GM_T1_L6, GM_T1_L7, GM_T1_L8 };
	static const int KN[9] = { 7, 9, 7, 7, 9, 9, 11, 13, 15 };
	static uint16_t b[N];
	for (int i = 0; i < N; i++) b[i] = (uint16_t)(S[i] << 8);
	gm_sm16(b, P->L[1], K[1], KN[1]);
	gm_sm16(b, P->L[0], K[0], KN[0]);
	for (int i = 2; i <= 8; i++) gm_sm16(P->L[i - 1], P->L[i], K[i], KN[i]);
}

static void f6_gradients(const uint8_t *D, pyr_t *P, int pass)
{
	static uint16_t a[N], c[N];
	static int32_t Sg[N];
	for (int i = 0; i < N; i++) a[i] = (uint16_t)(D[i] << 8);
	if (pass == 0) { gm_sm16(a, a, GM_T1_A0, 9); gm_sm16(a, c, GM_T1_A1, 7); }
	else { gm_sm16(a, a, GM_T1_B0, 9); gm_sm16(a, c, GM_T1_B1, 7); }
	for (int i = 0; i < N; i++) Sg[i] = (int32_t)(10u * a[i] - 9u * c[i]);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int i = y * W + x;
			P->MAG[i] = P->ANG[i] = 0;
			if (x < 1 || x > W - 2 || y < 1 || y > H - 2) continue;
			int32_t gx = Sg[i + 1] - Sg[i - 1], gy = Sg[i + W] - Sg[i - W];
			if (gx < -524288) gx = -524288;
			if (gx > 524287) gx = 524287;
			if (gy < -524288) gy = -524288;
			if (gy > 524287) gy = 524287;
			int32_t ang;
			int64_t mod;
			gm_atan2(w32((int64_t)gy * 4096), w32((int64_t)gx * 4096), &ang, &mod);
			int64_t m = mod >> 12;
			P->MAG[i] = (int32_t)(m < 262143 ? m : 262143);
			P->ANG[i] = ang;
		}
}

static int lambda(int64_t v)
{
	uint64_t a = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
	int b = 0;
	while (a) { b++; a >>= 1; }
	return 1 + b;
}

static int32_t solve_off(int64_t u, int64_t det)
{
	int lu = lambda(u), ld = lambda(det);
	if (lu - ld >= 9) return 16777215;
	int m = imax(lu, ld);
	if (m > 32) { u >>= (m - 32); det >>= (m - 32); }
	return (int32_t)((u * 4096) / det);
}

static inline int rho12(int32_t v)
{
	int32_t a = v < 0 ? -v : v;
	int r = (a >> 12) + ((a & 2048) != 0);
	return v < 0 ? -r : r;
}

typedef struct {
	int x, y, s;
	int32_t os, xQ, yQ;
	uint32_t strength;
} refined_t;

/* 6.4: returns 1 on success. */
static int f6_refine(const pyr_t *P, int x, int y, int s, refined_t *r)
{
	for (int it = 0; it < 5; it++) {
		const uint16_t *c = P->L[s], *d = P->L[s + 1], *e = P->L[s + 2], *f = P->L[s - 1];
		int i = y * W + x;
#define DL(j) ((int32_t)d[j] - (int32_t)c[j])
#define ED(j) ((int32_t)e[j] - (int32_t)d[j])
#define CF(j) ((int32_t)c[j] - (int32_t)f[j])
		int32_t d0 = i16(2 * DL(i));
		int32_t gx = 2 * (DL(i + 1) - DL(i - 1)), gy = 2 * (DL(i + W) - DL(i - W));
		int32_t gs = 2 * (ED(i) - CF(i));
		int32_t Hxx = 4 * (DL(i - 1) + DL(i + 1) - d0), Hyy = 4 * (DL(i - W) + DL(i + W) - d0);
		int32_t Hss = 4 * ((int32_t)c[i] - f[i] - d[i] - d0 + e[i]);
		int32_t Hxy = DL(i + W + 1) + DL(i - W - 1) - DL(i - W + 1) - DL(i + W - 1);
		int32_t Hys = ED(i + W) - ED(i - W) - CF(i + W) + CF(i - W);
		int32_t Hxs = ED(i + 1) - ED(i - 1) - CF(i + 1) + CF(i - 1);
#undef DL
#undef ED
#undef CF
		if (abs(gx) > 32767 || abs(gy) > 32767 || abs(gs) > 32767) return 0;
		if (abs(Hxx) >= 32768 || abs(Hyy) >= 32768 || abs(Hss) >= 32768) return 0;
		if (abs(Hxy) >= 8192 || abs(Hys) >= 8192 || abs(Hxs) >= 8192) return 0;
		int32_t C11 = Hyy * Hss - Hys * Hys, C12 = Hxs * Hys - Hxy * Hss;
		int32_t C13 = Hxy * Hys - Hxs * Hyy, C23 = Hxy * Hxs - Hxx * Hys;
		int32_t Dxs = Hxx * Hss - Hxs * Hxs, Dxy = Hxx * Hyy - Hxy * Hxy;
		int64_t det = (int64_t)Hxx * C11 + (int64_t)Hxy * C12 + (int64_t)Hxs * C13;
		int32_t ox = 0, oy = 0, os = 0;
		if (det != 0) {
			int64_t ux = -((int64_t)gx * C11 + (int64_t)gy * C12 + (int64_t)gs * C13);
			int64_t uy = -((int64_t)Dxs * gy + (int64_t)C23 * gs + (int64_t)gx * C12);
			int64_t us = -((int64_t)Dxy * gs + (int64_t)C23 * gy + (int64_t)gx * C13);
			ox = solve_off(ux, det);
			oy = solve_off(uy, det);
			os = solve_off(us, det);
		}
		if (abs(ox) < 2048 && abs(oy) < 2048 && abs(os) < 2048) {
			int64_t t = (int64_t)gx * ox + (int64_t)gy * oy + (int64_t)gs * os;
			int64_t eps = (int64_t)d0 * 8192 + t;
			if (eps < 0) eps = -eps;
			if (eps < 21463040) return 0;
			if (Dxy < 1) return 0;
			r->x = x;
			r->y = y;
			r->s = s;
			r->os = os;
			r->xQ = i16((x * 4096 + ox) >> 4);
			r->yQ = i16((y * 4096 + oy) >> 4);
			r->strength = (uint32_t)(eps >> 12);
			return 1;
		}
		x += rho12(ox);
		y += rho12(oy);
		s += rho12(os);
		if (s < 1 || s > 6 || x < 1 || x >= W - 1 || y < 1 || y >= H - 1) return 0;
	}
	return 0;
}

/* 6.5: point type and dominant orientation. */
static void f6_orient(const uint8_t *S, const pyr_t *P, int x, int y, uint32_t sigma, fpt *p)
{
	int i = y * W + x;
	p->type = (S[i] + S[i - 1] + S[i + 1] + S[i - W] + S[i + W]) > 639;
	int R = imin(rho16((int64_t)(((uint64_t)sigma * 18) >> 2)), 32);
	uint64_t sw = ((uint64_t)sigma * 6) >> 2;
	uint32_t pg = (uint32_t)((UINT64_C(1) << 47) / (sw * sw));
	uint32_t h[36] = { 0 }, o[36];
	for (int dy = imax(-R, 1 - y); dy <= imin(R, H - y - 2); dy++)
		for (int dx = imax(-R, 1 - x); dx <= imin(R, W - x - 2); dx++) {
			int j = (y + dy) * W + x + dx;
			int b = (-36 * P->ANG[j] + 476116) / TWOPI12;
			if (b >= 36) b = 0;
			uint32_t wv = ((uint32_t)P->MAG[j] * gw(abs(dy), abs(dx), pg)) >> 8;
			h[b] += wv;
			h[(b + 18) % 36] += wv;
		}
	for (int b = 0; b < 36; b++)
		o[b] = (6 * h[b] + 4 * (h[(b + 35) % 36] + h[(b + 1) % 36]) + h[(b + 34) % 36] + h[(b + 2) % 36]) >> 4;
	int pk = 0;
	for (int b = 1; b < 36; b++)
		if (o[b] > o[pk]) pk = b;
	int k = pk + 18;
	int64_t c = o[k % 36], l = o[(k - 1) % 36], r = o[(k + 1) % 36];
	int64_t Dn = 2 * r - 4 * c + 2 * l;
	int32_t a = Dn ? i16(((l - r) * 512 - (Dn >> 1)) / Dn + (int64_t)k * 512) : i16((int64_t)k * 512);
	if (a < 0) a += 18432;
	else if (a > 18431) a -= 18432;
	int32_t th = i16(((a * TWOPI12) / 36) >> 9);
	if (th >= PI12) th -= PI12;
	p->theta = th;
}

static void normalize(const uint32_t *d, int K, int16_t *q)
{
	uint64_t ss = 0;
	for (int i = 0; i < K; i++) ss += (uint64_t)d[i] * d[i];
	uint64_t eta = (gm_isqrt64(ss) * 13107) >> 16;
	for (int i = 0; i < K; i++) q[i] = i16((int64_t)gm_isqrt64(d[i] < eta ? d[i] : eta));
}

static int cmp_i16(const void *a, const void *b)
{
	int16_t x = *(const int16_t *)a, y = *(const int16_t *)b;
	return (x > y) - (x < y);
}

static inline int hd(int i, int j) { return (__builtin_popcount((unsigned)(i & j)) & 1) ? -1 : 1; }

/* 6.8 */
static void f6_descriptor(const pyr_t *P, fpt *p)
{
	const int64_t Ld = 3 * 98862;
	const int R = imin(rho16((Ld * 231702) >> 16), 32);
	const int64_t kk = (INT64_C(1) << 36) / Ld;
	const uint32_t pg = (uint32_t)((INT64_C(1) << 45) / (Ld * Ld));
	int32_t S, C;
	cr_sincos(p->theta, &S, &C);
	int32_t a1 = (int32_t)(((int64_t)C * kk) >> 25), a2 = (int32_t)(((int64_t)S * kk) >> 25);
	uint32_t grid[6][6][8];
	memset(grid, 0, sizeof grid);
	int x = p->x, y = p->y;
	for (int dy = imax(-R, 1 - y); dy <= imin(R, H - y - 2); dy++)
		for (int dx = imax(-R, 1 - x); dx <= imin(R, W - x - 2); dx++) {
			int32_t u = dx * a1 - dy * a2, v = dx * a2 + dy * a1;
			if (abs(u) >= 1280 || abs(v) >= 1280) continue;
			int j = (y + dy) * W + x + dx;
			int32_t phi = (PI12 - P->ANG[j] - p->theta) % TWOPI12;
			if (phi < 0) phi += TWOPI12;
			uint32_t o = ((uint32_t)phi * 83443u) >> 16;
			uint32_t m = ((uint32_t)P->MAG[j] * gw(abs(dy), abs(dx), pg)) >> 9;
			int32_t X = u + 768, Y = v + 768;
			int cx = X >> 9, cy = Y >> 9;
			uint32_t fx = (uint32_t)X & 511, fy = (uint32_t)Y & 511;
			int o0 = (o >> 12) % 8, o1 = (o0 + 1) % 8;
			uint32_t fo = o & 4095;
			uint32_t y1 = (fy * m) >> 9, y0 = m - y1;
			uint32_t q11 = (y1 * fx) >> 9, q01 = (y0 * fx) >> 9, q00 = y0 - q01, q10 = y1 - q11;
			uint32_t qs[4] = { q00, q01, q10, q11 };
			int ox[4] = { 0, 1, 0, 1 }, oy[4] = { 0, 0, 1, 1 };
			for (int t = 0; t < 4; t++) {
				uint32_t q = qs[t], tt = q * fo;
				uint32_t *g = grid[cy + 1 + oy[t]][cx + 1 + ox[t]];
				g[o0] += (q - (tt >> 12)) >> 5;
				g[o1] += tt >> 17;
			}
		}
	uint32_t d[128];
	for (int gy = 1; gy <= 4; gy++)
		for (int gx = 1; gx <= 4; gx++)
			for (int b = 0; b < 8; b++) d[((gy - 1) * 4 + gx - 1) * 8 + b] = grid[gy][gx][b];

	int16_t q[128], qs[128];
	normalize(d, 128, q);
	static const int psi[4][4] = { { 1, 1, 1, 1 }, { 1, -1, 1, -1 }, { 1, 1, -1, -1 }, { 1, -1, -1, 1 } };
	memset(p->h, 0, sizeof p->h);
	for (int t = 0; t < 32; t++) {
		int32_t sb[4];
		for (int b = 0; b < 4; b++) {
			int32_t s = 0;
			for (int k = 32 * b; k < 32 * b + 32; k++) s += q[k] * hd(t, k);
			sb[b] = i16(s);
		}
		for (int j = 0; j < 4; j++) {
			int32_t s = 0;
			for (int b = 0; b < 4; b++) s += psi[j][b] * sb[b];
			if (s > 0) p->h[j] |= 1u << t;
		}
	}
	memcpy(qs, q, sizeof q);
	qsort(qs, 128, sizeof qs[0], cmp_i16);
	p->m128 = 0;
	for (int i = 0; i < 32; i++)
		if (q[1 + 4 * i] > qs[63]) p->m128 |= 1u << i;

	/* 7: smoothness flag */
	uint32_t mu[16], tot = 0;
	for (int c = 0; c < 16; c++) {
		uint32_t s = 0;
		for (int b = 0; b < 8; b++) s += d[c * 8 + b];
		mu[c] = s >> 3;
		tot += mu[c];
	}
	uint32_t mean = tot / 16;
	int e = !(2560 < p->xQ && p->xQ < (W - 10) * 256 && 2560 < p->yQ && p->yQ < (H - 10) * 256);
	int lo = 0, hi = 0;
	for (int c = 0; c < 16; c++) {
		if (!(e == 0 || mean <= 3 * mu[c])) continue;
		uint32_t s = 0;
		for (int b = 0; b < 8; b++) {
			int64_t df = (int64_t)d[c * 8 + b] - (int64_t)mu[c];
			s += (uint32_t)((uint64_t)(df * df) >> 16);
		}
		uint32_t var = s / 7;
		lo += var < mean / 25;
		hi += var > mean / 8;
	}
	p->flag = !(((lo < 4) || (hi > 7)) && lo < 6) ? 2 : 0;

	/* 8: central 2×2 cells */
	uint32_t d2[32];
	memcpy(d2, d + 40, 16 * sizeof d[0]);
	memcpy(d2 + 16, d + 72, 16 * sizeof d[0]);
	int16_t q2[32], q2s[32];
	normalize(d2, 32, q2);
	p->g32 = 0;
	for (int t = 0; t < 32; t++) {
		int32_t s = 0;
		for (int k = 0; k < 32; k++) s += q2[k] * hd(t, k);
		if (s > 0) p->g32 |= 1u << t;
	}
	memcpy(q2s, q2, sizeof q2);
	qsort(q2s, 32, sizeof q2s[0], cmp_i16);
	p->m32 = 0;
	for (int i = 0; i < 32; i++)
		if (q2[i] > q2s[15]) p->m32 |= 1u << i;
}

typedef struct { int x, y, s; int32_t v; } defer_t;

static int add_point(const uint8_t *S, const pyr_t *P, fpt *pts, int n, int x, int y, uint32_t sigma,
		     int32_t xQ, int32_t yQ, uint32_t strength)
{
	fpt *p = &pts[n];
	memset(p, 0, sizeof *p);
	p->x = x;
	p->y = y;
	p->xQ = xQ;
	p->yQ = yQ;
	p->strength = strength;
	f6_orient(S, P, x, y, sigma, p);
	return n + 1;
}

static int f6_pass(const uint8_t *S, const uint8_t *D, pyr_t *P, int Q, int C, int pass, fpt *pts)
{
	static uint8_t V[N];
	static defer_t def[MAXDEF];
	int n = 0, ndef = 0, stopped = 0;
	f6_gradients(D, P, pass);
	memset(V, 0, sizeof V);
	for (int s = 6; s >= 1 && !stopped; s--)
		for (int y = 6; y <= H - 7 && !stopped; y++)
			for (int x = 6; x <= W - 7 && !stopped; x++) {
				int i = y * W + x;
				int16_t v = i16(dog(P, s, i));
				if (abs(v) <= 328) continue;
				int ok = 1;
				for (int ls = s - 1; ls <= s + 1 && ok; ls++)
					for (int dy = -1; dy <= 1 && ok; dy++)
						for (int dx = -1; dx <= 1 && ok; dx++) {
							if (ls == s && dx == 0 && dy == 0) continue;
							int32_t nv = dog(P, ls, i + dy * W + dx);
							if (v > 0 ? nv > v : nv < v) ok = 0;
						}
				if (!ok) continue;
				refined_t r;
				if (f6_refine(P, x, y, s, &r)) {
					int j = r.y * W + r.x;
					if (!V[j]) {
						uint32_t sigma = cr_exp2(((r.s * 4096 + r.os) * 16) / 4);
						n = add_point(S, P, pts, n, r.x, r.y, sigma, r.xQ, r.yQ, r.strength);
						V[j] = 1;
						if (n >= MAXDET) stopped = 1;
					}
				} else if (ndef < MAXDEF)
					def[ndef++] = (defer_t){ x, y, s, v };
			}
	if (!stopped && n <= 59 && Q >= 81 && C >= 81)
		for (int k = 0; k < ndef && n <= 119; k++) {
			int j = def[k].y * W + def[k].x;
			if (V[j]) continue;
			uint32_t sigma = (uint32_t)(((uint64_t)cr_exp2((def[k].s * 65536) / 6) * 78643) >> 16);
			n = add_point(S, P, pts, n, def[k].x, def[k].y, sigma, def[k].x << 8, def[k].y << 8,
				      (uint32_t)abs(def[k].v));
			V[j] = 1;
		}
	/* 6.7 */
	if (n > GM_FEAT_MAXPTS) {
		for (int a = 1; a < n; a++) {  /* stable insertion sort, descending strength */
			fpt t = pts[a];
			int b = a - 1;
			while (b >= 0 && pts[b].strength < t.strength) { pts[b + 1] = pts[b]; b--; }
			pts[b + 1] = t;
		}
		n = GM_FEAT_MAXPTS;
	}
	for (int k = 0; k < n; k++) {
		fpt *p = &pts[k];
		f6_descriptor(P, p);
		/* 6.9 */
		p->xr = (uint16_t)((p->xQ + 8) & 65520);
		p->yr = (uint16_t)((p->yQ + 8) & 65520);
		p->thr = p->theta >= 0 ? i16((p->theta + 128) & 65280) : i16(-((128 - p->theta) & 65280));
		p->band = p->yr < 5120 ? 1 : p->yr >= H * 256 - 5120 ? 2 : 0;
	}
	return n;
}

static int f6_anchors(const uint8_t *S, const uint8_t *D, int Q, int C, fpt *pts)
{
	static pyr_t P;
	f6_pyramid(S, &P);
	int n = f6_pass(S, D, &P, Q, C, 0, pts);
	if (n <= 60) n = f6_pass(S, D, &P, Q, C, 1, pts);
	return n;
}

/* ------------------------------------------------------------------------------------------ */
/* Ф7 coherence                                                                                */

static void coh_fn(const uint8_t *X, const uint8_t *M, const fpt *pts, int n, uint8_t *out)
{
	static int32_t gx[N], gy[N];
	static uint8_t m[N];
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int i = y * W + x;
			int32_t ax = 0, ay = 0, mu = 0;
			if (x >= 1 && x <= W - 2 && y >= 1 && y <= H - 2) {
				int all = 1;
				for (int dy = -1; dy <= 1; dy++)
					for (int dx = -1; dx <= 1; dx++) all &= M[i + dy * W + dx] == 1;
				if (all) {
					ax = X[i + 1] - X[i - 1];
					ay = X[i + W] - X[i - W];
					mu = ax * ax + ay * ay;
				}
			}
			m[i] = M[i];
			if (mu < 25 || !m[i]) { ax = ay = 0; m[i] = 0; }
			gx[i] = ax;
			gy[i] = ay;
		}
	for (int k = 0; k < n; k++) {
		int bx = pts[k].xr >> 8, by = pts[k].yr >> 8;
		int x0 = imax(bx - 16, 1), y0 = imax(by - 16, 1), x1 = imin(bx + 16, W - 2), y1 = imin(by + 16, H - 2);
		int32_t c0 = 0, sxx = 0, syy = 0, sxy = 0;
		for (int y = y0; y <= y1; y++)
			for (int x = x0; x <= x1; x++) {
				int i = y * W + x;
				c0 += m[i];
				sxx += gx[i] * gx[i];
				syy += gy[i] * gy[i];
				sxy += gx[i] * gy[i];
			}
		int32_t r = 0;
		if (c0 > 0 && c0 >= ((x1 - x0 + 1) * (y1 - y0 + 1)) / 2) {
			int32_t h = c0 >> 1;
			int64_t a = (sxx + h) / c0, b = (syy + h) / c0, c = (sxy + h) / c0, mm = (a + b) / 2;
			int32_t v = (int32_t)(((a * b - c * c) * 65536) / (mm * mm + 1));
			if (v < 0) v = 0;
			r = imax(65536 - v, 0);
		}
		out[k] = (uint8_t)(((uint32_t)r * 100u) >> 16);
	}
}

/* ------------------------------------------------------------------------------------------ */
/* Ф8 voting                                                                                   */

static void f8_vote(gm_feat *st, fpt *pts, int n, uint8_t *vote)
{
	int marked = 0;
	for (int k = 0; k < n; k++) marked += pts[k].flag > 0;
	if (!marked) return;
	static int8_t V[N];
	static int8_t cls[N];
	memset(V, 0, sizeof V);
	for (int k = 0; k < n; k++) {
		int cx = pts[k].xr >> 8, cy = pts[k].yr >> 8, s = pts[k].flag > 0 ? 1 : -1;
		for (int yy = cy - 15; yy <= cy + 14; yy++)
			for (int xx = cx - 15; xx <= cx + 14; xx++)
				if (xx >= 0 && xx < W && yy >= 0 && yy < H) V[yy * W + xx] = i8(V[yy * W + xx] + s);
	}
	int plus = 0;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int32_t s = 0, area = 0;
			for (int yy = imax(y - 15, 0); yy <= imin(y + 15, H - 1); yy++)
				for (int xx = imax(x - 15, 0); xx <= imin(x + 15, W - 1); xx++) {
					s += V[yy * W + xx];
					area++;
				}
			int32_t ma = (s + area / 2) / area;
			cls[y * W + x] = ma >= 2 ? 1 : ma < -3 ? -1 : 0;
			vote[y * W + x] = ma >= 2 ? 255 : ma < -3 ? 0 : 128;  /* M.md §6.7.1 VM */
			plus += ma >= 2;
		}
	st->pos = plus * 100 / N;
	for (int k = 0; k < n; k++) {
		int c = cls[(pts[k].yr >> 8) * W + (pts[k].xr >> 8)];
		if (pts[k].flag == 0 && c == 1) pts[k].flag = 3;
		else if (pts[k].flag > 0 && c == -1) pts[k].flag = -1;
	}
	st->neg = 0;
	for (int k = 0; k < n; k++) st->neg += pts[k].flag <= 0;
	st->dens = st->pos < 10 ? 0 : 1 + (st->pos > 64);
}

/* ------------------------------------------------------------------------------------------ */
/* Ф9, Ф10 point removal                                                                       */

static int remove_pts(fpt *pts, int n, const uint8_t *drop)
{
	int i = 0;
	while (i < n) {
		int px = (pts[i].xr + 128) >> 8, py = (pts[i].yr + 128) >> 8;
		int del = drop ? (px < W && py < H && drop[py * W + px]) : 0;
		if (del) {
			n--;
			if (i != n) pts[i] = pts[n];
			memset(&pts[n], 0, sizeof pts[n]);
		} else
			i++;
	}
	return n;
}

/* ------------------------------------------------------------------------------------------ */
/* Ф12 descriptor form, Ф13 partition, Ф14 neighbourhood                                       */

static uint32_t rev32(uint32_t v)
{
	uint32_t r = 0;
	for (int i = 0; i < 32; i++) r |= ((v >> i) & 1u) << (31 - i);
	return r;
}

static void f12_form(const fpt *p, int mode, gm_anchor *a)
{
	uint8_t b[16], o[16];
	for (int j = 0; j < 4; j++)
		for (int k = 0; k < 4; k++) b[4 * j + k] = (uint8_t)(p->h[j] >> (8 * k));
	for (int k = 0; k < 8; k++) {
		uint8_t u = (b[2 * k + 1] & 240) | (b[2 * k] & 15), v = (b[2 * k] & 240) | (b[2 * k + 1] & 15);
		if ((__builtin_popcount((unsigned)k) & 1) == 0) { o[k] = u; o[8 + k] = v; }
		else { o[k] = v; o[8 + k] = u; }
	}
	for (int j = 0; j < 4; j++)
		a->d[j] = (uint32_t)o[4 * j] | (uint32_t)o[4 * j + 1] << 8 | (uint32_t)o[4 * j + 2] << 16 |
			  (uint32_t)o[4 * j + 3] << 24;
	a->e[0] = p->m128;
	a->e[2] = p->g32;
	a->e[3] = p->m32;
	if (mode == GM_FEAT_ENROLL) {
		a->e[1] = a->e[4] = a->e[5] = 0;
	} else {
		uint32_t g = p->g32, m = p->m32;
		a->e[1] = rev32(p->m128);
		a->e[4] = (g & 0xff) | ((~g) & 0xff00) | ((~g) & 0xff0000) | (g & 0xff000000u);
		a->e[5] = (m >> 24) | ((m >> 8) & 0xff00) | ((m << 8) & 0xff0000) | (m << 24);
	}
}

static int f13_partition(fpt *pts, uint8_t *coh, int n)
{
	if (n == 0) return 0;
	if (n == 1) return pts[0].type == 0;
	int l = 0, r = n - 1, c = 0;
	for (;;) {
		int end = 0;
		while (pts[l].type == 0) {
			l++;
			c++;
			if (l >= r) { end = 1; break; }
		}
		if (end) break;
		while (pts[r].type == 1) {
			r--;
			if (r <= l) { end = 1; break; }
		}
		if (end) break;
		fpt t = pts[l];
		pts[l] = pts[r];
		pts[r] = t;
		uint8_t u = coh[l];
		coh[l] = coh[r];
		coh[r] = u;
	}
	if (c == r && pts[c].type == 0) c++;
	return c;
}

static void f14_nbr(const gm_feat *st, const uint8_t *D, const uint8_t *M, fpt *pts, int n)
{
	if (st->dens == 0) {
		for (int k = 0; k < n; k++) pts[k].nbr = 0;
		return;
	}
	uint8_t c2[GM_FEAT_COH];
	memset(c2, 0, sizeof c2);
	if (st->dens == 1) coh_fn(D, M, pts, n, c2);
	int32_t dn[GM_FEAT_COH];
	for (int i = 0; i < n; i++) {
		int32_t sw = 0, sq = 0, cnt = 1;
		for (int j = 0; j < n; j++) {
			if (j == i) continue;
			int dx = (pts[j].xr >> 8) - (pts[i].xr >> 8), dy = (pts[i].yr >> 8) - (pts[j].yr >> 8);
			int dd = dx * dx + dy * dy;
			if (dd <= 0 || dd >= 256) continue;
			int32_t w = GM_T3[dd];
			if (st->coh[j] >= 51) w = (w * 12) >> 3;
			sw += w;
			sq += i8(c2[j]);
			cnt += 100;
		}
		dn[i] = i8((sq * 100) / cnt);
		pts[i].nbr = imin(sw >> 3, 100);
	}
	if (st->dens == 1)
		for (int i = 0; i < n; i++)
			if (pts[i].flag != 0 && i8(st->coh[i]) > 30 && dn[i] > 65 && i8(c2[i]) > 65 && i8(pts[i].nbr) > 35)
				pts[i].flag = 0;
}

/* ------------------------------------------------------------------------------------------ */
/* Public interface                                                                            */

gm_feat *gm_feat_new(void)
{
	gm_feat *st = calloc(1, sizeof *st);
	return st;
}

void gm_feat_free(gm_feat *st) { free(st); }

void gm_feat_reset(gm_feat *st) { memset(st, 0, sizeof *st); }

void gm_feat_reset_match(gm_feat *st)
{
	st->pos = st->dens = st->neg = 0;
	memset(st->coh, 0, sizeof st->coh);
}

int gm_feat_extract(gm_feat *st, const uint8_t img[GM_N], int quality, int coverage, int mode, gm_feature *f)
{
	static label_t L;
	static uint8_t M[N], D[N], S[N];
	static fpt pts[MAXDET];

	memset(f, 0, sizeof *f);
	f->mode = mode;
	f->quality = quality;
	f->coverage = coverage;
	/* §6.2: an enrolment frame starts from a zero verification feature and leaves the stored
	 * verification state alone (only I deletes it, after a match). DECISIONS F-4. */
	struct { int pos, dens, neg; uint8_t coh[GM_FEAT_COH]; } keep = { 0 };
	if (mode == GM_FEAT_ENROLL) {
		keep.pos = st->pos, keep.dens = st->dens, keep.neg = st->neg;
		memcpy(keep.coh, st->coh, sizeof keep.coh);
		gm_feat_reset_match(st);
	}

	f0_label(img, &L);
	f1_mask(img, M);
	f2_dir(img, D);
	f3_smooth(img, S);
	f4_planes(S, D, M, f);
	f->level = mode == GM_FEAT_ENROLL ? f5_level(st, D, M, &L, coverage) : L.kappa;
	int n = f6_anchors(S, D, quality, coverage, pts);

	uint8_t c[GM_FEAT_COH];
	coh_fn(img, M, pts, n, c);
	memcpy(st->coh, c, (size_t)n);  /* Ф7: only positions 0..n−1 */

	f8_vote(st, pts, n, f->vote);

	static uint8_t drop[N];
	for (int i = 0; i < N; i++) drop[i] = !M[i];
	n = remove_pts(pts, n, drop);  /* Ф9 */

	if (L.phi) {  /* Ф10 */
		int cnt = 0;
		for (int i = 0; i < N; i++) cnt += L.Zm[i] == 0;
		if (cnt >= 50) {
			for (int y = 0; y < H; y++)
				for (int x = 0; x < W; x++) {
					int b = 0;
					for (int yy = imax(y - 2, 0); yy <= imin(y + 2, H - 1); yy++)
						for (int xx = imax(x - 2, 0); xx <= imin(x + 2, W - 1); xx++)
							b += L.Zm[yy * W + xx] == 0;
					drop[y * W + x] = b >= 2;
				}
			n = remove_pts(pts, n, drop);
		}
	}

	for (int by = 0; by < H / 4; by++)  /* Ф11 */
		for (int bx = 0; bx < W / 4; bx++) {
			int s = 0;
			for (int y = 0; y < 4; y++)
				for (int x = 0; x < 4; x++) s += M[(4 * by + y) * W + 4 * bx + x];
			f->roi[by * (W / 4) + bx] = s >= 8;
		}

	f->count0 = f13_partition(pts, st->coh, n);
	f14_nbr(st, D, M, pts, n);

	f->count = n;
	for (int k = 0; k < n; k++) {
		gm_anchor *a = &f->pts[k];
		a->type = (uint8_t)pts[k].type;
		a->x = pts[k].xr;
		a->y = pts[k].yr;
		a->angle = pts[k].thr;
		a->band = (uint8_t)pts[k].band;
		a->flag = (int8_t)pts[k].flag;
		a->nbr = (uint8_t)pts[k].nbr;
		f12_form(&pts[k], mode, a);
	}
	f->pos = st->pos;
	f->dens = st->dens;
	f->neg = st->neg;
	memcpy(f->coh, st->coh, sizeof f->coh);
	if (mode == GM_FEAT_ENROLL) {
		st->pos = keep.pos, st->dens = keep.dens, st->neg = keep.neg;
		memcpy(st->coh, keep.coh, sizeof keep.coh);
	}
	return 0;
}

/* GMFEAT text (FORMATS §6, F.md §4). Returns the length written (excluding NUL), or −1 if cap is short. */
int gm_feat_format(const gm_feature *f, char *buf, size_t cap)
{
	size_t len = 0;
#define OUT(...)                                                                                  \
	do {                                                                                      \
		int r_ = snprintf(buf + len, len < cap ? cap - len : 0, __VA_ARGS__);             \
		if (r_ < 0) return -1;                                                            \
		len += (size_t)r_;                                                                \
	} while (0)
	OUT("GMFEAT 1\nsize %d %d\n", W, H);
	OUT("scalar mode %d\nscalar quality %d\nscalar coverage %d\n", f->mode, f->quality, f->coverage);
	OUT("scalar count %d\nscalar count0 %d\nscalar level %d\n", f->count, f->count0, f->level);
	OUT("scalar pos %d\nscalar dens %d\nscalar neg %d\n", f->pos, f->dens, f->neg);
	const uint8_t *pl[3] = { f->hi, f->lo, f->orient };
	const char *nm[3] = { "hi", "lo", "orient" };
	for (int k = 0; k < 3; k++) {
		OUT("plane %s BITS %d %d\n", nm[k], HW, HH);
		for (int y = 0; y < HH; y++) {
			for (int x = 0; x < HW; x++) OUT("%c", pl[k][y * HW + x] ? '1' : '0');
			OUT("\n");
		}
	}
	OUT("plane roi BITS %d %d\n", W / 4, H / 4);
	for (int y = 0; y < H / 4; y++) {
		for (int x = 0; x < W / 4; x++) OUT("%c", f->roi[y * (W / 4) + x] ? '1' : '0');
		OUT("\n");
	}
	OUT("points anchors %d q=8 cols=type,x,y,angle,band,flag,nbr,d0,d1,d2,d3,e0,e1,e2,e3,e4,e5\n", f->count);
	for (int k = 0; k < f->count; k++) {
		const gm_anchor *a = &f->pts[k];
		OUT("%u\t%u\t%u\t%d\t%u\t%u\t%u", a->type, a->x, a->y, a->angle, a->band, (uint8_t)a->flag, a->nbr);
		for (int j = 0; j < 4; j++) OUT("\t%u", a->d[j]);
		for (int j = 0; j < 6; j++) OUT("\t%u", a->e[j]);
		OUT("\n");
	}
	OUT("points coh %d q=0 cols=v\n", GM_FEAT_COH);
	for (int k = 0; k < GM_FEAT_COH; k++) OUT("%u\n", f->coh[k]);
	OUT("end\n");
#undef OUT
	return len < cap ? (int)len : -1;
}
