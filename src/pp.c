/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module P — frame preprocessor. Written from SPEC/P.md v3 (clean-room); section numbers in
 * comments refer to that chapter. */
#include "gm168clean.h"
#include "internal.h"

#include <stdlib.h>
#include <string.h>

#define W GM_W
#define H GM_H
#define N GM_N

#define K1 2000
#define K2 1600

/* P processes every frame on its own (A-S8p1): the only session state is the dark frame of INIT. */
struct gm_pp {
	uint16_t D[N];
};

/* ------------------------------------------------------------------------------------------ */
/* Small helpers                                                                                */

static inline uint32_t rhu(uint32_t a, uint32_t b) { return (a + b / 2) / b; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int64_t lmin(int64_t a, int64_t b) { return a < b ? a : b; }
static inline int64_t lmax(int64_t a, int64_t b) { return a > b ? a : b; }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
static inline int32_t add32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline int med3(int a, int b, int c)
{
	if (a > b) { int t = a; a = b; b = t; }
	if (b > c) b = c;
	return a > b ? a : b;
}

/* ------------------------------------------------------------------------------------------ */
/* §3.12 smoothing                                                                              */

static const uint32_t K_G3_05[3] = { 6980, 51576, 6980 };
static const uint32_t K_G5_10[5] = { 3571, 16004, 26386, 16004, 3571 };
static const uint32_t K_G5_15[5] = { 7869, 15328, 19142, 15328, 7869 };
static const uint32_t K_BOX3[3] = { 21845, 21845, 21845 };

/* ------------------------------------------------------------------------------------------ */
/* §3.13 GRAD                                                                                   */

static uint32_t grad(const uint8_t *img, int thr, uint8_t val, uint8_t *mask)
{
	static uint16_t w[N];
	static int u[N], dd[N], Gx[N], Gy[N], Mg[N];
	for (int i = 0; i < N; i++) w[i] = (uint16_t)(img[i] << 8);
	gm_sm16(w, w, K_G5_10, 5);
	for (int i = 0; i < N; i++) u[i] = w[i] >> 8;

	memset(dd, 0, sizeof dd);
	for (int y = 0; y < H; y++)
		for (int x = 1; x < W - 1; x++)
			dd[y * W + x] = u[y * W + x + 1] - u[y * W + x - 1];
	for (int y = 0; y < H; y++) {
		int ym = y - 1 < 0 ? 1 : y - 1, yp = y + 1 >= H ? H - 2 : y + 1;
		for (int x = 0; x < W; x++)
			Gx[y * W + x] = (x == 0 || x == W - 1) ? 0
				: dd[ym * W + x] + 2 * dd[y * W + x] + dd[yp * W + x];
	}
	memset(dd, 0, sizeof dd);
	for (int y = 1; y < H - 1; y++)
		for (int x = 0; x < W; x++)
			dd[y * W + x] = u[(y + 1) * W + x] - u[(y - 1) * W + x];
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int xm = x - 1 < 0 ? 1 : x - 1, xp = x + 1 >= W ? W - 2 : x + 1;
			Gy[y * W + x] = (y == 0 || y == H - 1) ? 0
				: dd[y * W + xm] + 2 * dd[y * W + x] + dd[y * W + xp];
		}
	for (int i = 0; i < N; i++) Mg[i] = abs(Gx[i]) / 2 + abs(Gy[i]) / 2;

	uint32_t count = 0;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int32_t S = 0;
			for (int dy = -7; dy <= 7; dy++) {
				int yy = gm_refl(y + dy, H);
				for (int dx = -7; dx <= 7; dx++)
					S += Mg[yy * W + gm_refl(x + dx, W)];
			}
			int32_t Bx = (S * 291) >> 16;
			int hit = Bx > thr;
			count += hit;
			if (mask) mask[y * W + x] = hit ? val : 0;
		}
	return (count << 16) / N;
}

/* ------------------------------------------------------------------------------------------ */
/* §3.14 quality blocks                                                                         */

/* §3.14.2; if replace, M is replaced with the "blocks below median" mask. */
static int kog(const uint8_t *G, uint8_t *M, int replace)
{
	static int gx[N], gy[N], m2[N];
	memset(gx, 0, sizeof gx);
	memset(gy, 0, sizeof gy);
	memset(m2, 0, sizeof m2);
	for (int y = 1; y < H - 1; y++)
		for (int x = 1; x < W - 1; x++) {
			int in = 1;
			for (int dy = -1; dy <= 1 && in; dy++)
				for (int dx = -1; dx <= 1; dx++)
					if (!M[(y + dy) * W + x + dx]) { in = 0; break; }
			if (!in) continue;
			int i = y * W + x;
			gx[i] = G[i + 1] - G[i - 1];
			gy[i] = G[i + W] - G[i - W];
			m2[i] = gx[i] * gx[i] + gy[i] * gy[i];
		}

	int hist[101] = { 0 };
	int64_t sum = 0;
	int nv = 0;
	int bx[128], by[128], bidx[128], nb = 0;
	for (int cy = 9; cy <= 51; cy += 6)
		for (int cx = 9; cx <= 69; cx += 6) {
			if (!M[cy * W + cx]) continue;
			int n1 = 0, n2 = 0;
			int64_t Sxx = 0, Syy = 0, Sxy = 0;
			for (int y = cy - 9; y <= cy + 9; y++)
				for (int x = cx - 9; x <= cx + 9; x++) {
					int i = y * W + x;
					if (M[i]) n1++;
					if (m2[i] >= 25) {
						n2++;
						Sxx += gx[i] * gx[i];
						Syy += gy[i] * gy[i];
						Sxy += gx[i] * gy[i];
					}
				}
			if (n1 < 180) continue;
			int64_t coh;
			if (n2 < 60) coh = 0;
			else {
				int64_t a = (Sxx + n2 / 2) / n2, b = (Syy + n2 / 2) / n2, c = (Sxy + n2 / 2) / n2;
				int64_t m = (a + b) / 2;
				int64_t dq = ((a * b - c * c) * 65536) / (m * m + 1);
				coh = lmax(0, 65536 - lmax(0, dq));
			}
			int idx = (int)((coh * 100) >> 16);
			hist[idx]++;
			sum += coh;
			bx[nb] = cx; by[nb] = cy; bidx[nb] = idx; nb++;
			nv++;
		}
	int q = nv ? (int)((((sum + nv / 2) / nv) * 100) >> 16) : 0;

	if (replace) {
		int med = 0, cum = 0;
		for (int i = 0; i <= 100; i++) {
			cum += hist[i];
			if (cum >= (nv >> 1)) { med = i; break; }
		}
		static uint8_t mark[N];
		memset(mark, 0, sizeof mark);
		for (int b = 0; b < nb; b++) {
			if (bidx[b] > med) continue;
			for (int y = by[b] - 9; y <= by[b] + 8; y++)
				for (int x = bx[b] - 9; x <= bx[b] + 8; x++)
					if (M[y * W + x]) mark[y * W + x] = 1;
		}
		for (int i = 0; i < N; i++) M[i] = mark[i] ? 255 : 0;
	}
	return q;
}

/* §3.14.3 */
static int dolya(const uint8_t *G, const uint8_t *M)
{
	static const int ox[8] = { -1, 0, 1, 1, 1, 0, -1, -1 };
	static const int oy[8] = { -1, -1, -1, 0, 1, 1, 1, 0 };
	int total = 0, c4 = 0;
	for (int y = 1; y < H - 1; y++)
		for (int x = 1; x < W - 1; x++) {
			int i = y * W + x;
			if (!M[i]) continue;
			int b[8], ones = 0, tr = 0;
			for (int k = 0; k < 8; k++) {
				b[k] = G[(y + oy[k]) * W + x + ox[k]] - G[i] > 4;
				ones += b[k];
			}
			for (int k = 0; k < 8; k++) tr += b[k] != b[(k + 1) & 7];
			if (tr > 2) continue;
			total++;
			if (ones == 4) c4++;
		}
	return total ? c4 * 100 / total : 0;
}

/* §3.14.6 */
static int q2(const uint8_t *G, const uint8_t *M)
{
	static uint8_t Mc[N];
	memcpy(Mc, M, N);
	int q0 = kog(G, Mc, 0);
	int q = q0;
	if (q0 < 70) {
		int r = dolya(G, M);
		if (r < 20) {
			int f = (r << 8) / 20;
			q = (((q0 * f) >> 8) * f) >> 8;
		} else
			q += 15;
	}
	return clampi(q, 0, 100);
}

/* ------------------------------------------------------------------------------------------ */
/* §3.15 service label                                                                          */

static void put_label(uint8_t *img, int c, int fl, const uint8_t *Z)
{
	static const int8_t tab[10][5] = {
		{ -1, -1, -1, -1, -1 },
		{ 1, 0, -1, -1, -1 }, { 1, 1, -1, -1, -1 }, { 0, 1, -1, -1, -1 }, { 0, 0, -1, -1, -1 },
		{ -1, -1, 1, 0, 0 }, { -1, -1, 0, 1, 0 }, { -1, -1, 1, 1, 0 }, { -1, -1, 0, 0, 1 },
		{ -1, -1, 1, 0, 1 },
	};
	static const int pos[5] = { W - 8, W - 7, W - 5, W - 4, W - 3 };
	if (c == 0) return;
	int ok = 1;
	for (int x = 0; x <= W - 9; x++)
		if ((img[x] & 1) != (x & 1)) { ok = 0; break; }
	if (!ok) {
		for (int x = W - 8; x < W; x++) img[x] &= 0xfe;
		for (int x = 0; x <= W - 9; x++) img[x] = (uint8_t)((img[x] & 0xfe) | (x & 1));
	}
	for (int k = 0; k < 5; k++)
		if (tab[c][k] >= 0) img[pos[k]] = (uint8_t)((img[pos[k]] & 0xfe) | tab[c][k]);
	if (fl) {
		if ((img[W - 6] & 1) == 0) {
			img[W - 6] |= 1;
			for (int i = W; i < N; i++) img[i] = (uint8_t)((img[i] & 0xfe) | (Z[i] == 0 ? 1 : 0));
		} else {
			for (int i = W; i < N; i++)
				if (Z[i]) img[i] &= 0xfe;
		}
	}
}

/* ------------------------------------------------------------------------------------------ */
/* §3.16 GIST                                                                                   */

typedef struct {
	int32_t R, mn;
	uint32_t h[400];
	int pct[20];
	int nb;
} gist_t;

static void gist(const int32_t *v, const uint8_t *E, int32_t hi, int32_t lo, int nb, int np, gist_t *g)
{
	int32_t mn = 2147483392, mx = 0;
	uint32_t cnt = 0;
	memset(g, 0, sizeof *g);
	g->nb = nb;
	for (int i = 0; i < N; i++) {
		if (!E[i] || v[i] > hi || v[i] < lo) continue;
		if (v[i] < mn) mn = v[i];
		if (v[i] > mx) mx = v[i];
		cnt++;
	}
	g->R = (int32_t)((uint32_t)mx - (uint32_t)mn);
	g->mn = mn;
	if (g->R < 1) return;
	int32_t R = g->R;
	for (int i = 0; i < N; i++) {
		if (!E[i] || v[i] > hi || v[i] < lo) continue;
		int32_t tau = (v[i] - mn) * (nb - 1);
		int32_t b = tau / R, rho = tau - b * R;
		g->h[b] += (uint32_t)(R - rho);
		if (b < nb - 1) g->h[b + 1] += (uint32_t)rho;
	}
	uint32_t mass = cnt * (uint32_t)R;
	int step = clampi(100 / np, 1, 100);
	uint64_t thr[20];
	for (int k = 1; k <= np; k++) thr[k - 1] = (uint64_t)k * step * mass / 100;
	uint64_t c = 0;
	int j = 0;
	for (int i = 0; i <= nb - 2 && j < np; i++) {
		c += g->h[i];
		if (c < thr[j]) {
			if (thr[j] <= c + g->h[i + 1]) { g->pct[j] = i; j++; }
		} else {
			g->pct[j] = imax(i - 1, 0);
			j++;
		}
	}
	for (int k = 1; k < np; k++) g->pct[k] = imax(g->pct[k], g->pct[k - 1]);
}

static int32_t gval(const gist_t *g, int64_t b)
{
	return (int32_t)((uint32_t)((int32_t)((uint32_t)b * (uint32_t)g->R + 200u) / 399) + (uint32_t)g->mn);
}

/* mean over bins [a, b) */
static int64_t gmean(const gist_t *g, int a, int b)
{
	int64_t s = 0, m = 0;
	for (int i = a; i < b && i < g->nb; i++) {
		s += (uint32_t)((uint32_t)i * g->h[i]);
		m += g->h[i];
	}
	return s / (m + 1);
}

/* ------------------------------------------------------------------------------------------ */
/* §3.17 4-connected components                                                                 */

static int components(const uint8_t *set, int maxlab, int *lab, int *area)
{
	static int queue[2450];
	memset(lab, 0, N * sizeof *lab);
	int nl = 0;
	for (int i = 0; i < N; i++) {
		if (!set[i] || lab[i]) continue;
		if (nl >= maxlab) continue;
		nl++;
		lab[i] = nl;
		area[nl] = 1;
		int head = 0, tail = 0;
		queue[tail++] = i;
		while (head < tail) {
			int p = queue[head++], x = p % W, y = p / W;
			int nx[4] = { x - 1, x, x + 1, x }, ny[4] = { y, y - 1, y, y + 1 };
			for (int k = 0; k < 4; k++) {
				if (nx[k] < 0 || nx[k] >= W || ny[k] < 0 || ny[k] >= H) continue;
				int q = ny[k] * W + nx[k];
				if (!set[q] || lab[q]) continue;
				lab[q] = nl;
				area[nl]++;
				if (tail < 2450) queue[tail++] = q;
			}
		}
	}
	return nl;
}

/* ------------------------------------------------------------------------------------------ */
/* П1                                                                                           */

static int p1(const uint16_t *raw, uint16_t *F, int pct)
{
	for (int i = 0; i < N; i++) F[i] = raw[i] > 4095 ? 4095 : raw[i];
	int c = 0;
	for (int y = 2; y <= H - 3; y++)
		for (int x = 2; x <= W - 3; x++) {
			uint16_t v = F[y * W + x];
			if (v > 50 && v < 4050) c++;
		}
	if (!(c * 100 > pct * 4560)) return 0;
	for (int x = 1; x <= W - 2; x++) {
		uint16_t *f = F + x;
		if (f[W] == 0 || f[W] == 4095) f[W] = f[2 * W];
		if (f[(H - 2) * W] == 0 || f[(H - 2) * W] == 4095) f[(H - 2) * W] = f[(H - 3) * W];
		f[0] = f[W];
		f[(H - 1) * W] = f[(H - 2) * W];
	}
	return 1;
}

/* ------------------------------------------------------------------------------------------ */
/* П3                                                                                           */

/* 3.6, one pass from the initial gain 8192 (every frame is the first of its session, A-S8p1): G[i]
 * becomes the local ratio r where |r − 8192| < 328 and stays 8192 elsewhere. U32: the signal scaled to
 * the mean K1, for 3.8. */
static void p3_pass(const int32_t *SIG, const uint16_t *P0, uint16_t *G, uint64_t *U32)
{
	static uint32_t u[N];
	static uint16_t T[N], SM[N];
	uint32_t sU = 0;
	for (int i = 0; i < N; i++) {
		uint32_t a = (uint32_t)SIG[i] * 8192;
		u[i] = P0[i] ? rhu(a, P0[i]) : a;
		sU += u[i];
		T[i] = (uint16_t)u[i];
	}
	gm_sm16(T, SM, K_G5_15, 5);
	for (int i = 0; i < N; i++) {
		uint16_t r = (uint16_t)(SM[i] ? rhu((uint32_t)T[i] * 8192, SM[i]) : 8192);
		G[i] = abs((int)r - 8192) < 328 ? r : 8192;
	}
	uint32_t mu = (sU + N / 2) / N;
	if (mu == 0) mu = K1;
	uint32_t sc = rhu(K1 * 8192, mu);
	for (int i = 0; i < N; i++) U32[i] = ((uint64_t)u[i] * sc + 4096) >> 13;
}

/* П3 for a frame processed on its own: no gain map or white reference is carried in from other frames.
 * With the gain G1 fixed at 8192 the two gain maps of 3.6 are the same map G, so the auxiliary output
 * of 3.9 equals NORM (P.md uses it in П7; the caller passes NORM there). */
static void p3(const gm_pp *s, const uint16_t *F, uint16_t *NORM)
{
	static int32_t SIG[N];
	static uint16_t P0[N], G[N];
	static uint64_t U32[N];

	/* 3.2 */
	for (int i = 0; i < N; i++) {
		int16_t v = (int16_t)(uint16_t)(s->D[i] - F[i]);
		SIG[i] = v <= 0 ? 0 : v;
		P0[i] = 8192;
		G[i] = 8192;
	}
	/* 3.3 */
	int c = 0;
	for (int i = 0; i < N; i++) c += SIG[i] > 100;
	int ref = 0;
	if (c > 4100) {
		/* 3.4 */
		static uint16_t TMP[N], R[N], MED[N];
		for (int i = 0; i < N; i++) TMP[i] = (uint16_t)rhu((uint32_t)SIG[i] * 8192, P0[i]);
		memcpy(R, TMP, sizeof R);
		for (int y = 0; y < H; y++)
			for (int x = 1; x < W - 1; x++) {
				int i = y * W + x;
				R[i] = (uint16_t)med3(TMP[i - 1], TMP[i], TMP[i + 1]);
			}
		memcpy(MED, TMP, sizeof MED);
		for (int y = 1; y < H - 1; y++)
			for (int x = 1; x < W - 1; x++) {
				int i = y * W + x;
				MED[i] = (uint16_t)med3(R[i - W], R[i], R[i + W]);
			}
		for (int i = 0; i < N; i++)
			if (abs((int)TMP[i] - (int)MED[i]) > 800 && TMP[i] && MED[i])
				P0[i] = (uint16_t)rhu((uint32_t)P0[i] * TMP[i], MED[i]);

		/* 3.5: no reference signal from an earlier frame, so the frame counts as moving; 3.6 */
		p3_pass(SIG, P0, G, U32);
		ref = 1;
	}

	/* 3.7 */
	for (int i = 0; i < N; i++) P0[i] = (uint16_t)(add32(mul32(G[i], P0[i]), 4096) >> 13);

	/* 3.8–3.9: the white reference of this frame is U32 where |U32 − K1| < K2 (zero elsewhere, and
	 * everywhere when 3.6 did not run); NORM is normalised by P0 where the reference is not zero. */
	for (int i = 0; i < N; i++) {
		if (!ref || llabs((int64_t)U32[i] - K1) >= K2) {
			NORM[i] = (uint16_t)SIG[i];
		} else {
			int32_t a = SIG[i] * 8192;
			NORM[i] = (uint16_t)(P0[i] ? (a + P0[i] / 2) / P0[i] : a);
		}
	}
}

/* ------------------------------------------------------------------------------------------ */
/* П4 LCN                                                                                       */

/* Steps 1-2. */
static void lcn_pre(const uint16_t *X, const uint8_t *M, uint16_t *I)
{
	static uint16_t T[N];
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int i = y * W + x;
			if (!M[i]) { T[i] = 3000; continue; }
			uint32_t s = 0, k = 0;
			for (int yy = imax(0, y - 5); yy <= imin(H - 1, y + 5); yy++)
				for (int xx = imax(0, x - 5); xx <= imin(W - 1, x + 5); xx++)
					if (M[yy * W + xx]) { s += X[yy * W + xx]; k++; }
			int32_t v = (int32_t)X[i] - (int32_t)rhu(s, k) + 3000;
			T[i] = (uint16_t)(v < 0 ? 0 : v);
		}
	memcpy(I, T, sizeof T);
	for (int y = 1; y < H - 1; y++)
		for (int x = 1; x < W - 1; x++) {
			int i = y * W + x;
			uint32_t v = 4u * T[i] + 2u * (T[i - 1] + T[i + 1] + T[i - W] + T[i + W]) +
				     T[i - W - 1] + T[i - W + 1] + T[i + W - 1] + T[i + W + 1] + 8;
			I[i] = (uint16_t)(v >> 4);
		}
}

/* Step 3. */
static void cross_ext(const uint16_t *I, int32_t *Cmax, int32_t *Cmin)
{
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int32_t mx = 0, mn = 65536;
			for (int xx = imax(0, x - 5); xx <= imin(W - 1, x + 5); xx++) {
				int32_t v = I[y * W + xx];
				if (v > mx) mx = v;
				if (v < mn) mn = v;
			}
			for (int yy = imax(0, y - 5); yy <= imin(H - 1, y + 5); yy++) {
				int32_t v = I[yy * W + x];
				if (v > mx) mx = v;
				if (v < mn) mn = v;
			}
			Cmax[y * W + x] = mx;
			Cmin[y * W + x] = mn;
		}
}

static void lcn(const uint16_t *X, const uint8_t *M, uint8_t *A8, int *LC, uint32_t *Hr)
{
	static uint16_t I[N];
	static int32_t Cmax[N], Cmin[N], U[N], L[N];
	lcn_pre(X, M, I);
	cross_ext(I, Cmax, Cmin);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int i = y * W + x;
			int32_t u = Cmax[i], l = Cmin[i];
			static const int d[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
			for (int k = 0; k < 4; k++) {
				int xx = x + d[k][0], yy = y + d[k][1];
				if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
				if (Cmax[yy * W + xx] < u) u = Cmax[yy * W + xx];
				if (Cmin[yy * W + xx] > l) l = Cmin[yy * W + xx];
			}
			U[i] = u;
			L[i] = l;
		}
	for (int i = 0; i < N; i++) {
		if (!M[i]) { A8[i] = 255; continue; }
		int32_t sv;
		if (U[i] == L[i]) sv = 255;
		else sv = clampi(((I[i] - L[i]) * 255) / (U[i] - L[i]), 0, 255);
		A8[i] = (uint8_t)(255 - sv);
	}
	if (LC) {
		int nL = 0;
		for (int i = 0; i < N; i++)
			if (M[i] && U[i] - L[i] < 50) nL++;
		*LC = nL > N / 5;
		memset(Hr, 0, 200 * sizeof *Hr);
		if (*LC)
			for (int i = 0; i < N; i++)
				if (M[i]) Hr[clampi(U[i] - L[i], 0, 199)]++;
	}
}

/* ------------------------------------------------------------------------------------------ */
/* П6                                                                                           */

static int tv(const uint8_t *img, const uint8_t *M)
{
	uint32_t s = 0, k = 0;
	for (int i = 0; i < N; i++)
		if (M[i]) { s += img[i]; k++; }
	int f = (int)(s / (k + 1));
	int xs = 0, xe = 0;
	for (int x = 0; x < W; x++) {
		int has = 0;
		for (int y = 0; y < H; y++) has |= M[y * W + x] != 0;
		if (has) { xs = x; break; }
	}
	for (int x = W - 1; x >= 1; x--) {
		int has = 0;
		for (int y = 0; y < H; y++) has |= M[y * W + x] != 0;
		if (has) { xe = x; break; }
	}
	int P[W];
	for (int x = xs; x <= xe; x++) {
		int sum = 0;
		for (int y = 0; y < H; y++) sum += M[y * W + x] ? img[y * W + x] : f;
		P[x] = sum * 256 / H;
	}
	int T = 0;
	for (int x = xs; x < xe; x++) T += abs(P[x + 1] - P[x]);
	if (xe != xs) return ((W - 1) * T / (xe - xs)) >> 8;
	return T;
}

static void ds(const uint16_t *X, const uint8_t *M, int fgp, uint16_t *out)
{
	for (int x = 0; x < W; x++) {
		if (fgp < 96) {
			uint32_t sum = 0, k = 0;
			for (int y = 0; y < H; y++)
				if (M[y * W + x]) { sum += X[y * W + x]; k++; }
			int16_t m = k ? (int16_t)(sum / k) : 0;
			for (int y = 0; y < H; y++) {
				int i = y * W + x;
				if (!M[i]) { out[i] = 5000; continue; }
				int16_t v = (int16_t)(uint16_t)(X[i] - m + 5000);
				out[i] = (uint16_t)(v < 1 ? 0 : v);
			}
		} else {
			uint32_t sum = 0;
			for (int y = 0; y < H; y++) sum += X[y * W + x];
			uint32_t m = sum / H;
			for (int y = 0; y < H; y++) {
				int i = y * W + x;
				int16_t v = (int16_t)(uint16_t)(X[i] - m + 5000);
				out[i] = (uint16_t)(v <= 0 ? 0 : v);
			}
		}
	}
}

static int64_t corr(const uint8_t *A, const uint8_t *B, const uint8_t *M)
{
	int64_t sa = 0, sb = 0;
	for (int i = 0; i < N; i++) {
		sa += M[i] ? A[i] : 122;
		sb += M[i] ? B[i] : 122;
	}
	int64_t ma = sa / N, mb = sb / N, Sab = 0, Saa = 0, Sbb = 0;
	for (int i = 0; i < N; i++) {
		int64_t a = (M[i] ? A[i] : 122) - ma, b = (M[i] ? B[i] : 122) - mb;
		Sab += a * b; Saa += a * a; Sbb += b * b;
	}
	uint64_t r = gm_isqrt64((uint64_t)Saa * (uint64_t)Sbb);
	return r ? Sab * 256 / (int64_t)r : 0;
}

/* ------------------------------------------------------------------------------------------ */
/* П8                                                                                           */

/* §3.18: 8-connected growth of R (0/1) over pixels with (int16)V >= t. Edge pixels of R do not
 * expand; interior pixels expand whatever their own V. */
static void grow(const int32_t *V, int32_t t, uint8_t *R)
{
	int16_t t16 = (int16_t)t;
	int changed = 1;
	while (changed) {
		changed = 0;
		for (int y = 1; y < H - 1; y++)
			for (int x = 1; x < W - 1; x++) {
				int p = y * W + x;
				if (!R[p]) continue;
				for (int dy = -1; dy <= 1; dy++)
					for (int dx = -1; dx <= 1; dx++) {
						int q = p + dy * W + dx;
						if (q == p || R[q] || (int16_t)V[q] < t16) continue;
						R[q] = 1;
						changed = 1;
					}
			}
	}
}

/* 8.7 / 8.9а: grow from the seeds and give every pixel of the region Lb = 3. seed is overwritten. */
static void grow_label(const int32_t *V, int64_t t, uint8_t *seed, uint8_t *Lb)
{
	grow(V, (int32_t)t, seed);
	for (int i = 0; i < N; i++)
		if (seed[i]) Lb[i] = 3;
}

static const int NB8[8][2] = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 },
			       { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } }; /* (dy, dx) */

static void acc_map(const int32_t *mag, const int8_t *dir, const uint8_t *E, const uint8_t *cond, int32_t *Acc)
{
	for (int p = 0; p < N; p++) {
		if (!E[p] || !cond[p]) { Acc[p] = 0; continue; }
		int16_t a = 0;
		int c = p;
		for (int s = 0; s < 6; s++) {
			if (dir[c] < 0) break;
			a = (int16_t)(a + mag[c]);
			c += NB8[dir[c]][0] * W + NB8[dir[c]][1];
		}
		Acc[p] = a;
	}
}

typedef struct { int32_t S5, S6, S7, S8; } slope_t;

static slope_t slope_stats(const int32_t *v, const uint8_t *E, int32_t lo)
{
	static gist_t g;
	slope_t s;
	gist(v, E, 32767, lo, 400, 10, &g);
	/* pct[j] is the (j + 1)·10 % percentile (§3.16): S5 = 50 %, S7 = 90 %, S8 = 80 % (P.md v3 8.5). */
	s.S5 = gval(&g, g.pct[4]);
	s.S6 = gval(&g, gmean(&g, g.pct[2], g.pct[6] + 1));
	s.S7 = gval(&g, g.pct[8]);
	s.S8 = gval(&g, g.pct[7]);
	return s;
}

static int p8(const gm_pp *s, const uint16_t *F, const uint8_t *MASK, int fg)
{
	static uint8_t E[N];
	static int32_t Dd[N], G1a[N], Dr[N], Ri[N], G2a[N], Acc[N];
	static uint16_t tmp[N];
	static int8_t dDr[N], dRi[N];
	static uint8_t Lb[N], cond[N], seed[N];
	static int lab[N];

	/* 8.1 */
	memcpy(E, MASK, N);
	for (int y = 0; y < H; y++) {
		for (int x = 0, c = 0; x < W && c < 6; x++)
			if (MASK[y * W + x]) { E[y * W + x] = 0; c++; }
		for (int x = W - 1, c = 0; x >= 0 && c < 6; x--)
			if (MASK[y * W + x]) { E[y * W + x] = 0; c++; }
	}
	for (int x = 0; x < W; x++) {
		for (int y = 0, c = 0; y < H && c < 6; y++)
			if (MASK[y * W + x]) { E[y * W + x] = 0; c++; }
		for (int y = H - 1, c = 0; y >= 0 && c < 6; y--)
			if (MASK[y * W + x]) { E[y * W + x] = 0; c++; }
	}
	int off = s->D[0] < 4096 ? 7095 : 0;
	for (int i = 0; i < N; i++) {
		int16_t v = (int16_t)(s->D[i] - F[i] + off);
		Dd[i] = v < 0 ? 0 : v;
	}

	/* 8.2: no background model of artefacts — it would be learnt over earlier frames, and its analysis
	 * (8.9а) needs more than 20 of them. */

	/* 8.3 */
	for (int i = 0; i < N; i++) tmp[i] = (uint16_t)Dd[i];
	gm_sm16(tmp, tmp, K_G3_05, 3);
	for (int i = 0; i < N; i++) G1a[i] = tmp[i];
	static gist_t g;
	gist(G1a, E, 9600, 5250, 400, 20, &g);
	int64_t lowP[5], lowM[5], highP[5], highM[5];
	for (int k = 0; k < 5; k++) {
		lowP[k] = gval(&g, g.pct[k]);
		lowM[k] = gval(&g, gmean(&g, 0, g.pct[k]));
		highP[k] = gval(&g, g.pct[18 - k]);
		highM[k] = gval(&g, gmean(&g, g.pct[18 - k], 400));
	}
	int64_t med = gval(&g, g.pct[9]);
	int64_t band = gval(&g, gmean(&g, g.pct[6], g.pct[12]));
	int64_t ctr = (med + band) >> 1;

	int64_t lowB, highB;
	int kl, kh;
	{
		const int64_t Tl = 400;
		int64_t d[5];
		for (int k = 0; k < 5; k++) d[k] = ctr - lowM[k];
		if (d[0] < Tl) { lowB = -1; kl = 0; }
		else {
			int k;
			for (k = 1; k <= 4; k++)
				if (d[k] < Tl) break;
			if (k <= 4) {
				lowB = lowP[k - 1] + (lowP[k] - lowP[k - 1]) * (d[k - 1] - Tl) / (d[k - 1] - d[k] + 1);
				kl = k;
			} else {
				lowB = lmin(lowP[4] + (ctr - lowP[4]) * (d[4] - Tl) / (d[4] + 1), ctr - Tl);
				kl = 5;
			}
		}
	}
	{
		const int64_t Th = 400;
		int64_t e[5];
		for (int k = 0; k < 5; k++) e[k] = highM[k] - ctr;
		if (e[0] < Th) { highB = -1; kh = 0; }
		else {
			int k;
			for (k = 1; k <= 4; k++)
				if (e[k] < Th) break;
			if (k <= 4) {
				highB = highP[k] + (highP[k - 1] - highP[k]) * (Th - e[k]) / (e[k - 1] - e[k] + 1);
				kh = k;
			} else {
				highB = lmax(ctr + (highP[4] - ctr) * Th / (highP[4] - ctr + 1), ctr + Th);
				kh = 5;
			}
		}
	}

	/* 8.4 */
	int K = 0;
	int64_t otsu;
	{
		int64_t Q[400], Qn[400], Cs[400];
		memset(Cs, 0, sizeof Cs);
		for (int i = 0; i < 400; i++) Q[i] = g.h[i] >> 4;
		for (int pass = 0; pass < 2; pass++) {
			memcpy(Qn, Q, sizeof Q);
			for (int i = 10; i <= 389; i++) {
				int64_t sum = 0;
				for (int j = i - 10; j <= i + 10; j++) sum += Q[j];
				Qn[i] = (sum + 10) / 21;
				if (pass == 1) Cs[i] = sum;
			}
			memcpy(Q, Qn, sizeof Q);
		}
		for (int i = 390; i < 400; i++) Q[i] = Q[389];

		int64_t Nt = 0;
		for (int i = 0; i < 400; i++) Nt += Q[i];
		int tbest = 399;
		if (Nt == 0) tbest = 0;
		else {
			int64_t p[400], Wt = 0, Mt = 0, w0 = 0, m0 = 0, best = -1;
			for (int i = 0; i < 400; i++) { p[i] = (Q[i] << 16) / Nt; Wt += p[i]; Mt += i * p[i]; }
			for (int t = 0; t <= 398; t++) {
				w0 += p[t];
				m0 += t * p[t];
				if (w0 == 0 || w0 == Wt) continue;
				int64_t dl = (m0 * 65536) / w0 - ((Mt - m0) * 65536) / (Wt - w0);
				int64_t sc = (((Wt - w0) * w0) >> 16) * ((dl * dl) >> 16);
				if (sc > best) { best = sc; tbest = t; }
			}
		}
		otsu = gval(&g, tbest);

		int cstar = 0;
		int64_t maxCs = Cs[0];
		for (int i = 1; i < 400; i++)
			if (Cs[i] > maxCs) { maxCs = Cs[i]; cstar = i; }
		if (maxCs > 0) {
			int iR = 200;
			for (int i = 201; i <= 389; i++)
				if (Q[i] > Q[iR]) iR = i;
			int iL = 200;
			int64_t best = Q[200];
			for (int i = 200; i >= 10; i--)
				if (Q[i] > best) { best = Q[i]; iL = i; }
			Q[200] = best;
			int64_t ratio = ((Cs[iL] + 1) * 100) / (Cs[iR] + 1);
			if (iR - iL > 160 && ratio >= 31 && ratio <= 332) K = 1;
			int i = 10;
			while (i < 390) {
				int ismax = 1;
				for (int o = 1; o <= 10; o++)
					if (Q[i + o] > Q[i] || Q[i - o] > Q[i]) { ismax = 0; break; }
				if (!ismax) { i++; continue; }
				int64_t v = Q[i] - Q[cstar] / 150;
				if (Q[i + 10] <= v && Q[i - 10] <= v && 30 * maxCs <= 100 * Cs[i]) {
					int64_t valley = maxCs;
					int a = i < cstar ? i : cstar, b = i < cstar ? cstar : i;
					for (int j = a; j < b; j++) valley = lmin(valley, Cs[j]);
					if (valley * 100 <= 65 * Cs[i] && valley * 100 <= 40 * maxCs) { K = 2; break; }
				}
				i += 11;
			}
		}
	}

	/* 8.5 */
	for (int p = 0; p < N; p++) {
		Dr[p] = Ri[p] = 0;
		dDr[p] = dRi[p] = -1;
		if (!E[p]) continue;
		int x = p % W, y = p / W;
		for (int k = 0; k < 8; k++) {
			int yy = y + NB8[k][0], xx = x + NB8[k][1];
			if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
			int q = yy * W + xx;
			if (!E[q]) continue;
			int16_t dd = (int16_t)(G1a[p] - G1a[q]), rr = (int16_t)(G1a[q] - G1a[p]);
			if (dd > 0 && dd > Dr[p]) { Dr[p] = dd; dDr[p] = (int8_t)k; }
			if (rr > 0 && rr > Ri[p]) { Ri[p] = rr; dRi[p] = (int8_t)k; }
		}
	}
	for (int i = 0; i < N; i++) tmp[i] = (uint16_t)(Dr[i] > Ri[i] ? Dr[i] : Ri[i]);
	gm_sm16(tmp, tmp, K_BOX3, 3);
	for (int i = 0; i < N; i++) G2a[i] = tmp[i];
	slope_t sl = slope_stats(G2a, E, 1);
	int64_t m56 = (sl.S6 + sl.S5) >> 1;
	int64_t tau = lmax(30, (sl.S8 - m56) * 40 / 100) + m56;
	tau = lmax(tau, 150);
	if (tau >= 300) tau = 300;

	/* 8.6 */
	int top = highB >= 1 && kh >= 1, bot = lowB >= 1 && kl >= 1;
	int skip = !(top || bot);
	if (!skip) {
		int64_t S5 = sl.S5, S7 = sl.S7, S8 = sl.S8;
		if (S7 - S5 < 40 || (S8 - S5 < 30 && S7 - S5 < 50) || S7 < 100 || (S8 < 90 && S7 < 120)) skip = 1;
	}
	int Z = 0;
	if (top && bot) {
		int64_t u = (band - lowM[0]) - (highM[0] - band);
		if (llabs(u) >= 101) Z = (highM[0] - band < band - lowM[0]) ? 2 : 1;
		else {
			int64_t u2 = (band - lowM[1]) - (highM[1] - band);
			if (llabs(u2) > 80) Z = (highM[1] - band < band - lowM[1]) ? 2 : 1;
			else Z = 0;
		}
	} else if (top) Z = 1;
	else if (bot) Z = 2;

	/* 8.7 */
	memset(Lb, 0, sizeof Lb);
	if (!skip && top) {
		for (int i = 0; i < N; i++) cond[i] = G1a[i] > highB || G2a[i] > tau;
		acc_map(Dr, dDr, E, cond, Acc);
		slope_t a = slope_stats(Acc, E, 2);
		int64_t mp = (a.S6 + a.S5) >> 1;
		int64_t thrA = lmax(600, (a.S7 - mp) * 200 / 100 + mp + (Z == 2 ? 60 : 0));
		int64_t vB = lmax(mp + lmax(50, (a.S8 - mp) * 250 / 100), 250);
		int64_t vC = lmax(lmin(mp, vB), 250) * 100 / 40;
		int64_t vBig = lmax(highP[3], 500 + highB);
		int strong = 0;
		memset(seed, 0, sizeof seed);
		for (int p = 0; p < N; p++) {
			if (!E[p]) continue;
			if (G1a[p] > 9600 || Acc[p] > thrA) { Lb[p] = 3; strong++; seed[p] = 1; }
			else if (Acc[p] > vB) {
				if (G1a[p] > vBig) { Lb[p] = 3; strong++; } /* strong, but not a seed (P.md v4 8.7) */
				else Lb[p] = 2;
			}
			else if (Acc[p] > vC) Lb[p] = 1;
		}
		if (strong > 50) grow_label(Acc, lmax(vB, thrA - 60), seed, Lb);
	}
	if (!skip && bot) {
		for (int i = 0; i < N; i++) cond[i] = G1a[i] < lowB || G2a[i] > tau;
		acc_map(Ri, dRi, E, cond, Acc);
		slope_t a = slope_stats(Acc, E, 2);
		int64_t mp = (a.S6 + a.S5) >> 1;
		int64_t thrA = lmax(600, (a.S7 - mp) * 220 / 100 + mp + (Z == 1 ? 60 : 0));
		int64_t vB = lmax(mp + lmax(50, (a.S8 - mp) * 300 / 100), 250);
		int64_t vC = mp * 280 / 100;
		int strong = 0;
		memset(seed, 0, sizeof seed);
		for (int p = 0; p < N; p++) {
			if (!E[p]) continue;
			if (G1a[p] < 5250 || Acc[p] > thrA) { Lb[p] = 3; strong++; seed[p] = 1; }
			else if (Lb[p] == 0) {
				if (Acc[p] > vB) Lb[p] = 2;
				else if (Acc[p] > vC) Lb[p] = 1;
			}
		}
		if (strong > 50) grow_label(Acc, lmax(vB, thrA - 60), seed, Lb);
	}

	/* 8.8 */
	{
		int64_t th = K == 2 ? otsu : highM[4];
		int nb1 = 0;
		for (int i = 0; i < N; i++) { cond[i] = E[i] && G1a[i] > th; nb1 += cond[i]; }
		if (nb1 > 4) {
			int area[26] = { 0 };
			int nl = components(cond, 25, lab, area);
			int amax = 0, ncomp = 0;
			for (int l = 1; l <= nl; l++) {
				amax = imax(amax, area[l]);
				ncomp += area[l] > 1;
			}
			if ((6 * nb1 <= 10 * amax || 15 * N <= 100 * amax) && ncomp < 5) {
				K = 3;
				if (8 * nb1 <= 10 * amax) K = 4;
			}
		}
	}

	/* 8.9 */
	{
		uint32_t sum = 0, k = 0;
		for (int i = 0; i < N; i++)
			if (G2a[i] > 0) { sum += (uint32_t)G2a[i]; k++; }
		int32_t mu = k ? (int32_t)rhu(sum, k) : 0;
		int32_t th = mu * 3 / 2;
		/* spot persistence over earlier frames: none, so every spot of this frame counts */
		for (int i = 0; i < N; i++) cond[i] = G2a[i] > th;
		int area[71] = { 0 };
		int nl = components(cond, 70, lab, area);
		int sel[3] = { 0, 0, 0 };
		for (int t = 0; t < 3; t++) {
			int best = 0;
			for (int l = 1; l <= nl; l++) {
				if (area[l] <= 75 || l == sel[0] || l == sel[1]) continue;
				if (!best || area[l] > area[best]) best = l;
			}
			sel[t] = best;
		}
		for (int i = 0; i < N; i++)
			/* only unlabelled pixels: labels 1 and 2 from 8.7 stay (P.md v3 8.9, A-001 p.3) */
			if (lab[i] && Lb[i] == 0 && (lab[i] == sel[0] || lab[i] == sel[1] || lab[i] == sel[2]))
				Lb[i] = 3;
	}

	/* 8.10 */
	for (int y = 3; y <= 60; y++)
		for (int x = 3; x <= 76; x++)
			if (F[y * W + x] < 50) Lb[y * W + x] = 3;

	/* 8.11 */
	int n3 = 0;
	for (int i = 0; i < N; i++) n3 += Lb[i] == 3;
	if (30 * fg < 100 * n3 || (K == 2 && 10 * fg < 100 * n3)) return 50001;
	return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* Session                                                                                      */

gm_pp *gm_pp_new(const uint16_t dark[N])
{
	gm_pp *s = calloc(1, sizeof *s);
	if (!s) return NULL;
	if (!p1(dark, s->D, 85)) { free(s); return NULL; }
	return s;
}

void gm_pp_free(gm_pp *s) { free(s); }

int gm_pp_frame(const gm_pp *s, const uint16_t raw[N], uint8_t out[N], int *quality, int *coverage)
{
	static uint16_t F[N], NORM[N], X2[N];
	static uint8_t MASK[N], A8[N], MASKG[N], B[N], E[N], Bm[N], NM[N], V[N], Mw[N];
	static uint16_t J[N];
	static int32_t Cmax[N], Cmin[N];
	static uint32_t Hr[200];

	/* П1 */
	if (!p1(raw, F, 50)) {
		memset(out, 0, N);
		*quality = *coverage = 0;
		return GM_PP_UNDERFILL;
	}

	/* П2 */
	int fg, fgp;
	{
		int cn = 0;
		int32_t sum = 0;
		for (int i = 0; i < N; i++) {
			int e = (int)s->D[i] - (int)F[i];
			if (e > 120) { cn++; sum += e; }
		}
		int Tfg;
		if (cn == 0) Tfg = 120;
		else {
			int t = (sum / cn) / 5;
			Tfg = cn > 800 ? t : imax(120, t);
		}
		int nb = 0;
		for (int i = 0; i < N; i++) {
			int e = (int)s->D[i] - (int)F[i];
			int bg1 = e < Tfg, bg2 = F[i] == 4095;
			MASK[i] = (bg1 || bg2) ? 0 : 255;
			nb += bg1 + bg2;
		}
		fg = N - nb;
		fgp = fg * 100 / N;
	}

	/* П3 */
	p3(s, F, NORM);

	/* П4 */
	int LC;
	lcn(NORM, MASK, A8, &LC, Hr);

	/* П5 */
	grad(A8, 100, 255, MASKG);

	/* П6 */
	uint8_t *OUT = out;
	memcpy(OUT, A8, N);
	int S = 0;
	{
		int tvA = tv(A8, MASK);
		if (tvA >= 600) {
			ds(NORM, MASK, fgp, X2);
			lcn(X2, MASK, B, NULL, NULL);
			int64_t rho = corr(A8, B, MASK);
			int tvB = tv(B, MASK);
			const int lo = 2500, hi = 5000;
			int sw;
			if (tvA < lo) sw = tvB < 480 && rho < 235;
			else if (tvA < hi) {
				int T = (((tvA - lo) * 600 * 179) / (hi - lo) + 600 * 205) >> 8;
				sw = tvB < T || (T * 100 > tvB * 75 && rho < 220);
			} else if (tvA < hi + lo) {
				int T = ((tvA - hi) * 1200) / (hi - lo) + 900;
				sw = tvB < T || (T * 100 > tvB * 80 && rho < 200);
			} else sw = 1;
			if (sw) { memcpy(OUT, B, N); S = 1; }
		}
	}

	/* П7 */
	int code7 = 0, susp = 0;
	{
		/* Y = DS(AUX) when П6 switched, for all steps of П7 (P.md v4 П7); AUX = NORM here (П3). */
		const uint16_t *Y = NORM;
		if (S == 1) { ds(NORM, MASK, fgp, X2); Y = X2; }
		lcn_pre(Y, MASK, J);
		static int hist[5000];
		memset(hist, 0, sizeof hist);
		int km = 0;
		for (int i = 0; i < N; i++)
			if (MASK[i]) { hist[imin(J[i] >> 2, 4999)]++; km++; }
		int hi = 0, lo = 0, cum = 0;
		for (int b = 4999; b >= 0; b--) {
			cum += hist[b];
			if (cum * 100 >= 15 * km) { hi = 4 * b; break; }
		}
		cum = 0;
		for (int b = 0; b < 5000; b++) {
			cum += hist[b];
			if (cum * 100 >= 5 * km) { lo = 4 * b; break; }
		}
		if (hi - lo < 100) hi = lo + 100;
		for (int i = 0; i < N; i++)
			E[i] = MASK[i] ? (uint8_t)(255 - clampi((((int)J[i] - lo) * 255) / (hi - lo), 0, 255)) : 255;

		grad(E, 80, 255, Bm);
		int z0 = 0;
		for (int i = 0; i < N; i++) z0 += MASK[i] && Bm[i] == 0;
		int ALT = 0;
		if (100 * z0 > 30 * km) {
			for (int i = 0; i < N; i++) NM[i] = (MASK[i] && Bm[i] == 0) ? 255 : 0;
			if (q2(E, NM) < 15) ALT = 1;
		}
		int covQ = ALT ? 100 * z0 / N : 100 * km / N;
		const uint8_t *MC = ALT ? NM : MASKG;

		cross_ext(Y, Cmax, Cmin);
		uint32_t sum = 0, k = 0;
		for (int i = 0; i < N; i++) {
			if (!MC[i]) continue;
			int lq;
			if (!MASK[i]) lq = 255;
			else if (Cmax[i] == Cmin[i]) lq = 0;
			else lq = 255 - clampi(((Y[i] - Cmin[i]) * 255) / (Cmax[i] - Cmin[i]), 0, 255);
			sum += (uint32_t)abs(OUT[i] - lq);
			k++;
		}
		uint32_t d = k ? rhu(sum, k) : 0;
		/* Td for fewer than 100 frames of white reference. The repeat of П3 (П7.6) only refreshed the
		 * state kept for later frames, so it is not done. */
		if (d > 64) {
			susp = 1;
			int level;
			if (covQ > 40) { code7 = 30001; level = 2; }
			else { code7 = 0; level = 4; }
			put_label(OUT, level, ALT, MC);
		}
	}

	/* П8 */
	int code8 = p8(s, F, MASK, fg);

	/* П9 */
	int q, cov;
	{
		int has255 = 0;
		for (int i = 0; i < N; i++) has255 |= OUT[i] == 255;
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++) {
				int i = y * W + x;
				if (!has255) { V[i] = 255; continue; }
				int all = OUT[i] == 255;
				static const int d[8][2] = { { -1, 0 }, { 1, 0 }, { -2, 0 }, { 2, 0 },
							     { 0, -1 }, { 0, 1 }, { 0, -2 }, { 0, 2 } };
				for (int k = 0; k < 8 && all; k++) {
					int xx = x + d[k][0], yy = y + d[k][1];
					if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
					if (OUT[yy * W + xx] != 255) all = 0;
				}
				V[i] = all ? 0 : 255;
			}
		int nv = 0;
		for (int i = 0; i < N; i++) nv += V[i] != 0;
		int32_t area = (nv << 16) / N;
		memcpy(Mw, V, N);
		int q0 = kog(OUT, Mw, 1);
		q = q0;
		if (q0 < 70) {
			int r = dolya(OUT, Mw);
			if (r < 35) {
				int f = (r << 8) / 35;
				q = (((q0 * f) >> 8) * f) >> 8;
			}
		}
		int32_t cv = (int32_t)grad(OUT, 120, 0, NULL);
		if (area - cv > 13107) q = (int)((((int64_t)cv * q) / area * cv) / area);
		cov = (cv * 100) >> 16;
		if (q >= 1) q += 7;
		if (cov < 50) q = q * cov * cov / 2500;
		q = clampi(q, 0, 100);
		cov = clampi(cov, 0, 100);
	}

	/* П10 */
	int rc = code7;
	/* П10.2 is skipped after any П7 "suspicious" verdict (P.md v3 П10.2), the repeat of П3 included. */
	if (q < 35 && !susp && LC) {
		uint32_t Ssum = 0;
		for (int b = 0; b < 200; b++) Ssum += Hr[b];
		int p30 = 199;
		uint32_t C = 0;
		for (int b = 0; b < 200; b++) {
			C += Hr[b];
			if (100 * C > 30 * Ssum) { p30 = b; break; }
		}
		int top = 0;
		uint32_t tail = 0;
		for (int b = 199; b >= 0; b--) {
			tail += Hr[b];
			if (tail > Ssum / 10) { top = b; break; }
		}
		const int T = 9; /* fewer than 100 frames of white reference */
		if (p30 < T || (3 * p30 < top && p30 < 40) || ((uint32_t)(N / 4) < Hr[199] && p30 < 60)) {
			rc = 30001;
			put_label(OUT, 1, 0, NULL);
		}
	}
	if (code8 == 50001) rc = 50001;
	if (cov < 6) q = 0;

	/* П11 (compare with the previous output, roll the white reference back) has nothing to compare with. */

	*quality = q;
	*coverage = cov;
	return rc;
}
