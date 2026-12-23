/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module T — template: enrolment and canonical form. Written from SPEC/T.md v1 (clean-room);
 * section numbers refer to that chapter. M procedures are called through match_int.h unchanged.
 * The learning of T.md §4 is not implemented: a template stays as enrolled. The thresholds of T
 * (spec-parameters) are in tpl_rules.c; of them enrolment uses T.md §2.4 step 6. */
#include "gm168clean.h"
#include "match_int.h"
#include "tpl_rules.h"

#include <string.h>

#define S_FRAME 5120
#define NV GM_M_MAXV

typedef int32_t aff[6];
static const aff AI = { 256, 0, 0, 0, 256, 0 };
static const aff AZ = { 0, 0, 0, 0, 0, 0 };

static inline void acpy(aff d, const aff s) { memcpy(d, s, sizeof(aff)); }

static inline void setlink(gm_mtpl *T, int i, int j, int32_t f, const aff A)
{
	T->lflag[i][j] = f;
	acpy(T->link[i][j], A);
}

static inline int popc(uint32_t v) { return __builtin_popcount(v); }

/* Link access (§0.2): Λ(i, j) is stored at [i][j], i < j. */
static inline int32_t fl(const gm_mtpl *T, int i, int j) { return i < j ? T->lflag[i][j] : T->lflag[j][i]; }
static inline const int32_t *lk(const gm_mtpl *T, int i, int j) { return T->link[i][j]; }

/* Сг(i, j, A) = s of СОГЛ(В_i, В_j, A, 0, mode 0) (§3). */
static int sg(const gm_mtpl *T, int i, int j, const aff A)
{
	int s, rel, cov;
	gm_m_sogl(&T->v[i], &T->v[j], A, 0, 0, &s, &rel, &cov);
	return s;
}

/* ------------------------------------------------------------------------------------------ */
/* §5 graph and canonical form                                                                */

/* §5.1 */
static void svyazn(const gm_mtpl *T, int *comp, int *par)
{
	const int N = T->n;
	int st[NV + 1];
	for (int k = 0; k < N; k++) comp[k] = par[k] = -1;
	for (int s = 0; s < N; s++) {
		if (comp[s] != -1) continue;
		comp[s] = s;
		int sp = 0;
		st[sp++] = s;
		while (sp > 0) {
			int u = st[--sp];
			for (int j = N - 1; j >= 0; j--)
				if (comp[j] == -1 && j != u && fl(T, u, j) > 2) {
					comp[j] = s;
					par[j] = u;
					st[sp++] = j;
				}
		}
		for (int j = 0; j < N; j++)
			if (comp[j] == -1 && j != s && fl(T, s, j) >= 0) {
				comp[j] = s;
				par[j] = s;
			}
	}
}

/* Oriented link R(x, y) (§0.2, §5). */
static void R(const gm_mtpl *T, int x, int y, int32_t *f, aff A)
{
	if (x < y) { *f = T->lflag[x][y]; acpy(A, T->link[x][y]); }
	else { *f = T->lflag[y][x]; gm_m_inv(T->link[y][x], A); }
}

/* §5.3 ЗАМЫК over the views of the template (no extra vertex). */
static void zamyk(gm_mtpl *T)
{
	const int N = T->n;
	int vis[NV], st[NV + 1];
	for (int s = 0; s < N; s++) {
		for (int v = 0; v < N; v++) vis[v] = 0;
		vis[s] = 1;
		int sp = 0;
		st[sp++] = s;
		while (sp > 0) {
			int u = st[--sp];
			for (int v = N - 1; v >= 0; v--) {
				if (vis[v]) continue;
				int32_t f;
				aff Auv;
				R(T, u, v, &f, Auv);
				if (f < 1) continue;
				vis[v] = 1;
				st[sp++] = v;
				if (u == s) continue;
				int32_t fsu;
				aff Asu, D;
				R(T, s, u, &fsu, Asu);
				gm_m_komp(Asu, Auv, D);
				/* s < v always (§5.3, consequences); s > v is unreachable (§6, p. 5). */
				if (s < v) setlink(T, s, v, 2, D);
				if (T->v[s].group == 1 || T->v[v].group == 1) T->v[s].group = T->v[v].group = 1;
			}
		}
	}
}

/* §5.5 */
void gm_t_canon(gm_mtpl *T)
{
	const int N = T->n;
	int comp[NV], par[NV];
	svyazn(T, comp, par);
	for (int j = 1; j < N; j++)
		for (int i = 0; i < j; i++)
			if (!(par[i] == j || par[j] == i)) setlink(T, i, j, -1, AI);
	zamyk(T);
	for (int k = 0; k < N; k++) {
		gm_mview *V = &T->v[k];
		if (V->count0 >= V->count) V->count0 = V->count - 1;
		for (int i = 0; i < V->count; i++) {
			gm_mpoint *p = &V->pts[i];
			if (p->angle >= 0)
				p->angle = 256 * (p->angle / 256);
			else {
				int a8 = (-p->angle) / 256;
				p->angle = (a8 == 0 || a8 == 128) ? 0 : 12868 - 256 * a8;
			}
			p->band = p->y < 5120 ? 1 : p->y >= 11264 ? 2 : 0;
			p->type = i < V->count0 ? 0 : 1;
			p->e[1] = p->e[4] = p->e[5] = 0;
		}
	}
	T->hits_total = 0;
	for (int i = 0; i < GM_M_SPARE; i++) T->age[i] = -1;
	T->canonical = 1;
	T->max_points = 120;
	if (T->frozen > 0)  /* GMTPL 3: a fixed visiting order */
		for (int k = 0; k < N; k++) T->order[k] = k;
}

/* ------------------------------------------------------------------------------------------ */
/* §2 enrolment                                                                                */

/* §2.5 СОПР: pairs (u of Vs, c of Vn). */
static void sopr(const gm_mview *Vs, const gm_mview *Vn, gm_plist out)
{
	int s1[GM_M_MAXP], j1[GM_M_MAXP], s2[GM_M_MAXP], j2[GM_M_MAXP];
	for (int u = 0; u < Vs->count; u++) {
		s1[u] = s2[u] = 192;
		j1[u] = j2[u] = -1;
		const gm_mpoint *q = &Vs->pts[u];
		for (int c = 0; c < Vn->count; c++) {
			const gm_mpoint *p = &Vn->pts[c];
			int h = popc(q->d[0] ^ p->d[0]) + popc(q->d[1] ^ p->d[1]) + popc(q->d[2] ^ p->d[2]) +
				popc(q->d[3] ^ p->d[3]) + popc(q->e[0] ^ p->e[0]) + popc(q->e[1] ^ p->e[1]);
			if (h < s1[u]) { s2[u] = s1[u]; j2[u] = j1[u]; s1[u] = h; j1[u] = c; }
			else if (h < s2[u]) { s2[u] = h; j2[u] = c; }
		}
	}
	gm_m_otbor(Vs->count, s1, j1, s2, Vn->pts, 38, out);
}

static inline int match_pair(const aff Hm, int64_t x, int64_t y, int64_t qx, int64_t qy, int32_t *e2)
{
	int64_t u = ((Hm[0] * x + Hm[1] * y) >> 8) + Hm[2], v = ((Hm[3] * x + Hm[4] * y) >> 8) + Hm[5];
	int64_t ex = u - qx, ey = v - qy;
	if (ex < -640 || ex > 640 || ey < -640 || ey > 640) return 0;
	int64_t d = ex * ex + ey * ey;
	if (d >= 409600) return 0;
	*e2 = (int32_t)d;
	return 1;
}

/* §2.6 ПОДГОН: returns inl (pairs with fl* = 1), M* in A. */
static int podgon(const int64_t *Px, const int64_t *Py, const int64_t *Qx, const int64_t *Qy, int np, aff A)
{
	int bestCnt = 0, flb[31] = { 0 }, f[31];
	int32_t cpb = 1638400;
	aff Mb;
	acpy(Mb, AZ);
	int done = 0;
	for (int i = 0; i <= np - 3 && !done; i++)
		for (int j = i + 1; j <= np - 2 && !done; j++)
			for (int k = j + 1; k <= np - 1 && !done; k++) {
				int64_t sx[3] = { Px[i], Px[j], Px[k] }, sy[3] = { Py[i], Py[j], Py[k] };
				int64_t tx[3] = { Qx[i], Qx[j], Qx[k] }, ty[3] = { Qy[i], Qy[j], Qy[k] };
				aff Hm;
				gm_m_af3(sx, sy, tx, ty, Hm);
				int cnt = 0;
				int32_t ss = 0;
				for (int p = 0; p < np; p++) {
					int32_t e2;
					f[p] = match_pair(Hm, Px[p], Py[p], Qx[p], Qy[p], &e2);
					if (f[p]) { cnt++; ss += e2; }
				}
				int32_t cp = cnt == 0 ? 1638400 : ((cnt >> 1) + ss) / cnt;
				if ((cnt > bestCnt || (cnt == bestCnt && cp < cpb)) && gm_m_sv2(Hm, 401, 163)) {
					bestCnt = cnt;
					cpb = cp;
					memcpy(flb, f, sizeof f);
					acpy(Mb, Hm);
				}
				if (bestCnt > 20) done = 1;
			}
	if (bestCnt <= 0) { acpy(A, AZ); return 0; }
	acpy(A, Mb);
	int inl = 0;
	for (int p = 0; p < np; p++) inl += flb[p];
	return inl;
}

/* §2.4 РЕГ-З(Vs, Vn) */
static void reg_z(const gm_mview *Vs, const gm_mview *Vn, int32_t *f, aff A)
{
	gm_plist pr;
	sopr(Vs, Vn, pr);
	int64_t Px[31], Py[31], Qx[31], Qy[31];
	int np = 0;
	for (int t = 0; t < 31; t++) {
		int u = pr[t][0], c = pr[t][1];
		if (u < 0) continue;
		Px[np] = Vn->pts[c].x; Py[np] = Vn->pts[c].y;
		Qx[np] = Vs->pts[u].x; Qy[np] = Vs->pts[u].y;
		np++;
	}
	*f = -1;
	acpy(A, AI);
	if (np < 5) return;
	aff Ms;
	int inl = podgon(Px, Py, Qx, Qy, np, Ms);
	int s = 0, rel = 0, cov = 0;
	if (inl > 4) gm_m_sogl(Vn, Vs, Ms, 0, 0, &s, &rel, &cov);
	if (gm_t_rule_regz(inl, rel, cov)) { *f = inl; acpy(A, Ms); }
}

/* §3.2 */
static void svop(gm_mtpl *T, int k, const aff Mk)
{
	int r = T->ref;
	if (k < r) {
		aff Mi;
		gm_m_inv(Mk, Mi);
		setlink(T, k, r, 0, Mi);
	} else
		setlink(T, r, k, 0, Mk);
}

static int first_max_flag(const gm_mtpl *T, const int *list, int nlist, int n)
{
	int u = list[0];
	for (int i = 1; i < nlist; i++)
		if (fl(T, list[i], n) > fl(T, u, n)) u = list[i];
	return u;
}

/* §3.7 ПРИТ-Н */
static void prit_n(gm_mtpl *T, int v, const aff Mv)
{
	if (v == 0) return;
	int st[NV], sp = 0;
	st[sp++] = v;
	for (int k = v - 1; k >= 0; k--) {
		if (T->v[k].group == 1) continue;
		int j = -1;
		for (int q = sp - 1; q >= 0; q--) {
			int w0 = st[q];
			if (fl(T, k, w0) >= 0 && sg(T, w0, k, lk(T, k, w0)) > 205) { j = q; break; }
		}
		if (j < 0) continue;
		aff Cp;
		acpy(Cp, lk(T, k, st[j]));
		int cv = st[j];
		for (int q = j - 1; q >= 0; q--) {
			int w = st[q];
			if (fl(T, cv, w) >= 0) {
				aff D;
				gm_m_komp(lk(T, cv, w), Cp, D);
				acpy(Cp, D);
				cv = w;
			}
		}
		aff Ci, Mk;
		gm_m_inv(Cp, Ci);
		gm_m_komp(Mv, Ci, Mk);
		T->v[k].group = 1;
		svop(T, k, Mk);
		st[sp++] = k;
	}
}

/* §3.8 ПРИТ-В */
static void prit_v(gm_mtpl *T, int v, const aff Mv, int n)
{
	for (int w = v + 1; w <= n - 1; w++) {
		if (T->v[w].group == 1 || fl(T, v, w) < 0) continue;
		if (sg(T, w, v, lk(T, v, w)) > 205) {
			aff Mw;
			gm_m_komp(Mv, lk(T, v, w), Mw);
			T->v[w].group = 1;
			svop(T, w, Mw);
		}
	}
}

/* §3.1 ГРУП */
static void grup(gm_mtpl *T, int n, const int *list, int nl, int *ovA, int *ovB)
{
	aff Mc;
	acpy(Mc, AI);
	int uB = S_FRAME;
	int gl[NV], ngl = 0, ul[NV], nul = 0;
	for (int i = 0; i < nl; i++)
		if (T->v[list[i]].group == 1) gl[ngl++] = list[i];
	if (ngl == 0 && T->ref == -1) {
		/* §3.3 ОПОРА */
		int u = first_max_flag(T, list, nl, n);
		if (fl(T, u, n) >= 6 && sg(T, n, u, lk(T, u, n)) > 205) {
			T->ref = u;
			T->v[u].group = 1;
			T->v[n].group = 1;
			acpy(Mc, lk(T, u, n));
		}
	} else if (ngl > 0) {
		/* §3.4 ВСТУП */
		int u = first_max_flag(T, gl, ngl, n), r = T->ref;
		if (r < u) {
			gm_m_komp(lk(T, r, u), lk(T, u, n), Mc);
			acpy(T->link[r][n], Mc);
		} else if (u < r) {
			aff Li;
			gm_m_inv(lk(T, u, r), Li);
			gm_m_komp(Li, lk(T, u, n), Mc);
			acpy(T->link[r][n], Mc);
		} else
			acpy(Mc, lk(T, r, n));
		if (u != r && T->lflag[r][n] == -1) T->lflag[r][n] = 0;
		T->v[n].group = 1;
	}
	for (int i = 0; i < nl; i++)
		if (T->v[list[i]].group == 0) ul[nul++] = list[i];
	if (nul > 0) {
		if (T->ref == -1 || T->v[n].group == 0) {
			/* §3.5 ПОКР */
			for (int i = 0; i < nul; i++) {
				int v = ul[i];
				if (sg(T, n, v, lk(T, v, n)) > 205) {
					int w = gm_m_ohv_omega(64, 80, 64, 80, lk(T, v, n));
					if (S_FRAME - w < uB) uB = S_FRAME - w;
				}
			}
		} else {
			/* §3.6 ПРИТ */
			for (int i = 0; i < nul; i++) {
				int v = ul[i];
				if (sg(T, n, v, lk(T, v, n)) > 208) {
					aff Vi, Mv;
					gm_m_inv(lk(T, v, n), Vi);
					gm_m_komp(lk(T, T->ref, n), Vi, Mv);
					T->v[v].group = 1;
					svop(T, v, Mv);
					prit_n(T, v, Mv);
					prit_v(T, v, Mv, n);
				}
			}
		}
	}
	if (T->ref >= 0 && T->v[n].group == 1) uB = 4 * gm_m_moz(T, T->v[n].roi, Mc, n);
	if (fl(T, n - 1, n) >= 6) {
		int wA = gm_m_ohv_omega(64, 80, 64, 80, lk(T, n - 1, n));
		*ovA = 100 - ((S_FRAME - wA) * 100) / (S_FRAME + 1);
	} else
		*ovA = 0;
	*ovB = 100 - (uB * 100) / (S_FRAME + 1);
}

void gm_t_start(gm_mtpl *T)
{
	memset(T, 0, sizeof *T);
	T->half = 1;
	T->capacity = 50;
	T->max_points = 120;
	T->ref = -1;
	for (int i = 0; i < GM_M_SPARE; i++) T->age[i] = -1;
}

/* §2.2 КОПИЯ */
static void kopiya(gm_mview *V, const gm_mview *Pz)
{
	memset(V, 0, sizeof *V);
	memcpy(V->hi, Pz->hi, sizeof V->hi);
	memcpy(V->lo, Pz->lo, sizeof V->lo);
	memcpy(V->orient, Pz->orient, sizeof V->orient);
	memcpy(V->roi, Pz->roi, sizeof V->roi);
	V->quality = Pz->quality;
	V->coverage = Pz->coverage;
	V->count0 = Pz->count0;
	V->level = Pz->level;
	V->count = Pz->count < 120 ? Pz->count : 120;
	memcpy(V->pts, Pz->pts, (size_t)V->count * sizeof V->pts[0]);
}

/* §2.1 ВНЕСТИ */
int gm_t_add(gm_mtpl *T, const gm_mview *Pz, int *ovA, int *ovB)
{
	if (T->n >= 50) return GM_T_FULL;
	if (Pz->count == 0) return GM_T_NOPTS;
	T->canonical = 0;
	if (T->n == 0) {
		kopiya(&T->v[0], Pz);
		T->n = 1;
		*ovA = *ovB = 0;
	} else {
		int n = T->n;
		gm_mview *V = &T->v[n];
		kopiya(V, Pz);
		V->link_base = 1 + n * (n - 1) / 2;
		V->seq = n;
		T->n = n + 1;
		int list[NV], nl = 0;
		for (int i = 0; i < n; i++) {
			int32_t f;
			aff A;
			reg_z(&T->v[i], V, &f, A);
			setlink(T, i, n, f, A);
			if (f != -1) list[nl++] = i;
		}
		if (nl == 0) *ovA = *ovB = 0;
		else grup(T, n, list, nl, ovA, ovB);
	}
	for (int i = 0; i < T->n; i++) T->order[i] = i;
	if (T->n == 50) zamyk(T);
	return 0;
}

/* §2.7 СНЯТЬ */
void gm_t_drop(gm_mtpl *T)
{
	T->canonical = 0;
	int n = T->n - 1;
	for (int i = 0; i < n; i++) setlink(T, i, n, -1, AI);
	memset(&T->v[n], 0, sizeof T->v[n]);
	T->n = n;
}
