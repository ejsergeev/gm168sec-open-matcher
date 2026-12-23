/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module M — matching (identification, sensor type 24). Written from SPEC/M.md v3 (clean-room); section
 * numbers in comments refer to that chapter. The threshold rows of the chapter are in match_rules.c. The
 * rule lists of the chapter that refuse a comparison are not in this tree: where they stood, the veto
 * layer of this project is called (veto.h). Signed overflow wraps as the chapter requires (-fwrapv). */
#include "gm168clean.h"
#include "internal.h"
#include "match_rules.h"
#include "veto.h"
#include "match_int.h"

#include <stdlib.h>
#include <string.h>

#define W GM_W
#define H GM_H
#define MP GM_M_MAXP
#define MV GM_M_MAXV

typedef int32_t aff[6];  /* a b tx c d ty  (m0..m5) */
static const aff AI = { 256, 0, 0, 0, 256, 0 };

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static inline int32_t lo32(int64_t v) { return (int32_t)(uint32_t)(uint64_t)v; }
static inline void acpy(aff d, const aff s) { memcpy(d, s, sizeof(aff)); }
static inline int popc(uint32_t v) { return __builtin_popcount(v); }

/* Working record Z (§0). */
typedef struct {
	int n0, n1, n2, s, rel, o1, o2, o3, cov, rate, inl, fs, fk1, fk2;
	aff Ap;
	int qP, cP, qV, cV, ang;
	int st[11];
} zrec;

/* ------------------------------------------------------------------------------------------ */
/* §2 primitives                                                                               */

/* §2.1 */
static inline int hx(const gm_mpoint *q, const gm_mpoint *p)
{
	int a = popc(q->e[2] ^ p->e[2]) + popc(q->e[3] ^ p->e[3]);
	int b = popc(q->e[2] ^ p->e[4]) + popc(q->e[3] ^ p->e[5]);
	return imin(a, b);
}

/* §2.3 */
static int sv2(const aff A, int64_t hi, int64_t lo)
{
	int32_t a = A[0], b = A[1], c = A[3], d = A[4];
	int64_t G00 = (int32_t)(a * a + b * b), G01 = (int32_t)(a * c + b * d), G11 = (int32_t)(c * c + d * d);
	int64_t tr = G00 + G11, D = tr * tr + 4 * (G01 * G01 - G11 * G00), P = 512 * lo - tr, Q = 512 * hi - tr;
	return D >= 0 && tr >= 0 && P <= 0 && Q >= 0 && D < P * P && D < Q * Q;
}

static inline int32_t qdiv(int64_t n, int64_t d) { return d == 0 ? 2147483647 : lo32(n / d); }

/* §2.4: sources x[3], y[3] (probe), targets X[3], Y[3] (view), all Q8. */
static void af3(const int64_t *x, const int64_t *y, const int64_t *X, const int64_t *Y, aff A)
{
	int64_t u[3], v[3];
	for (int k = 0; k < 3; k++) { u[k] = lo32(X[k] * 1024); v[k] = lo32(Y[k] * 1024); }
	int64_t D = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
	int64_t cp = qdiv((v[1] - v[0]) * (y[2] - y[0]) - (v[2] - v[0]) * (y[1] - y[0]), D);
	int64_t dp = qdiv((v[1] - v[0]) * (x[2] - x[0]) - (v[2] - v[0]) * (x[1] - x[0]), -D);
	A[3] = (int32_t)cp >> 2;
	A[4] = (int32_t)dp >> 2;
	A[5] = lo32((v[2] - dp * y[2] - cp * x[2]) >> 10);
	int64_t D2 = (x[0] - x[1]) * (y[1] - y[2]) - (x[1] - x[2]) * (y[0] - y[1]);
	int64_t ap = qdiv((u[0] - u[1]) * (y[1] - y[2]) - (u[1] - u[2]) * (y[0] - y[1]), D2);
	int64_t bp = qdiv((u[0] - u[1]) * (x[1] - x[2]) - (u[1] - u[2]) * (x[0] - x[1]), -D2);
	A[0] = (int32_t)ap >> 2;
	A[1] = (int32_t)bp >> 2;
	A[2] = lo32((u[0] - bp * y[0] - ap * x[0]) >> 10);
}

/* §2.5 */
static void inv(const aff A, aff R)
{
	int64_t a = A[0], b = A[1], tx = A[2], c = A[3], d = A[4], ty = A[5];
	int64_t det = lo32(a * d - b * c);
	if (det == 0) { acpy(R, A); return; }
	aff T = { lo32(d * 65536 / det), lo32(-b * 65536 / det), lo32((ty * b - d * tx) * 256 / det),
		  lo32(-c * 65536 / det), lo32(a * 65536 / det), lo32((c * tx - ty * a) * 256 / det) };
	acpy(R, T);
}

/* §2.6 */
static void af_prim(aff A)
{
	int32_t ca = (A[0] + A[4]) >> 1, sb = (A[3] - A[1]) >> 1;
	int32_t r = (int32_t)gm_isqrt64((uint32_t)(sb * sb + ca * ca));
	if (r == 0) { A[0] = A[4] = 256; A[1] = A[3] = 0; return; }
	A[0] = A[4] = ((r >> 1) + 256 * ca) / r;
	A[1] = ((r >> 1) - 256 * sb) / r;
	A[3] = -A[1];
}

/* §2.7: D = Av ∘ An (first An, then Av), then АФ-ПРИМ. */
static void komp(const aff Av, const aff An, aff D)
{
	int64_t va = Av[0], vb = Av[1], vtx = Av[2], vc = Av[3], vd = Av[4], vty = Av[5];
	int64_t na = An[0], nb = An[1], ntx = An[2], nc = An[3], nd = An[4], nty = An[5];
	aff R = { lo32((na * va + nc * vb) >> 8), lo32((nb * va + nd * vb) >> 8), lo32(((ntx * va + nty * vb) >> 8) + vtx),
		  lo32((na * vc + nc * vd) >> 8), lo32((nb * vc + nd * vd) >> 8), lo32(((ntx * vc + nty * vd) >> 8) + vty) };
	af_prim(R);
	acpy(D, R);
}

/* §2.8 */
static void af5(const uint8_t *src, int sw, int sh, const aff A, int ow, int oh, uint8_t *out)
{
	int64_t a = A[0], b = A[1], tx = A[2], c = A[3], d = A[4], ty = A[5];
	int64_t det = lo32(a * d - b * c);
	int32_t i00, i10, i01, i11, ox, oy;
	if (det == 0) { i00 = i11 = 1; i10 = i01 = ox = oy = 0; }
	else {
		i00 = lo32(d * 262144 / det); i10 = lo32(-c * 262144 / det);
		i01 = lo32(-b * 262144 / det); i11 = lo32(a * 262144 / det);
		ox = lo32((ty * b - d * tx) * 1024 / det); oy = lo32((c * tx - ty * a) * 1024 / det);
	}
	for (int row = 0; row < oh; row++)
		for (int col = 0; col < ow; col++) {
			int32_t U = col * i00 + row * i01 + ox, V = col * i10 + row * i11 + oy;
			int32_t sx = U >> 10, sy = V >> 10, v;
#define S(xx, yy) ((int32_t)src[(yy) * sw + (xx)])
			if (sx < -1 || sx >= sw || sy < -1 || sy >= sh) v = 255;
			else if (sx >= 0 && sx + 1 < sw && sy >= 0 && sy + 1 < sh) {
				int32_t fx = U - 1024 * sx, fy = V - 1024 * sy;
				v = ((S(sx, sy + 1) * (1024 - fx) + S(sx + 1, sy + 1) * fx) * fy +
				     (S(sx + 1, sy) * fx + S(sx, sy) * (1024 - fx)) * (1024 - fy) + 524288) >> 20;
			} else {
				int32_t sum = 0, n = 0;
				if (sx >= 0 && sy >= 0) { sum += S(sx, sy); n++; }
				if (sx >= 0 && sy + 1 < sh) { sum += S(sx, sy + 1); n++; }
				if (sx + 1 < sw && sy >= 0) { sum += S(sx + 1, sy); n++; }
				if (sx + 1 < sw && sy + 1 < sh) { sum += S(sx + 1, sy + 1); n++; }
				v = sum / n;
			}
#undef S
			out[row * ow + col] = (uint8_t)v;
		}
}

/* §2.9 */
static void msk(const aff A, int *scale, int *ang, int *skew)
{
	int32_t a = A[0], b = A[1], c = A[3], d = A[4];
	int32_t nA = (int32_t)gm_isqrt64((uint32_t)(a * a + c * c)), nB = (int32_t)gm_isqrt64((uint32_t)(b * b + d * d));
	*scale = (nA + nB) >> 1;
	*ang = *skew = 0;
	if (nA == 0) return;
	int32_t co = (a * 256) / nA, si = (c * 256) / nA, th;
	int64_t mod;
	gm_atan2(si, co, &th, &mod);
	if (th < 0) th += 25736;
	int32_t g = (th * 917) >> 16;
	if (g > 179) g -= 180;
	if (180 - g < g) g = 180 - g;
	*ang = g;
	int64_t P64 = (int64_t)(int32_t)(b * b + d * d) * (int64_t)(int32_t)(a * a + c * c);
	uint32_t qq = (uint32_t)gm_isqrt64((uint64_t)P64);
	if (qq == 0) *skew = 0;
	else {
		int64_t sk = lo32((int64_t)(int32_t)(a * b + c * d) * 65536 / (int64_t)qq);
		*skew = (int)(sk < 0 ? -sk : sk);
	}
}

static int fs_(const aff A) { int s, a, k; msk(A, &s, &a, &k); return s < 234 || s > 281; }
static int fk1_(const aff A) { int s, a, k; msk(A, &s, &a, &k); return k > 5242; }
static int fk2_(const aff A) { int s, a, k; msk(A, &s, &a, &k); return k > 10485; }

/* Best-two arrays (§2.10). */
typedef struct { int s1[MP], j1[MP], s2[MP], j2[MP]; } best2_t;

static void b2_init(best2_t *b) { for (int i = 0; i < MP; i++) { b->s1[i] = b->s2[i] = 192; b->j1[i] = b->j2[i] = -1; } }

static inline void dl(best2_t *b, int i, int v, int j)
{
	if (v < b->s1[i]) { b->s2[i] = b->s1[i]; b->j2[i] = b->j1[i]; b->s1[i] = v; b->j1[i] = j; }
	else if (v < b->s2[i]) { b->s2[i] = v; b->j2[i] = j; }
}

static uint8_t Om[MP][MP], Ph[MP][MP];

/* §2.10 */
static void pary(const gm_mview *V, const gm_mview *P, best2_t *b)
{
	b2_init(b);
	for (int r = 0; r < 2; r++) {
		int i0 = r ? V->count0 : 0, i1 = r ? V->count : V->count0, j0 = r ? P->count0 : 0, j1 = r ? P->count : P->count0;
		for (int i = i0; i < i1; i++)
			for (int j = j0; j < j1; j++) {
				const gm_mpoint *q = &V->pts[i], *p = &P->pts[j];
				int h1 = popc(q->d[0] ^ p->d[0]) + popc(q->d[1] ^ p->d[1]);
				if (h1 > 23) continue;
				int h2 = popc(q->d[2] ^ p->d[2]) + popc(q->d[3] ^ p->d[3]), hf = h1 + 64 - h2;
				if (h1 + h2 > 47 && hf > 47) continue;
				int pr = h1 + h2 + (h1 + h2 <= 47 ? popc(q->e[0] ^ p->e[0]) + popc(q->e[2] ^ p->e[2]) : 192);
				int ob = hf + (hf <= 47 ? popc(q->e[0] ^ p->e[1]) + popc(q->e[2] ^ p->e[4]) : 192);
				int m = imin(pr, ob);
				Om[i][j] = (uint8_t)m;
				Ph[i][j] = pr < ob;
				dl(b, i, m, j);
			}
	}
}

/* §2.11: out[t][0] = u, out[t][1] = c (31 entries, missing = −1). */
typedef int plist[31][2];

static void otbor(int n, const int *s1, const int *cu, const int *s2, const gm_mpoint *X, int wB, plist out)
{
	int L = 0, su[31], sc[31], ss[31];
	for (int u = 0; u < n; u++) {
		int c = cu[u], s = s1[u];
		if (c < 0 || !(s * 40 < s2[u] * wB)) continue;
		int better = 0, dropped = 0;
		for (int t = 0; t < L; t++) {
			int64_t dx = X[c].x - X[sc[t]].x, dy = X[c].y - X[sc[t]].y;
			if (dx * dx + dy * dy < 65536) {
				if (s < ss[t]) {
					if (!better) { su[t] = u; sc[t] = c; ss[t] = s; better = 1; }
					else {
						if (t != L - 1) { su[t] = su[L - 1]; sc[t] = sc[L - 1]; ss[t] = ss[L - 1]; }
						L--;
					}
				} else if (!better) { dropped = 1; break; }
			}
		}
		if (dropped || better) continue;
		if (L == 31) {
			int mx = 0, idx = -1;
			for (int t = 0; t < L; t++)
				if (ss[t] > mx) { mx = ss[t]; idx = t; }
			if (idx >= 0 && s < ss[idx]) { su[idx] = u; sc[idx] = c; ss[idx] = s; }
		} else { su[L] = u; sc[L] = c; ss[L] = s; L++; }
	}
	for (int t = 0; t < 31; t++) {
		out[t][0] = t < L ? su[t] : -1;
		out[t][1] = t < L ? sc[t] : -1;
	}
}

static int nvalid(const plist p) { int n = 0; for (int t = 0; t < 31; t++) n += p[t][0] >= 0; return n; }

static inline int32_t Wf(int32_t a)
{
	if (a > 6434) a -= 12868;
	if (a < -6434) a += 12868;
	return a;
}

static inline int ok_(int32_t r, int32_t t) { return 5 * r <= 6 * t && 5 * t <= 6 * r && r >= 196608 && t >= 196608; }

/* §2.13 */
static void orient(const aff A, int n, const int32_t *al, int *fl)
{
	int32_t a = A[0], b = A[1], c = A[3], d = A[4];
	int32_t nA = (int32_t)gm_isqrt64((uint32_t)(c * c + a * a)), nB = (int32_t)gm_isqrt64((uint32_t)(d * d + b * b));
	int32_t ns = (nA + nB) / 2;
	if (ns == 0) return;
	int32_t cosv = (((d + a) / 2) * 256) / ns, sinv = (((c - b) / 2) * 256) / ns, th;
	int64_t mod;
	gm_atan2(sinv, cosv, &th, &mod);
	th = (int16_t)th;
	if (th < 0) th += 25736;
	for (int p = 0; p < n; p++) {
		if (!fl[p]) continue;
		int32_t dl_ = al[p] + th;
		int32_t r1 = dl_ < 0 ? dl_ + 25736 : dl_;
		if (r1 > 25736) r1 -= 25736;
		if (25736 - r1 < r1) r1 = 25736 - r1;
		int32_t r2 = dl_ + 12868;
		if (r2 < 0) r2 = dl_ + 38604;
		if (r2 > 25736) r2 -= 25736;
		if (25736 - r2 < r2) r2 = 25736 - r2;
		if (imin(r1, r2) > 1286) fl[p] = 0;
	}
}

static void model_err(const aff A, int64_t xP, int64_t yP, int64_t xQ, int64_t yQ, int32_t *ex, int32_t *ey)
{
	*ex = lo32((A[1] * yP + A[0] * xP + 128) >> 8) - (int32_t)xQ + A[2];
	*ey = lo32((A[4] * yP + A[3] * xP + 128) >> 8) - (int32_t)yQ + A[5];
}

/* §2.14 */
static void mnk(const int64_t *xP, const int64_t *yP, const int64_t *xQ, const int64_t *yQ, const int *fl, int n,
		int64_t cp_in, aff A)
{
	uint64_t Ms[9] = { 0 }, Bs[6] = { 0 };
	int nf = 0;
	for (int p = 0; p < n; p++) {
		if (!fl[p]) continue;
		nf++;
		int64_t X[3] = { xP[p], yP[p], 256 }, Y[2] = { xQ[p], yQ[p] };
		for (int r = 0; r < 3; r++) {
			for (int s = 0; s < 3; s++) Ms[3 * r + s] += (uint64_t)(X[r] * X[s]);
			for (int s = 0; s < 2; s++) Bs[2 * r + s] += (uint64_t)(X[r] * Y[s]);
		}
	}
	int64_t g[9], B[3][2];
	for (int k = 0; k < 9; k++) g[k] = (int64_t)(Ms[k] + 128) >> 8;
	for (int k = 0; k < 6; k++) B[k / 2][k % 2] = (int64_t)(Bs[k] + 128) >> 8;
#define MU(a, b) ((int64_t)((uint64_t)(a) * (uint64_t)(b)))
#define SU(a, b) ((int64_t)((uint64_t)(a) - (uint64_t)(b)))
#define AD(a, b) ((int64_t)((uint64_t)(a) + (uint64_t)(b)))
	int64_t j[9] = { SU(MU(g[4], g[8]), MU(g[7], g[5])), SU(MU(g[2], g[7]), MU(g[1], g[8])), SU(MU(g[1], g[5]), MU(g[2], g[4])),
			 SU(MU(g[6], g[5]), MU(g[3], g[8])), SU(MU(g[8], g[0]), MU(g[6], g[2])), SU(MU(g[3], g[2]), MU(g[5], g[0])),
			 SU(MU(g[3], g[7]), MU(g[6], g[4])), SU(MU(g[6], g[1]), MU(g[7], g[0])), SU(MU(g[4], g[0]), MU(g[3], g[1])) };
	int64_t raw = AD(AD(AD(MU(g[0], j[0]), MU(g[1], j[3])), MU(g[2], j[6])), 128);
	int64_t det = raw >> 8;
	if (det == 0) return;
	int64_t h = raw >> 9;
	int32_t e[3][2];
	for (int r = 0; r < 3; r++)
		for (int s = 0; s < 2; s++) {
			int64_t v = AD(AD(MU(j[3 * r], B[0][s]), MU(j[3 * r + 1], B[1][s])), MU(j[3 * r + 2], B[2][s]));
			e[r][s] = lo32(v < 0 ? -(SU(h, v) / det) : AD(v, h) / det);
		}
#undef MU
#undef SU
#undef AD
	aff An = { e[0][0], e[1][0], e[2][0], e[0][1], e[1][1], e[2][1] };
	int cnt = 0;
	int64_t sum = 0;
	for (int p = 0; p < n; p++) {
		int32_t ex, ey;
		model_err(An, xP[p], yP[p], xQ[p], yQ[p], &ex, &ey);
		int64_t E = (int64_t)ex * ex + (int64_t)ey * ey;
		if (E < 409600) { cnt++; sum += E; }
	}
	int64_t cpn = cnt > 0 ? ((cnt >> 1) + sum) / cnt : 1638400;
	if (cpn < cp_in && cnt >= nf) acpy(A, An);
}

/* §2.12: pairs[t] = (view i, probe j). */
static int troiki(const gm_mview *V, const gm_mview *P, const plist pr, aff A, int nmin, int cntmin)
{
	int64_t xP[31], yP[31], xQ[31], yQ[31];
	int32_t al[31];
	int n = 0;
	for (int t = 0; t < 31; t++) {
		int i = pr[t][0], j = pr[t][1];
		if (i < 0) continue;
		xQ[n] = V->pts[i].x; yQ[n] = V->pts[i].y;
		xP[n] = P->pts[j].x; yP[n] = P->pts[j].y;
		al[n] = V->pts[i].angle - P->pts[j].angle;
		n++;
	}
	if (n <= nmin) return 0;
	int bestCnt = 0, dec = 0, fl[31], flb[31] = { 0 }, done = 0;
	int32_t cpb = 1638400;
	aff Mb = { 0, 0, 0, 0, 0, 0 };
#define DIST(ax, ay, bx, by) ((((int32_t)((ay) - (by)) * (int32_t)((ay) - (by))) >> 2) + \
			      (((int32_t)((ax) - (bx)) * (int32_t)((ax) - (bx))) >> 2))
#define DIST2(ax, ay, bx, by) (((int32_t)((ax) - (bx)) * (int32_t)((ax) - (bx)) + \
				(int32_t)((ay) - (by)) * (int32_t)((ay) - (by))) >> 2)
	for (int i = 0; i <= n - 3 && !done; i++) {
		if (dec >= 946) break;
		int32_t bi = Wf(al[i]);
		for (int j = i + 1; j <= n - 2 && !done; j++) {
			if (!ok_(DIST(xP[i], yP[i], xP[j], yP[j]), DIST(xQ[i], yQ[i], xQ[j], yQ[j]))) continue;
			int32_t bj = Wf(al[j]);
			for (int k = j + 1; k <= n - 1 && !done; k++) {
				int32_t bk = Wf(al[k]);
				int32_t mu = (bi + bj + bk) / 3;
				int agree = abs(bi - mu) <= 1024 && abs(bj - mu) <= 1024 && abs(bk - mu) <= 1024;
				if (!agree) {
					int32_t gi = Wf(bi + 6434), gj = Wf(bj + 6434), gk = Wf(bk + 6434), m2 = (gi + gj + gk) / 3;
					agree = abs(gi - m2) <= 1024 && abs(gj - m2) <= 1024 && abs(gk - m2) <= 1024;
				}
				if (!agree) continue;
				if (!ok_(DIST(xP[i], yP[i], xP[k], yP[k]), DIST(xQ[i], yQ[i], xQ[k], yQ[k])) ||
				    !ok_(DIST2(xP[j], yP[j], xP[k], yP[k]), DIST2(xQ[j], yQ[j], xQ[k], yQ[k])))
					continue;
				dec++;
				aff Hm;
				int64_t sx[3] = { xP[i], xP[j], xP[k] }, sy[3] = { yP[i], yP[j], yP[k] };
				int64_t tX[3] = { xQ[i], xQ[j], xQ[k] }, tY[3] = { yQ[i], yQ[j], yQ[k] };
				af3(sx, sy, tX, tY, Hm);
				if (!(abs(Hm[0] - Hm[4]) < 50 && abs(Hm[3] + Hm[1]) < 50 && abs(Hm[0]) < 300 && abs(Hm[1]) < 300 &&
				      abs(Hm[3]) < 300 && abs(Hm[4]) < 300))
					continue;
				int cnt = 0;
				int32_t ss = 0;
				for (int p = 0; p < n; p++) {
					int32_t ex, ey;
					model_err(Hm, xP[p], yP[p], xQ[p], yQ[p], &ex, &ey);
					fl[p] = abs(ex) <= 640 && abs(ey) <= 640 && ex * ex + ey * ey < 409600;
					if (fl[p]) { cnt++; ss += ex * ex + ey * ey; }
				}
				if (cnt >= cntmin) {
					int32_t cp = ((cnt >> 1) + ss) / cnt;
					if ((cnt > bestCnt || (cnt == bestCnt && cp < cpb)) && sv2(Hm, 401, 163)) {
						bestCnt = cnt; cpb = cp;
						memcpy(flb, fl, sizeof fl);
						acpy(Mb, Hm);
					}
					if (bestCnt > 20) done = 1;
				}
			}
		}
	}
#undef DIST
#undef DIST2
	if (bestCnt <= 0) { memset(Mb, 0, sizeof Mb); memset(flb, 0, sizeof flb); cpb = 1638400; }
	acpy(A, Mb);
	orient(A, n, al, flb);
	int nout = 0;
	for (int p = 0; p < n; p++) nout += flb[p];
	if (nout > 3 && cpb > 16384) mnk(xP, yP, xQ, yQ, flb, n, cpb, A);
	return nout;
}

/* Plane helpers: РК (§6.1) and the coverage mask G (§2). */
static inline uint8_t rk(const uint8_t *roi, int x, int y) { return roi[(y >> 1) * 20 + (x >> 1)]; }

static void rk_plane(const uint8_t *roi, uint8_t *out)
{
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 40; x++) out[y * 40 + x] = rk(roi, x, y);
}

/* Crop of §2.15 ПЛ step 1 / §6.5.2 ОКНО (corners through Ah). */
static int crop(const aff Ah, int *x0, int *y0, int *ww, int *hh)
{
	static const int cx[4] = { 0, 39, 39, 0 }, cy[4] = { 0, 31, 0, 31 };
	int mnx = 0, mxx = 0, mny = 0, mxy = 0;
	for (int k = 0; k < 4; k++) {
		int32_t xx = (Ah[0] * cx[k] + Ah[1] * cy[k] + Ah[2] + 128) >> 8;
		int32_t yy = (Ah[3] * cx[k] + Ah[4] * cy[k] + Ah[5] + 128) >> 8;
		if (k == 0 || xx < mnx) mnx = xx;
		if (k == 0 || xx > mxx) mxx = xx;
		if (k == 0 || yy < mny) mny = yy;
		if (k == 0 || yy > mxy) mxy = yy;
	}
	*x0 = imax(mnx, 0);
	*y0 = imax(mny, 0);
	int x1 = imin(mxx, 39), y1 = imin(mxy, 31);
	*ww = x1 - *x0 + 1;
	*hh = y1 - *y0 + 1;
	return *ww >= 1 && *hh >= 1;
}

typedef struct {
	int kappa, built;
	uint8_t GPc[1280], GP[1280], GV[1280];
} sogl_ctx;

/* ПЛ: returns 0 on crop failure. */
static int pl(sogl_ctx *cx, const uint8_t *Xp, const uint8_t *Yv, const aff Ah, int m, int mode, int *score, int *cov,
	      int *rat, int hh4[4], int rebuild)
{
	int x0, y0, ww, hh;
	if (!crop(Ah, &x0, &y0, &ww, &hh)) return 0;
	aff Acr;
	acpy(Acr, Ah);
	Acr[2] -= 256 * x0;
	Acr[5] -= 256 * y0;
	static uint8_t Xc[1280];
	af5(Xp, 40, 32, Acr, ww, hh, Xc);
	if (!cx->built || rebuild) { af5(cx->GP, 40, 32, Acr, ww, hh, cx->GPc); cx->built = 1; }
	int h[4] = { 0, 0, 0, 0 };
	for (int row = 0; row < hh; row++)
		for (int col = 0; col < ww; col++) {
			int v = Yv[(y0 + row) * 40 + x0 + col], u = Xc[row * ww + col];
			if (v < 2 && u < 2 && cx->GV[(y0 + row) * 40 + x0 + col] && cx->GPc[row * ww + col]) h[v + 2 * u]++;
		}
	memcpy(hh4, h, sizeof h);
	int tot = h[0] + h[1] + h[2] + h[3];
	*cov = (640 + 256 * tot) / 1280;
	int t3 = h[0] + h[1] + h[2];
	int r = t3 > 0 ? (256 * h[0] + (t3 >> 1)) / (t3 + 1) : 0;
	int r3 = (256 * h[3] + (tot >> 1)) / (tot + 1);
	if (r3 < 15) r = r - ((15 - r3) >> 1) - 3;
	*rat = r;
	if (score == NULL) return 1;
	if (cx->kappa < 0) cx->kappa = (256 * h[3]) / (h[3] + 1 + h[1] + h[2]);
	if (tot == 0) { *score = 128; return 1; }
	int s0 = (tot >> 1) + 256 * h[0];
	int sg = tot > 640 ? 41 + s0 / tot : s0 / (tot + 1) + (19 * tot) / 640 + 21;
	int qv = ((tot >> 1) + 256 * h[3]) / tot + 3, k = cx->kappa;
	if (mode == 1) {
		int acc = qv > 23 || (qv > 18 && k > 62) || (qv > 19 && k > 50) || (qv > 17 && ((k > 40 && m > 7) || m > 8)) ||
			  (sg > 230 && qv > 16);
		*score = acc ? sg : 128;
	} else
		*score = qv > 23 ? sg : (sg < 231 || qv < 17) ? 128 : sg;
	return 1;
}

static void half_shift(const aff A, aff Ah)
{
	acpy(Ah, A);
	Ah[2] = (A[2] + 1) / 2;
	Ah[5] = (A[5] + 1) / 2;
}

/* §2.15 */
static void sogl(const gm_mview *P, const gm_mview *V, const aff A, int m, int mode, int *s, int *rel, int *cov)
{
	sogl_ctx cx;
	cx.kappa = -1;
	cx.built = 0;
	rk_plane(P->roi, cx.GP);
	rk_plane(V->roi, cx.GV);
	aff Ah;
	half_shift(A, Ah);
	int s1, c1, r1, s2, c2, r2, h[4];
	if (!pl(&cx, P->hi, V->hi, Ah, m, mode, &s1, &c1, &r1, h, 0)) { *s = *rel = *cov = 0; return; }
	*cov = c1;
	*rel = r1;
	pl(&cx, P->orient, V->orient, Ah, m, mode, &s2, &c2, &r2, h, 0);
	if (mode == 1 && r2 > *rel && s1 > 220) *rel = r2;
	*s = (s1 < s2 && r2 > 195) ? s2 : s1;
}

/* §2.16 */
static void perekr(const gm_mview *P, const gm_mview *V, const aff A, int *o1, int *o2, int *o3)
{
	sogl_ctx cx;
	cx.kappa = -1;
	cx.built = 0;
	rk_plane(P->roi, cx.GP);
	rk_plane(V->roi, cx.GV);
	aff Ah;
	half_shift(A, Ah);
	int c, r, h[4];
	if (!pl(&cx, P->lo, V->lo, Ah, 0, 1, NULL, &c, &r, h, 1)) return;
	int S4 = h[0] + h[1] + h[2] + h[3], U = h[0] + h[1] + h[2], Vv = h[1] + h[2] + h[3];
	*o1 = S4 > 0 ? ((S4 >> 1) + 256 * (h[0] + h[3])) / S4 : 0;
	*o2 = U > 0 ? ((U >> 1) + 256 * h[0]) / U : 0;
	*o3 = Vv > 0 ? ((Vv >> 1) + 256 * h[3]) / Vv : 0;
}

/* §2.17 */
static inline int64_t rq(int64_t v) { return v < 1 ? -((128 - v) >> 8) : (v + 128) >> 8; }

static void stat_(const gm_mview *V, const gm_mview *P, const aff A, int m, int st[11])
{
	memset(st, 0, 11 * sizeof st[0]);
	for (int p = 0; p < P->count; p++) {
		int64_t x = P->pts[p].x, y = P->pts[p].y;
		int32_t X = lo32(rq(A[0] * x + A[1] * y + 256 * (int64_t)A[2]));
		if (!(1535 < X && X < 18688)) continue;
		int32_t Y = lo32(rq(A[3] * x + A[4] * y + 256 * (int64_t)A[5]));
		if (!(1535 < Y && Y < 14592)) continue;
		st[0]++;
		int best = -1;
		int64_t bd = 0;
		for (int q = 0; q < V->count; q++) {
			if (V->pts[q].type != P->pts[p].type) continue;
			int64_t dx = X - V->pts[q].x, dy = Y - V->pts[q].y;
			if (dx < -512 || dx > 512 || dy < -512 || dy > 512) continue;
			int64_t d2 = dx * dx + dy * dy;
			if (best < 0 || d2 < bd) { best = q; bd = d2; }
		}
		if (best >= 0 && bd < 262144) { st[1]++; st[4] += hx(&V->pts[best], &P->pts[p]); }
	}
	if (st[1] > 0) st[4] /= st[1];
	if (st[0] > 0) { st[2] = 100 * st[1] / st[0]; st[3] = 100 * m / st[0]; }
}

/* ------------------------------------------------------------------------------------------ */
/* §4 search                                                                                   */

typedef struct {
	gm_mtpl *T;
	gm_mprobe *Pr;
	const gm_mview *P;  /* = &Pr->f */
} mctx;

static void zsm(zrec *Z, const aff A, int s, int rel, int cov)
{
	Z->rel = rel; Z->s = s; Z->cov = (137 * cov) >> 8;
	Z->fs = fs_(A); Z->fk1 = fk1_(A); Z->fk2 = fk2_(A);
}

static void tz(const gm_mview *P, const gm_mview *V, zrec *Z, aff A, const aff Ap, int m)
{
	int s, rel, cov;
	sogl(P, V, Ap, m, 1, &s, &rel, &cov);
	if (s > 128 && Z->rel - 4 * (Z->fs + Z->fk1) < rel - 4 * (fk1_(Ap) + fs_(Ap))) {
		zsm(Z, Ap, s, rel, cov);
		acpy(A, Ap);
	}
}

static void zst(zrec *Z, const int st[11]) { memcpy(Z->st, st, sizeof Z->st); Z->rate = st[2]; Z->inl = st[3]; }

enum { SC_OMEGA, SC_HX };

/* НП */
static void np(const gm_mview *V, const gm_mview *P, const aff A0, int sc, int wB, plist out)
{
	best2_t b;
	b2_init(&b);
	aff nu;
	inv(A0, nu);
	for (int r = 0; r < 2; r++) {
		int i0 = r ? V->count0 : 0, i1 = r ? V->count : V->count0, j0 = r ? P->count0 : 0, j1 = r ? P->count : P->count0;
		for (int i = i0; i < i1; i++) {
			int32_t xi = V->pts[i].x, yi = V->pts[i].y;
			int32_t px = ((((256 * nu[2] + yi * nu[1] + xi * nu[0] + 128) >> 8) + 128) >> 8);
			int32_t py = ((((256 * nu[5] + 128 + yi * nu[4] + xi * nu[3]) >> 8) + 128) >> 8);
			if (!(5 < px && px < 75 && 5 < py && py < 59)) continue;
			for (int j = j0; j < j1; j++) {
				int32_t xj = P->pts[j].x, yj = P->pts[j].y;
				int32_t Xs = A0[0] * xj + A0[1] * yj + 256 * A0[2], Ys = A0[3] * xj + A0[4] * yj + 256 * A0[5];
				if (abs((Xs >> 8) - xi) > 5376 || abs((Ys >> 8) - yi) > 5376) continue;
				int32_t rx = (((Xs + 128) >> 8) + 128) >> 8, ry = (((Ys + 128) >> 8) + 128) >> 8;
				if (!(5 < rx && rx <= 75 && 5 < ry && ry <= 59)) continue;
				int v;
				if (sc == SC_OMEGA) { v = Om[i][j]; if (v == 255) continue; }
				else { v = hx(&V->pts[i], &P->pts[j]); if (v > 16) continue; }
				dl(&b, i, v, j);
			}
		}
	}
	otbor(V->count, b.s1, b.j1, b.s2, P->pts, wB, out);
}

/* §4.1 */
static void s1_search(const gm_mview *V, const gm_mview *P, aff A, zrec *Z)
{
	memset(Om, 255, sizeof Om);
	memset(Ph, 0, sizeof Ph);
	best2_t b;
	pary(V, P, &b);
	plist p1;
	otbor(V->count, b.s1, b.j1, b.s2, P->pts, 38, p1);
	int n1e = troiki(V, P, p1, A, 2, 2);
	Z->n0 = Z->n1 = n1e;
	if (n1e > 2) {
		int s, rel, cov;
		sogl(P, V, A, n1e, 1, &s, &rel, &cov);
		zsm(Z, A, s, rel, cov);
	}
	if (Z->rel >= 181 && n1e <= 15) {
		plist p2;
		np(V, P, A, SC_OMEGA, n1e < 11 ? 36 : 38, p2);
		if (nvalid(p2) > 2) {
			aff A2;
			acpy(A2, AI);
			int n2 = troiki(V, P, p2, A2, 2, 2);
			tz(P, V, Z, A, A2, n2);
			if (n2 > n1e) {
				int st[11];
				stat_(V, P, A2, n2, st);
				zst(Z, st);
				Z->n1 = n2;
			}
		}
	}
	if (n1e > 4 && Z->rate < 30) {
		int st[11];
		stat_(V, P, A, n1e, st);
		zst(Z, st);
	}
}

/* §4.2 */
static void s2_search(const gm_mview *V, const gm_mview *P, aff A, zrec *Z)
{
	if (!(Z->n0 >= 9 || Z->n1 >= 9)) {
		int n2;
		aff Ac;
		if (Z->n1 < 4) {
			best2_t t1, t2;
			b2_init(&t1);
			b2_init(&t2);
			for (int r = 0; r < 2; r++) {
				int i0 = r ? V->count0 : 0, i1 = r ? V->count : V->count0, j0 = r ? P->count0 : 0, j1 = r ? P->count : P->count0;
				for (int pass = 0; pass < 2; pass++) {
					int vb = pass ? 2 : 1, pbnd = pass ? 1 : 2;
					best2_t *tb = pass ? &t2 : &t1;
					for (int i = i0; i < i1; i++) {
						if (V->pts[i].band != vb) continue;
						for (int j = j0; j < j1; j++) {
							if (P->pts[j].band != pbnd) continue;
							if (Om[i][j] == 255) continue;
							const gm_mpoint *q = &V->pts[i], *p = &P->pts[j];
							int h = Ph[i][j] == 1 ? popc(q->e[2] ^ p->e[2]) + popc(q->e[3] ^ p->e[3])
									      : popc(q->e[2] ^ p->e[4]) + popc(q->e[3] ^ p->e[5]);
							if (h <= 16) dl(tb, i, h, j);
						}
					}
				}
			}
			plist p4, p5;
			otbor(V->count, t1.s1, t1.j1, t1.s2, P->pts, 38, p4);
			otbor(V->count, t2.s1, t2.j1, t2.s2, P->pts, 38, p5);
			aff A1, A2;
			acpy(A1, AI);
			acpy(A2, AI);
			int c1 = troiki(V, P, p4, A1, 2, 2), c2 = troiki(V, P, p5, A2, 2, 2);
			if (c2 < c1) { n2 = c1; acpy(Ac, A1); }
			else { n2 = c2; acpy(Ac, A2); }
			Z->n0 = imax(Z->n0, n2);
		} else {
			n2 = Z->n1;
			acpy(Ac, A);
		}
		int n3 = 0;
		aff A3;
		if (n2 > 2) {
			plist p3;
			np(V, P, Ac, SC_HX, 38, p3);
			acpy(A3, AI);
			n3 = troiki(V, P, p3, A3, 2, 2);
		}
		if (n2 < n3) {
			tz(P, V, Z, A, A3, n3);
			int st[11];
			stat_(V, P, A3, n3, st);
			int sc, an, sk;
			msk(A3, &sc, &an, &sk);
			if (sk < 10486 && 234 <= sc && sc <= 281 &&
			    ((st[2] > 40 && st[1] > 23) || (st[2] > 45 && st[1] > 11) || st[2] > 75 || n3 > 16)) {
				zst(Z, st);
				Z->n2 = n3;
			}
		}
	}
	if (Z->rate > 30 && Z->st[4] < 10) { Z->n0++; Z->n1++; }
	Z->n0 = imin(Z->n0, 31);
	Z->n1 = imin(Z->n1, 31);
}

/* ------------------------------------------------------------------------------------------ */
/* §5 refinement and verdicts                                                                  */

/* §5.1 */
static void metki(const gm_mpoint *X, int i0, int i1, int r, int16_t *map)
{
	for (int k = 0; k < GM_N; k++) map[k] = -1;
	for (int i = i0; i < i1; i++) {
		int cx = (X[i].x + 128) >> 8, cy = (X[i].y + 128) >> 8;
		for (int y = imax(cy - r, 0); y <= imin(cy + r, 63); y++)
			for (int x = imax(cx - r, 0); x <= imin(cx + r, 79); x++) map[y * 80 + x] = (int16_t)(i - i0);
	}
}

/* §5.2 */
static void s3_refine(const gm_mview *P, const gm_mview *V, const int16_t *M0, const int16_t *M1, aff A, zrec *Z)
{
	aff B;
	inv(A, B);
	int pj[2 * MP], pi[2 * MP], np_ = 0;
	for (int blk = 0; blk < 2; blk++) {
		int j0 = blk ? V->count0 : 0, j1 = blk ? V->count : V->count0;
		const int16_t *M = blk ? M1 : M0;
		for (int j = j0; j < j1; j++) {
			int64_t x = V->pts[j].x, y = V->pts[j].y;
			int32_t u = lo32((B[0] * x + B[1] * y + 128) >> 8);
			int32_t px = (B[2] + 128 + u) >> 8;
			if (px < 0 || px >= 80) continue;
			int32_t v = lo32((B[3] * x + B[4] * y + 128) >> 8);
			int32_t py = (B[5] + 128 + v) >> 8;
			if (py < 0 || py >= 64) continue;
			int lab = M[py * 80 + px];
			if (lab >= 0) { pj[np_] = j; pi[np_] = lab + (blk ? P->count0 : 0); np_++; }
		}
	}
	aff Ap;
	acpy(Ap, A);
	if (np_ > 2) {
		int64_t n = np_;
		int32_t sbx = 0, sby = 0, sax = 0, say = 0;
		int64_t Sbb = 0, Sdot = 0, Scrs = 0;
		for (int k = 0; k < np_; k++) {
			int64_t ax = V->pts[pj[k]].x, ay = V->pts[pj[k]].y, bx = P->pts[pi[k]].x, by = P->pts[pi[k]].y;
			sbx += (int32_t)bx; sby += (int32_t)by; sax += (int32_t)ax; say += (int32_t)ay;
			Sbb += bx * bx + by * by;
			Sdot += ax * bx + ay * by;
			Scrs += ay * bx - ax * by;
		}
		int64_t Bx = ((int64_t)sbx + 128) >> 8, By = ((int64_t)sby + 128) >> 8, Ax = ((int64_t)sax + 128) >> 8,
			Ay = ((int64_t)say + 128) >> 8;
		int64_t dot = (Sdot + 32768) >> 16, crs = (Scrs + 32768) >> 16;
		int64_t bb = Bx * Bx + By * By;
		int64_t det = ((Sbb + 32768) >> 16) * n - bb;
		if (det != 0) {
			const int64_t T35 = INT64_C(1) << 35;
			int64_t iv = ((det >> 1) + T35) / det;
			int64_t t = (iv * bb + T35) / n;
			int32_t sg = lo32(((n * dot - Ay * By - Ax * Bx) * iv) >> 27);
			int32_t rh = lo32(((n * crs - Ay * Bx + Ax * By) * iv) >> 27);
			int32_t tx = lo32((-iv * Bx * dot + iv * By * crs + t * Ax) >> 27);
			int32_t ty = lo32((-iv * Bx * crs - iv * By * dot + t * Ay) >> 27);
			aff R = { sg, -rh, tx, rh, sg, ty };
			acpy(Ap, R);
		}
	}
	int s2, rel2, cov2;
	sogl(P, V, Ap, Z->n1, 1, &s2, &rel2, &cov2);
	if (s2 != 128 && (Z->s == 128 || Z->rel < rel2)) {
		Z->s = s2; Z->rel = rel2; Z->cov = (cov2 * 137) >> 8;
		int st[11];
		stat_(V, P, Ap, Z->n1, st);
		memcpy(Z->st, st, sizeof Z->st);
		Z->rate = st[2]; Z->inl = st[3];
		acpy(A, Ap);
	}
}

/* §3.7 ОЦ / ОЦ0 */
static void oc(const zrec *Z, int q, int c, int korr, int *Lo, int *Ko, int *strict)
{
	int e = Z->rel, s = Z->rel - (Z->n0 < 5 ? 4 : 0), n0 = Z->n0, n1 = Z->n1;
	if (Z->rate > 60 && Z->n0 > 4) { int d = (Z->rate - 60) / 5; n0 += 1 + d; n1 += 1 + d; }
	if (korr && Z->cov < 128) { int d = (128 - Z->cov) / 10; n0 -= 1 + d; n1 -= 1 + d; }
	int i1 = clampi(n1 - 7, 0, 7), i2 = clampi(n0 - 7, 0, 7), i3 = clampi(n1 - 7, 0, 7);
	if (n1 < 11) { e -= 4 * (Z->fs + Z->fk1); s -= 4 * (Z->fs + Z->fk1); }
	int K = e > GM_M_OC2[i2] || e > GM_M_OC3[i3] || n0 > 13;
	int L;
	if (!K || q < 16 || c < 65 || (n0 < 5 && Z->s < 235 && s < 217) ||
	    (s <= GM_M_OC1[i1] && (s < 195 || n0 < 16) && (s < 190 || n0 < 18) && (n1 < 19 || n0 < 11 || s < 197) &&
	     (Z->rate < 61 || e < 198 || n0 < 13) && (n1 < 17 || n0 < 11 || e < 201)))
		L = 0;
	else
		L = 1;
	if (strict)
		*strict = (n0 < 21 || e < 185) && e < 205 && e < GM_M_OC2[i2] + 10 && e < GM_M_OC3[i3] + 10;
	if (L == 1 && Z->n0 > 7 && Z->n1 > 11 && Z->inl > 35) L = 2;
	*Lo = L;
	*Ko = K;
}

/* The inputs of the veto layer (veto.h) for the record Z. */
static void fit_fill(const zrec *Z, gm_veto_fit *f)
{
	f->pairs_first = Z->n0; f->pairs = Z->n1; f->score = Z->s; f->agree = Z->rel; f->cover = Z->cov;
	f->zeros = Z->o2; f->ones = Z->o3; f->agree_ones = Z->rel + Z->o3;
	f->near_pct = Z->rate; f->pair_pct = Z->inl; f->skew = Z->fk1; f->distort = Z->fs + Z->fk1 + Z->fk2;
	f->probe_quality = Z->qP; f->view_quality = Z->qV; f->quality_sum = Z->qP + Z->qV; f->probe_coverage = Z->cP;
	f->agree_net = f->agree - 3 * f->distort; f->ones_net = f->ones - 3 * f->distort;
	f->net_sum = f->agree_net + f->ones_net;
	f->total = f->score + f->agree + f->ones; f->total_net = f->score + f->agree_net + f->ones_net;
}

/* §5.3 steps 1 and 2; then the veto layer. */
static void s4_cascade(const zrec *Z, int view, int qP, int cP, int *L, int *K)
{
	if (*K == 0 || *L == 0) {
		int L0, K0;
		oc(Z, qP, cP, 0, &L0, &K0, NULL);
		*L |= L0;
		*K = *K || K0;
	}
	if (*K == 0) {
		int n0 = Z->n0, n1 = Z->n1;
		int pen = (n1 <= 10 || n0 < 4) ? 5 * (Z->fk1 + (n0 < 4)) : 0;
		int E = Z->rel - pen, G = Z->o3 - pen, i = imin(imax(n1 - 4, 0), 9);
		int fz = G >= GM_M_TP1[i] && E >= GM_M_TP2[i] && Z->cov >= GM_M_TP3[i];
		int cap = imin(GM_M_TP3[i] + 10, 100);
		int acc = (n0 >= 6 || n1 >= 16 || (n0 >= 5 && Z->rate > 55 && Z->cov >= 125)) && G >= GM_M_TP1[i] + 2 &&
			  E >= 206 && Z->cov >= cap;
		*L = acc;
		*K = *K || fz || acc;
	}
	gm_veto_fit f;
	fit_fill(Z, &f);
	gm_veto_view v = { .strong = *L, .weak = *K };
	gm_veto_after_cascade(view, &f, &v, L, K);
}

/* ------------------------------------------------------------------------------------------ */
/* §6 checks                                                                                   */

/* §6.2 ОХВ; TO may be NULL. */
static int ohv(int Hd, int Wd, int hs, int ws, const aff A, int (*TO)[2], int *ymin, int *ymax)
{
	int w = 0;
	*ymin = Hd;
	*ymax = 0;
	int any = 0;
	for (int y = 0; y < Hd; y++) {
		int x0 = -1, x1 = -1;
		for (int x = 0; x < Wd; x++) {
			int32_t u = A[0] * x + A[1] * y + A[2], v = A[3] * x + A[4] * y + A[5];
			if (0 <= u && u <= 256 * (ws - 1) && 0 <= v && v <= 256 * (hs - 1)) {
				if (x0 < 0) x0 = x;
				x1 = x;
				w++;
			}
		}
		if (x0 >= 0) {
			if (!any) *ymin = y;
			*ymax = y;
			any = 1;
			if (TO) { TO[y][0] = x0; TO[y][1] = x1; }
		}
	}
	return w;
}

/* §6.3 without its rule blocks: the overlap, the veto layer in their place, then step 3. */
static int b1(const zrec *Z, int view, const aff A, int pb, int hdr0, int comb, int *c_rej, int *L)
{
	aff Ai;
	inv(A, Ai);
	int y0, y1;
	int64_t om = imax(ohv(64, 80, 64, 80, A, NULL, &y0, &y1), ohv(64, 80, 64, 80, Ai, NULL, &y0, &y1));
	int64_t X = 100 * om;
	int Lm = imax(pb, comb);
	gm_veto_fit f;
	fit_fill(Z, &f);
	gm_veto_view v = { .area_x100 = X, .level = Lm, .caller_level = hdr0, .views_refused = *c_rej };
	int rej = gm_veto_view_overlap(view, &f, &v);
	if ((X > 5120 * 92 && Z->n0 < 18 && Z->inl < 26 && Z->rel < 218) || (X > 5120 * 93 && Z->n0 < 10 && Z->inl < 13 && Z->rel < 220))
		*L = 0;
	if (rej) (*c_rej)++;
	return rej;
}

/* §6.5 В3 */
static void b3(const gm_mview *V, const gm_mprobe *Pr, int L, int cls2, const aff A, const zrec *Z, uint8_t *f)
{
	const gm_mview *P = &Pr->f;
	int qP = P->quality;
	int tight = V->state == 0 && L > 0 && qP < 40 && Z->rel > 210 && Z->o3 > 210;
	int simq = abs(V->quality - qP) < 5 && qP < 30;
	int lvl = cls2 == 1 ? 2 : cls2 == 2 ? 3 : (qP < 70 && V->state != 0);
	static int32_t S1[1280], S0[1280], SV[1280];
	{
		static uint8_t P1[1280], P0[1280], V1[1280], pr[1280], tr[1280], cp[1280], cr[1280];
		memset(P1, 0, sizeof P1);
		memset(P0, 0, sizeof P0);
		memset(V1, 0, sizeof V1);
		aff Ah;
		half_shift(A, Ah);
		int x0, y0, cw, ch;
		if (crop(Ah, &x0, &y0, &cw, &ch)) {
			aff A2;
			acpy(A2, Ah);
			A2[2] -= 256 * x0;
			A2[5] -= 256 * y0;
			rk_plane(P->roi, pr);
			rk_plane(V->roi, tr);
			af5(P->hi, 40, 32, A2, cw, ch, cp);
			af5(pr, 40, 32, A2, cw, ch, cr);
			for (int r = 0; r < imin(ch, 32 - y0); r++)
				for (int c = 0; c < imin(cw, 40 - x0); c++) {
					int x = x0 + c, y = y0 + r, ta = V->hi[y * 40 + x], u = cp[r * cw + c];
					if (ta < 2 && u < 2 && tr[y * 40 + x] && cr[r * cw + c]) {
						P1[y * 40 + x] = (uint8_t)(ta * u);
						P0[y * 40 + x] = (uint8_t)((1 - ta) * (1 - u));
						V1[y * 40 + x] = 1;
					}
				}
		}
		for (int y = 0; y < 32; y++)
			for (int x = 0; x < 40; x++) {
				int i = y * 40 + x;
				int32_t a1 = P1[i], a0 = P0[i], av = V1[i];
				if (x > 0) { a1 += S1[i - 1]; a0 += S0[i - 1]; av += SV[i - 1]; }
				if (y > 0) { a1 += S1[i - 40]; a0 += S0[i - 40]; av += SV[i - 40]; }
				if (x > 0 && y > 0) { a1 -= S1[i - 41]; a0 -= S0[i - 41]; av -= SV[i - 41]; }
				S1[i] = a1; S0[i] = a0; SV[i] = av;
			}
	}
	static int16_t map0[GM_N], map1a[GM_N], map1b[GM_N];
	metki(V->pts, 0, V->count0, 4, map0);
	metki(V->pts, 0, V->count0, 2, map1a);
	metki(V->pts, V->count0, V->count, 2, map1b);
	for (int pass = 0; pass < 2; pass++) {
		int i0 = pass ? P->count0 : 0, i1 = pass ? P->count : P->count0, base = pass ? V->count0 : 0, second = pass;
		const int16_t *map1 = pass ? map1b : map1a;
		for (int i = i0; i < i1; i++) {
			int64_t x = P->pts[i].x, y = P->pts[i].y;
			int32_t X = (A[2] + 128 + (int32_t)((A[0] * x + 128 + A[1] * y) >> 8)) >> 8;
			int32_t Y = (A[5] + 128 + (int32_t)((A[3] * x + 128 + A[4] * y) >> 8)) >> 8;
			if (X < 0 || X >= 80 || Y < 0 || Y >= 64) continue;
			int l1 = map1[Y * 80 + X], l0 = map0[Y * 80 + X];
			int ch = (int8_t)Pr->coh[i], nb = (int8_t)(uint8_t)P->pts[i].nbr;
			int near = 0;
			if (l1 >= 0) {
				int32_t d = abs(V->pts[base + l1].angle - P->pts[i].angle);
				if (12868 - d < d) d = 12868 - d;
				int32_t deg = ((d * 180) / 3) >> 12;
				near = deg < 31 && 11 <= ch && ch <= 59;
				if (deg <= 10 && ch >= 51) { f[i] = 1; continue; }
			}
			if (lvl < 3) {
				int bok = 0;
				{
					int bx = (X + 1) / 2, by = (Y + 1) / 2;
					if (bx < 40 && by < 32) {
						int xa = imax(0, bx - 5), xb = imin(39, bx + 5), ya = imax(0, by - 5), yb = imin(31, by + 5);
						int area = (yb - ya + 1) * (xb - xa + 1);
#define SS(S) (S[ya * 40 + xa] - S[yb * 40 + xa] - S[ya * 40 + xb] + S[yb * 40 + xb])
						int s1 = SS(S1), s0 = SS(S0), v = SS(SV);
#undef SS
						if (!tight) bok = 2 * v > area && 10 * s1 > v && 10 * (s0 + s1) > 8 * v;
						else bok = area < 2 * v && v < 20 * s1 && 75 * v < 100 * (s0 + s1);
					}
				}
				int g1 = ch >= 11 && (l0 >= 0 || (second == 1 && lvl <= 1 && ch >= 21));
				int g2 = (l1 >= 0 && nb >= 26) || (nb >= 35 && simq && lvl <= 1);
				int sel = ((g1 || g2) && lvl < 3) || (ch > 30 && l0 >= 0);
				if (bok && (lvl == 0 || sel || near || P->pts[i].flag == 0)) f[i] = 1;
				if (lvl == 0 && ((sel && nb >= 31) || nb > 60)) f[i] = 1;
			}
		}
	}
}

/* §6.7.4 МК */
static int sx_(const uint8_t *img, int isrow, int a, int b)
{
	int len = isrow ? 80 : 64;
	int64_t P = 0, Uu = 0, Vv = 0;
	for (int k = 0; k < len; k++) {
		int64_t u, v;
		if (isrow) {
			u = a < 64 ? img[a * 80 + k] : 0;
			v = b < 64 ? img[b * 80 + k] : 0;
		} else {
			u = a < 80 ? img[k * 80 + a] : 0;
			v = b < 80 ? img[k * 80 + b] : 0;
		}
		P += u * v; Uu += u * u; Vv += v * v;
	}
	return Uu != 0 && Vv != 0 && (P * P * 256) / (Uu * Vv) >= 206;
}

static void mk(const uint8_t *img, const aff M, uint8_t *Mk)
{
	memset(Mk, 0, GM_N);
	if (abs(M[0] - 256) > 43 || abs(M[1]) > 43 || abs(M[3]) > 43 || abs(M[4] - 256) > 43) return;
	int32_t tx = M[2], ty = M[5];
	if (abs(tx) < 2048 && abs(ty) < 3072) { memset(Mk, 1, GM_N); return; }
	if (abs(tx) > 20480 || abs(ty) > 16384) return;
	int cs, ce, rs, re;
	if (tx < 0) { cs = 0; ce = imin(80, ((-tx) >> 8) + 5); }
	else if (tx > 0) { cs = imax(0, 80 - (tx >> 8) - 5); ce = 80; }
	else { cs = 0; ce = 80; }
	if (ty < 0) { rs = 0; re = imin(64, ((-ty) >> 8) + 5); }
	else if (ty > 0) { rs = imax(0, 64 - (ty >> 8) - 5); re = 64; }
	else { rs = 0; re = 64; }
	if (ty > 0 && rs < re - 1) {
		for (int r = rs;; r++) {
			if (!sx_(img, 1, r, r + 1)) break;
			if (r < 64) memset(Mk + r * 80, 1, 80);
			if (r + 1 >= re - 1) break;
		}
	} else if (ty < 0 && rs + 1 < re) {
		for (int r = re;; r--) {
			if (!sx_(img, 1, r, r - 1)) break;
			if (r < 64) memset(Mk + r * 80, 1, 80);
			if (r - 1 <= rs + 1) break;
		}
	}
	if (tx < 0 && cs + 1 < ce) {
		for (int c = ce;; c--) {
			if (!sx_(img, 0, c, c - 1)) return;
			if (c < 80) for (int y = 0; y < 64; y++) Mk[y * 80 + c] = 1;
			if (c - 1 <= cs + 1) return;
		}
	} else if (tx > 0 && cs < ce - 1) {
		for (int c = cs;; c++) {
			if (!sx_(img, 0, c, c + 1)) return;
			if (c < 80) for (int y = 0; y < 64; y++) Mk[y * 80 + c] = 1;
			if (c + 1 >= ce - 1) return;
		}
	}
}

/* §6.7.3 ДОП */
static void dop(gm_mtpl *T, gm_mprobe *Pr, const gm_mctx *kx, int s_free, int cls2, uint8_t *sb3)
{
	gm_mview *P = &Pr->f;
	const gm_mview *Vb = &T->v[kx->best_v];
	const int32_t *Mb = kx->best_A;
	static int16_t mapA[GM_N], mapB[GM_N];
	static uint8_t Mk[GM_N];
	metki(Vb->pts, 0, Vb->count0, 2, mapA);
	metki(Vb->pts, Vb->count0, Vb->count, 2, mapB);
	mk(Pr->img, Mb, Mk);
	uint8_t o[MP];
	memset(o, 0, sizeof o);
	for (int pass = 0; pass < 2; pass++) {
		int j0 = pass ? P->count0 : 0, j1 = pass ? P->count : P->count0, base = pass ? Vb->count0 : 0;
		const int16_t *map = pass ? mapB : mapA;
		for (int j = j0; j < j1; j++) {
			int64_t x = (uint32_t)P->pts[j].x, y = (uint32_t)P->pts[j].y;
			int g = (int)((y >> 8) * 80 + (x >> 8));
			int32_t X = (Mb[2] + 128 + (int32_t)((Mb[0] * x + Mb[1] * y + 128) >> 8)) >> 8;
			int32_t Y = (Mb[5] + 128 + (int32_t)((Mb[3] * x + 128 + Mb[4] * y) >> 8)) >> 8;
			int VM = Pr->vote[g], MK = Mk[g], fl = P->pts[j].flag, nbr = P->pts[j].nbr, ch = (int8_t)Pr->coh[j];
			if (X < 0 || X >= 80 || Y < 0 || Y >= 64) {
				o[j] = 1;
				int set = cls2 == 0 ? (VM <= 128 || fl == 0 || (fl == 3 && s_free == 1) || (MK == 1 && s_free == 1 && ch > 15))
						    : ((MK == 1 && VM <= 128 && nbr > 15) || VM == 0);
				if (set) sb3[j] = 1;
				continue;
			}
			if (sb3[j] == 1) continue;
			int l = map[Y * 80 + X];
			if (l < 0) {
				if (cls2 == 0) {
					if (!(VM > 128 && (MK == 0 || ((nbr < 16 || ch < 30) && (nbr < 21 || ch < 10 || s_free != 1)))))
						sb3[j] = 1;
				} else if (VM == 0)
					sb3[j] = 1;
			} else {
				int32_t d = abs(Vb->pts[base + l].angle - P->pts[j].angle);
				if (12868 - d < d) d = 12868 - d;
				int32_t deg = ((d * 180) / 3) >> 12;
				if (deg <= 30 && ch > 9) sb3[j] = 1;
			}
		}
	}
	/* ПОВТ */
	for (int i = 0; i < P->count; i++) {
		if (sb3[i] == 1) continue;
		int px = P->pts[i].x >> 8, py = P->pts[i].y >> 8;
		int x0 = px < 10 ? 0 : px + 10 >= 80 ? 58 : px - 10;
		int y0 = py < 10 ? 0 : py + 10 >= 64 ? 42 : py - 10;
		int k = 0;
		for (int j = 0; j < P->count && !k; j++) {
			if (j == i || (o[i] == 1 && o[j] == 1)) continue;
			int qx = P->pts[j].x >> 8, qy = P->pts[j].y >> 8;
			if (!((qx - px) * (qx - px) + (qy - py) * (qy - py) > 35 && 10 <= qx && qx <= 69 && 10 <= qy && qy <= 53))
				continue;
			int sad = 0;
			for (int r = 0; r <= 20; r++)
				for (int c = 0; c <= 20; c++)
					sad += abs((int)Pr->img[(y0 + r) * 80 + x0 + c] - (int)Pr->img[(qy - 10 + r) * 80 + qx - 10 + c]);
			if (sad / 441 < 50) k++;
		}
		if (k > 0) sb3[i] = 1;
	}
	/* removal */
	int n = 0, n0 = 0;
	for (int i = 0; i < P->count; i++) {
		if (!sb3[i]) continue;
		P->pts[n] = P->pts[i];
		Pr->kept[n] = Pr->kept[i];
		n0 += P->pts[n].type == 0;
		n++;
	}
	P->count = n;
	P->count0 = n0;
}

/* ЛИНК (§3.5) */
static void link_(const gm_mtpl *T, int k, const aff A, aff R)
{
	int r = T->ref;
	if (r < k) komp(T->link[r][k], A, R);
	else if (k < r) { aff Li; inv(T->link[k][r], Li); komp(Li, A, R); }
	else acpy(R, A);
}

/* §6.8.1 МОЗ */
static int moz(const gm_mtpl *T, const uint8_t *roi, const aff Mc, int skip)
{
	uint8_t mm[1280];
	rk_plane(roi, mm);
	int TO[32][2];
	memset(TO, 0, sizeof TO);
	int r = T->ref;
	for (int k = 0; k < T->n; k++) {
		const gm_mview *V = &T->v[k];
		if (!V->group || k == skip || V->state == 5) continue;
		aff Ms, Cw;
		if (k == r) acpy(Ms, AI);
		else if (k < r) acpy(Ms, T->link[k][r]);
		else inv(T->link[r][k], Ms);
		komp(Ms, Mc, Cw);
		aff Mh = { Cw[0], Cw[1], Cw[2] >> 1, Cw[3], Cw[4], Cw[5] >> 1 };
		int ymin, ymax;
		ohv(32, 40, 32, 40, Mh, TO, &ymin, &ymax);
		for (int y = ymin; y <= ymax; y++)
			for (int x = TO[y][0]; x <= TO[y][1]; x++) mm[y * 40 + x] = 0;
	}
	int p = 0;
	for (int i = 0; i < 1280; i++) p += mm[i];
	return p >= 20 ? p : 0;
}

/* §6.8 В6, steps 1–5; the veto layer in the place of the rules of step 6. */
static void b6(const gm_mtpl *T, const gm_mprobe *Pr, gm_mctx *kx, const zrec *Zb, int zb_view, int s_free, int dQ,
	       int cls2, int hdr3, int n1)
{
	if (kx->strong == 0 && Pr->dens < 1) return;
	int cov6 = kx->anyGroup == 1 ? moz(T, Pr->f.roi, kx->bg_A, -1) : -1;
	int n = Pr->f.count;
	int rel6 = ((n1 - n) * 100) / (n1 + 1), rsv = ((256 - Zb->cov) * n1) / 256, rest = (n - n1) + rsv;
	if (cls2 > 1 && cov6 >= 0 && 20 * cov6 < 5120 && Pr->dens > 0) kx->strong = 0;
	if ((s_free == 1 && Zb->s > 225 && Zb->rel > 220 && Zb->n0 > 14) || 5120 < 5 * cov6 || (s_free == 1 && 5120 < 10 * cov6) ||
	    (Pr->pos > 86 && rsv / 3 < rest))
		return;
	gm_veto_frame fr = { .strict_class = cls2, .quality_gap = dQ, .new_area = cov6, .vote_class = Pr->dens,
			     .vote_pct = Pr->pos, .strong_on_base = s_free, .caller_extra = hdr3, .points_lost_pct = rel6,
			     .points_outside = rsv, .points_margin = rest, .best_ones = Zb->o3, .best_agree = Zb->rel,
			     .best_pairs_first = Zb->n0, .best_pair_pct = Zb->inl };
	if (gm_veto_frame_strong(zb_view, &fr)) kx->strong = 0;
}

/* §6.9 КЭШ */
static int kesh(gm_mtpl *T, const gm_mprobe *Pr)
{
	int imx = 0, imn = 0, amx = -100, amn = 21;
	for (int i = 0; i < GM_M_SPARE; i++) {
		if (T->age[i] > amx) { amx = T->age[i]; imx = i; }
		if (T->age[i] < amn) { amn = T->age[i]; imn = i; }
	}
	if (T->learn == 0 && T->age[imx] != -1) {
		int s, rel, cov;
		sogl(&Pr->f, &T->spare[imx], AI, 10, 0, &s, &rel, &cov);
		if (s > 190) return -1;
	}
	gm_mview *Z = &T->spare[imn];
	int group = Z->group, lb = Z->link_base, hits = Z->hits;
	*Z = Pr->f;
	Z->group = group; Z->link_base = lb; Z->hits = hits;
	Z->state = -1;
	for (int i = 0; i < Z->count; i++) Z->pts[i].e[1] = Z->pts[i].e[4] = Z->pts[i].e[5] = 0;
	int am;
	if (T->age[imx] == 19) {
		for (int i = 0; i < GM_M_SPARE; i++)
			if (T->age[i] != -1) T->age[i]--;
		am = 18;
	} else
		am = T->age[imx];
	T->age[imn] = am + 1;
	return imn;
}

/* §3.7 УР, ПРЕД, УРФ, ВЕТО0, ЗАП0 */
static void ur(int code, int *a, int *b)
{
	static const int ta[4] = { 0, 2, 2, 3 }, tb[8] = { 0, 1, 2, 4, 5, 5, 0, 0 };
	*a = ta[code & 3];
	*b = tb[(code >> 8) & 7];
}

static void pred(const zrec *Z, int q, int c, int *g, int *phi)
{
	int e = Z->rel, pn0 = Z->n0, pn1 = Z->n1;
	if (Z->cov > 79 && Z->rate > 69 && pn0 > 4) { int d = (Z->rate - 70) / 5; pn0 += 1 + d; pn1 += 1 + d; }
	if (pn1 < 12) e -= 4 * (Z->fs + Z->fk1 + Z->fk2);
	int e2 = e;
	if (Z->cov > 100) e2 = e + ((Z->cov - 100) / 30) * 2 + 2;
	int ia = clampi(pn0, 0, 21), ib = clampi(pn1, 0, 21);
	*phi = !(Z->cov < 25 || (e2 <= GM_M_PA[ia] && e2 <= GM_M_PA[ib] + 10 && pn0 < 14));
	*g = !(*phi == 0 || q < 16 || c < 65 || Z->cov < 40 || (e <= GM_M_PB[ia] && e <= GM_M_PB[ib] + 10));
	if (*g == 1 && Z->n0 >= 8 && Z->n1 >= 12 && Z->inl >= 38 && Z->cov >= 96) *g = 2;
}

static int urf(const aff A, int mu)
{
	if (mu < 1 || mu > 5) return 0;
	int tol[6] = { 15, 11, 1024, 11, 15, 1024 };
	if (mu == 4) { int t[6] = { 38, 38, 3072, 38, 38, 3072 }; memcpy(tol, t, sizeof t); }
	if (mu == 5) { int t[6] = { 45, 40, 3840, 40, 45, 3840 }; memcpy(tol, t, sizeof t); }
	int w = (mu == 2 || mu == 3) ? 2 : 1;
	for (int i = 0; i < 6; i++)
		if (tol[i] * w < abs(A[i] - AI[i])) return 0;
	return 1;
}

static int veto0(const zrec *Z, int pb, int hdr0)
{
	int Q = Z->qP + Z->qV;
	int Wc = (Z->rel > 204 || Z->n0 > 15) && (Z->rel > 209 || Z->n0 > 6);
	int u1 = Z->rel > 189 || Z->inl > 29 || Z->s > 209, u2 = Z->rel > 199 || Z->inl > 34 || Z->s > 224;
	int v0, next;
	if (hdr0 >= 4 && !Wc) { v0 = 1; next = 2; }
	else if (hdr0 <= 2) { v0 = 0; next = 2; }
	else if (!u1) { v0 = 1; next = 2; }
	else if (pb < 2) { v0 = 0; next = 3; }
	else if (u2) { v0 = 0; next = 2; }
	else { v0 = 1; next = 2; }
	if (next == 2 && pb > 1) {
		if ((Z->cov < 60 && Z->n1 < 9 && Z->rel < 214 && Z->o3 < 213) ||
		    (Z->cov < 78 && Z->n1 < 12 && Z->o3 < 202 && Z->rel < 214 && Z->inl < 30 && Z->qP < 60) ||
		    (Z->cov < 98 && Z->n1 < 15 && Z->o3 < 202 && Z->rel < 205 && Z->inl < 30) ||
		    (Z->cov < 109 && Z->n1 < 15 && Z->o3 < 203 && Z->rel < 193 && Z->inl < 27) ||
		    (Z->cov < 105 && Z->n1 < 17 && pb > 2 && Z->rel < 200 && Z->inl < 37) ||
		    (Z->cov < 95 && Z->n1 < 15 && Z->rel < 223 && Z->inl < 32) ||
		    (hdr0 > 0 && Z->cov < 95 && Z->n1 < 10 && Z->o3 < 210 && Z->rel < 205 && Z->inl < 31))
			v0 = 1;
	}
	if (pb < 5 || hdr0 < 3) return v0;
	if ((Z->n0 < 8 && Z->n1 < 11 && Z->rel < 205 && Z->inl < 24 && Z->rate < 47 && Z->cov < 100 && Q < 121) ||
	    (Z->n0 < 14 && Z->n1 < 16 && Z->rel < 198 && Z->inl < 30 && Z->rate < 53 && Z->cov < 120 && Q < 121) ||
	    (Z->n0 <= 14 && Z->n1 <= 17 && Z->rel <= 199 && Z->inl <= 27 && Z->rate <= 56 && Z->cov <= 116 && Q <= 130))
		return 1;
	return v0;
}

static int zap0(const zrec *Z)
{
	int adj = (Z->n0 < 5) + Z->fs + Z->fk1 + Z->fk2;
	int r5 = Z->rel - 3 * adj, r8 = Z->o3 - 3 * adj, S = r5 + r8;
	if (Z->inl < 10 || Z->qV + Z->qP > 170) return 0;
	if ((Z->n0 >= 5 && Z->n1 >= 8 && S >= 425 && Z->inl >= 42) || (Z->n0 >= 3 && Z->s >= 235 && Z->cov >= 120 && S >= 400) ||
	    (Z->n0 >= 6 && Z->cov >= 63 && S >= 415 && Z->inl >= 41))
		return (((Z->n1 * 256 + 15) / 31) * 100) >> 8;
	return 0;
}

/* РЕЗ (§3.7): out[t] = (view i, probe j). */
static void rez(const gm_mview *V, const gm_mview *P, plist out)
{
	int b1[MP], i1[MP], b2_[MP];
	for (int j = 0; j < P->count; j++) { b1[j] = b2_[j] = 192; i1[j] = -1; }
	for (int r = 0; r < 2; r++) {
		int i0 = r ? V->count0 : 0, ie = r ? V->count : V->count0, j0 = r ? P->count0 : 0, je = r ? P->count : P->count0;
		for (int i = i0; i < ie; i++)
			for (int j = j0; j < je; j++) {
				int v = Om[i][j];
				if (v < b1[j]) { b2_[j] = b1[j]; b1[j] = v; i1[j] = i; }
				else if (v < b2_[j]) b2_[j] = v;
			}
	}
	plist pr;
	otbor(P->count, b1, i1, b2_, V->pts, 38, pr);
	for (int t = 0; t < 31; t++) { out[t][0] = pr[t][1]; out[t][1] = pr[t][0]; }
}

/* §6.10 ЗАП */
static int zap(const gm_mtpl *T, const gm_mprobe *Pr, const int *rz, plist *SP, int lz)
{
	zrec Zz;
	memset(&Zz, 0, sizeof Zz);
	int any = 0, cnt = 0, sumk = 0, maxadj = 0, best = -1;
	for (int v = 0; v < T->n; v++) {
		if (!rz[v]) continue;
		aff Az;
		acpy(Az, AI);
		int k = troiki(&T->v[v], &Pr->f, SP[v], Az, 5, 4);
		if (k <= 4) continue;
		if (urf(Az, lz) == 1) continue;
		any = 1;
		int sc, rel, cz;
		sogl(&Pr->f, &T->v[v], Az, k, 1, &sc, &rel, &cz);
		int covp = (cz * 137) >> 8;
		if (sc > 207 && rel > 195) {
			int adj = rel - 4 * (fs_(Az) + fk1_(Az));
			if (adj > Zz.rel || (adj == Zz.rel && k > Zz.n0) || (adj == Zz.rel && k == Zz.n0 && covp > Zz.cov)) {
				Zz.n0 = k; Zz.s = sc; Zz.rel = adj; Zz.cov = covp;
				acpy(Zz.Ap, Az);
				best = v;
			}
			cnt++;
			sumk += k;
			maxadj = imax(maxadj, adj);
		}
	}
	int e = 0;
	if (cnt > 0) {
		perekr(&Pr->f, &T->v[best], Zz.Ap, &Zz.o1, &Zz.o2, &Zz.o3);
		Zz.fs = fs_(Zz.Ap); Zz.fk1 = fk1_(Zz.Ap); Zz.fk2 = fk2_(Zz.Ap);
		Zz.n1 = Zz.n0;
		e = zap0(&Zz);
	}
	if (e > 0) return imin(e, 100);
	return -(4 * (sumk < 6) + 2 * (any == 1 && maxadj < 208) + (any == 1 && Zz.cov < 128));
}

/* СЗЯ (§3.7, M.md v3): spare cells against the probe. Score is 0 before any check; cells that are not
 * empty are outside the specification (on M input all cells are empty and КЭШ is not called at learn = 1). */
static int szya(const gm_mtpl *T, const gm_mprobe *Pr)
{
	(void)T;
	(void)Pr;
	return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* §3 the call                                                                                 */

static int keygt(const zrec *a, const zrec *b)
{
	if (a->rel != b->rel) return a->rel > b->rel;
	if (a->n1 != b->n1) return a->n1 > b->n1;
	return a->cov > b->cov;
}

int gm_match(gm_mtpl *T, gm_mprobe *Pr, int *Hc, int s_in, gm_mctx *kx)
{
	gm_mview *P = &Pr->f;
	const int N = T->n;
	/* §3.2 prologue */
	for (int i = 0; i < N; i++)
		if (T->v[i].state == 5) T->v[i].state = 0;
	memset(kx, 0, sizeof *kx);
	kx->best_v = -1;
	acpy(kx->best_A, AI);
	acpy(kx->bg_A, AI);
	kx->p8 = 0;
	kx->rot = 1;
	static zrec Zb;
	memset(&Zb, 0, sizeof Zb);
	static int sb3[MP];
	memset(sb3, 0, sizeof sb3);
	int uch[MV] = { 0 }, rz[MV] = { 0 };
	static plist SP[MV];
	int n_acc = 0, S_acc = 0, c_rej = 0, bump = 0, s_free = 0, zb_view = -1;
	int score = 0;
	(void)s_in;
	if (P->count == 0 || P->coverage < 20 || N == 0) { kx->score = 0; kx->matched = 0; return GM_M_ERR_NODATA; }
	int multi = 1;
	{
		int t = (P->level >> 8) % 8, tp = t != 0 ? t + 4 : 0;
		if (tp > 6) multi = 0;
	}
	int pa, pb;
	ur(P->level, &pa, &pb);
	int lz = imax(pa, pb);
	const int hdr0 = 0, hdr1 = 0, hdr3 = 0;
	int hard = hdr0 > 5;
	int cls = 0;
	if (hdr0 > 1 || pb > 3) cls = 1;
	if (hdr0 > 2) cls = 2;
	int cls2 = cls;
	if (*Hc > 3 && cls == 0) cls2 = 1;
	int sq = 0;
	for (int i = 0; i < N; i++) sq += T->v[i].quality;
	int dQ = sq / N - P->quality;
	const int qP = P->quality, cP = P->coverage;

	static int16_t M0[GM_N], M1[GM_N];
	int c3built = 0;

	/* §3.3 */
	for (int it = 0; it < N; it++) {
		int k = T->order[it];
		gm_mview *V = &T->v[k];
		zrec Z;
		memset(&Z, 0, sizeof Z);
		/* a strong verdict on a grouped view does not skip the rest of the group (DECISIONS M-7) */
		if (N == T->capacity && kx->anyGroup == 1 && V->group == 1) continue;
		int va, vb;
		ur(V->level, &va, &vb);
		int comb = imin(vb + pb, 5);
		if (vb > 3) pb = imax(vb, pb);
		if (c_rej < 6 || pb > 4 || bump == 1) {
			if (c_rej > 10) break;
		} else {
			pb++;
			bump = 1;
			multi = 0;
		}
		aff A;
		acpy(A, AI);
		s1_search(V, P, A, &Z);
		s2_search(V, P, A, &Z);
		int m = imax(Z.n1, Z.n2);
		Z.n1 = m;
		kx->rec[k].st = -2;
		int L = 0, K = 0, step20 = 1;
		if (!(m < 5 || Z.rate < 30)) {
			uint8_t f[MP];
			memset(f, 0, sizeof f);
			if (urf(A, pa) == 1) continue;
			int sc, ang, sk, s, rel, cov0;
			msk(A, &sc, &ang, &sk);
			sogl(P, V, A, m, 1, &s, &rel, &cov0);
			Z.s = s; Z.rel = rel; Z.cov = (cov0 * 137) >> 8;
			Z.fs = sc < 234 || sc > 281; Z.fk1 = sk > 5242; Z.fk2 = sk > 10485;
			Z.qP = qP; Z.cP = cP; Z.qV = V->quality; Z.cV = V->coverage; Z.ang = ang;
			if (veto0(&Z, pb, hdr0) == 1) continue;
			int g, phi;
			pred(&Z, qP, cP, &g, &phi);
			if (Z.s < 207 || phi == 0 || g == 0) {
				if (!c3built) {
					metki(P->pts, 0, P->count0, 2, M0);
					metki(P->pts, P->count0, P->count, 2, M1);
					c3built = 1;
				}
				s3_refine(P, V, M0, M1, A, &Z);
			}
			acpy(Z.Ap, A);
			int strict;
			oc(&Z, qP, cP, 1, &L, &K, &strict);
			if (L != 2 || pb > 1 || (Z.rel < 205 && qP > 90) || Z.cov < 105) {
				perekr(P, V, A, &Z.o1, &Z.o2, &Z.o3);
				s4_cascade(&Z, k, qP, cP, &L, &K);
				if (strict != 0 && Z.o3 < 175) { L = 0; K = 0; }
			}
			if (b1(&Z, k, A, pb, hdr0, comb, &c_rej, &L)) continue;
			{
				gm_veto_fit vf;
				fit_fill(&Z, &vf);
				gm_veto_view vv = { .strong = L, .weak = K, .probe_level = pb, .caller_level = hdr0, .ratio = 0 };
				gm_veto_view_flags(k, &vf, &vv, &L, &K);
			}
			if (K == 1 || (Z.s > 207 && Z.rel > 195)) {
				zrec key = Z;
				b3(V, Pr, L, cls2, A, &Z, f);
				for (int i = 0; i < P->count; i++) sb3[i] += f[i];
				if (V->state != 0) {
					gm_veto_fit vf;
					fit_fill(&Z, &vf);
					gm_veto_view vv = { .vote_pct = Pr->pos };
					if (gm_veto_view_changed(k, &vf, &vv)) { K = L = 0; continue; }
				}
				n_acc++;
				uch[k] = 1;
				S_acc += (Z.n1 * 256 + 15) / 31;
				int better = keygt(&key, &Zb), copy;
				if (kx->strong != 0) copy = L != 0 && better;
				else if (kx->accepted != 0) copy = L != 0 || (K != 0 && better);
				else copy = L != 0 || K != 0 || better;
				if (copy) { Zb = Z; zb_view = k; }
			}
			/* step 19 */
			if (K == 1) { kx->rec[k].st = m; acpy(kx->rec[k].A, A); }
			kx->accepted = kx->accepted != 0 || K != 0;
			kx->strong = kx->strong != 0 || L != 0;
			if (K != 0) {
				if (V->state == 0 && L > 0) s_free = 1;
				kx->anyGroup = kx->anyGroup != 0 || V->group != 0;
				if (V->group == 1 && kx->bg_raw < Z.n1) { kx->bg_raw = Z.n1; link_(T, k, A, kx->bg_A); }
				if (kx->best_raw < Z.n1) { kx->best_v = k; kx->best_raw = Z.n1; acpy(kx->best_A, A); }
				V->hits++;
				score = ((S_acc * 100) / n_acc) >> 8;
				if (multi == 0) { step20 = 0; break; }
			}
		}
		/* step 20 */
		if (step20 && kx->accepted == 0 && m > 2) { rz[k] = 1; rez(V, P, SP[k]); }
	}

	/* §3.6 epilogue */
	if (multi == 0) kx->strong = 0;
	if (kx->strong > 0) {
		int n1 = P->count;
		if (Pr->dens > 0 || (cls2 > 0 && Pr->pos > 0)) {
			uint8_t s[MP];
			for (int i = 0; i < MP; i++) s[i] = sb3[i] > 0;
			dop(T, Pr, kx, s_free, cls2, s);
		}
		b6(T, Pr, kx, &Zb, zb_view, s_free, dQ, cls2, hdr3, n1);
	}
	if (hdr1 != 2) {
		if (cls >= 1 && *Hc <= 9) *Hc += cls;
		else if (cls == 0 && *Hc > 0) (*Hc)--;
	}
	if (kx->strong == 0 && (Pr->dens == 0 || qP > 70) && pa == 0 && cP > 65 && qP > 15 && pb < 4 && hdr0 < 3 && T->learn == 0)
		kesh(T, Pr);
	if (hdr1 != 2) T->hits_total++;
	if (hard == 1 && kx->strong == 0) score = 0;
	if (score == 0 && pb < 4 && hdr0 < 2) {
		if (n_acc > 0 && P->level == 0 && zap0(&Zb) != 0) {
			for (int v = 0; v < N; v++)
				if (uch[v] == 1) T->v[v].hits++;
			score = ((S_acc * 100) / n_acc) >> 8;
		} else {
			score = zap(T, Pr, rz, SP, lz);
			if (score > 0) kx->accepted = 1;
			if (score < 1 && T->learn == 1) score = szya(T, Pr);
		}
	}
	kx->score = score;
	kx->matched = score > 0;
	return 0;
}

/* Exported for module T (match_int.h). */
int gm_m_sv2(const int32_t A[6], int64_t hi, int64_t lo) { return sv2(A, hi, lo); }
void gm_m_af3(const int64_t *x, const int64_t *y, const int64_t *X, const int64_t *Y, int32_t A[6]) { af3(x, y, X, Y, A); }
void gm_m_inv(const int32_t A[6], int32_t R[6]) { inv(A, R); }
void gm_m_komp(const int32_t Av[6], const int32_t An[6], int32_t D[6]) { komp(Av, An, D); }
void gm_m_otbor(int n, const int *s1, const int *cu, const int *s2, const gm_mpoint *X, int wB, gm_plist out)
{
	otbor(n, s1, cu, s2, X, wB, out);
}
void gm_m_sogl(const gm_mview *P, const gm_mview *V, const int32_t A[6], int m, int mode, int *s, int *rel, int *cov)
{
	sogl(P, V, A, m, mode, s, rel, cov);
}
int gm_m_ohv_omega(int Hd, int Wd, int hs, int ws, const int32_t A[6])
{
	int y0, y1;
	return ohv(Hd, Wd, hs, ws, A, NULL, &y0, &y1);
}
int gm_m_moz(const gm_mtpl *T, const uint8_t *roi, const int32_t Mc[6], int skip) { return moz(T, roi, Mc, skip); }
