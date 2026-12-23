/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module M text formats: GMTPL (FORMATS §7.1), probe (§7.2), GMMRES (§7.3). */
#include "gm168clean.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *p; } rd_t;

/* Next line into buf (without newline); 0 at end. */
static int next_line(rd_t *r, char *buf, size_t cap)
{
	if (!*r->p) return 0;
	const char *e = strchr(r->p, '\n');
	size_t n = e ? (size_t)(e - r->p) : strlen(r->p);
	if (n >= cap) n = cap - 1;
	memcpy(buf, r->p, n);
	buf[n] = 0;
	r->p = e ? e + 1 : r->p + strlen(r->p);
	return 1;
}

static int read_bits(rd_t *r, uint8_t *dst, int w, int h)
{
	char line[512];
	for (int y = 0; y < h; y++) {
		if (!next_line(r, line, sizeof line) || (int)strlen(line) != w) return -1;
		for (int x = 0; x < w; x++) {
			if (line[x] != '0' && line[x] != '1') return -1;
			dst[y * w + x] = (uint8_t)(line[x] - '0');
		}
	}
	return 0;
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

static int read_bytes(rd_t *r, uint8_t *dst, int w, int h)
{
	char line[1024];
	for (int y = 0; y < h; y++) {
		if (!next_line(r, line, sizeof line) || (int)strlen(line) != 2 * w) return -1;
		for (int x = 0; x < w; x++) {
			int a = hexv(line[2 * x]), b = hexv(line[2 * x + 1]);
			if (a < 0 || b < 0) return -1;
			dst[y * w + x] = (uint8_t)(16 * a + b);
		}
	}
	return 0;
}

static int read_points(rd_t *r, gm_mpoint *pts, int n)
{
	char line[1024];
	if (n < 0 || n > GM_M_MAXP) return -1;
	for (int k = 0; k < n; k++) {
		if (!next_line(r, line, sizeof line)) return -1;
		gm_mpoint *p = &pts[k];
		unsigned flag;
		if (sscanf(line, "%d %d %d %d %d %u %d %u %u %u %u %u %u %u %u %u %u", &p->type, &p->x, &p->y,
			   &p->angle, &p->band, &flag, &p->nbr, &p->d[0], &p->d[1], &p->d[2], &p->d[3], &p->e[0],
			   &p->e[1], &p->e[2], &p->e[3], &p->e[4], &p->e[5]) != 17)
			return -1;
		p->flag = (int8_t)(uint8_t)flag;
	}
	return 0;
}

/* Sections shared by a view and a probe. Returns 1 if handled, 0 if not, −1 on error. */
static int feat_section(rd_t *r, const char *line, gm_mview *v, uint8_t *img, uint8_t *vote, uint8_t *coh)
{
	char a[64], b[64];
	int n, w, h;
	if (sscanf(line, "plane %63s %63s %d %d", a, b, &w, &h) == 4) {
		uint8_t *dst = !strcmp(a, "hi") ? v->hi : !strcmp(a, "lo") ? v->lo : !strcmp(a, "orient") ? v->orient :
			       !strcmp(a, "roi") ? v->roi : !strcmp(a, "img") ? img : !strcmp(a, "vote") ? vote : NULL;
		if (!dst) return -1;
		int ew = dst == v->roi ? 20 : (dst == img || dst == vote) ? 80 : 40, eh = ew / 5 * 4;
		if (w != ew || h != eh) return -1;
		return (!strcmp(b, "BITS") ? read_bits(r, dst, w, h) : !strcmp(b, "BYTES") ? read_bytes(r, dst, w, h) : -1) ? -1 : 1;
	}
	if (sscanf(line, "points anchors %d", &n) == 1) {
		if (n != v->count) return -1;
		return read_points(r, v->pts, n) ? -1 : 1;
	}
	if (sscanf(line, "points coh %d", &n) == 1) {
		char l2[64];
		if (!coh || n != GM_M_MAXP) return -1;
		for (int k = 0; k < n; k++) {
			if (!next_line(r, l2, sizeof l2)) return -1;
			coh[k] = (uint8_t)atoi(l2);
		}
		return 1;
	}
	return 0;
}

static int view_scalar(gm_mview *v, const char *name, int val)
{
	if (!strcmp(name, "count")) v->count = val;
	else if (!strcmp(name, "count0")) v->count0 = val;
	else if (!strcmp(name, "quality")) v->quality = val;
	else if (!strcmp(name, "coverage")) v->coverage = val;
	else if (!strcmp(name, "level")) v->level = val;
	else if (!strcmp(name, "rotation")) v->rotation = val;
	else if (!strcmp(name, "group")) v->group = val;
	else if (!strcmp(name, "link_base")) v->link_base = val;
	else if (!strcmp(name, "state")) v->state = val;
	else if (!strcmp(name, "hits")) v->hits = val;
	else if (!strcmp(name, "seq")) v->seq = val;
	else return 0;
	return 1;
}

int gm_mtpl_parse(const char *text, gm_mtpl *t)
{
	rd_t r = { text };
	char line[1024], name[64];
	int val;
	memset(t, 0, sizeof *t);
	for (int i = 0; i < GM_M_SPARE; i++) t->age[i] = -1;
	if (!next_line(&r, line, sizeof line)) return -1;
	int ver = !strcmp(line, "GMTPL 3") ? 3 : !strcmp(line, "GMTPL 2") ? 2 : !strcmp(line, "GMTPL 1") ? 1 : 0;
	if (!ver) return -1;
	for (int i = 0; i < GM_M_MAXV; i++)
		for (int j = 0; j < GM_M_MAXV; j++) {
			t->lflag[i][j] = -1;
			t->link[i][j][0] = t->link[i][j][4] = 256;
		}
	gm_mview *cur = NULL;
	int done = 0;
	while (!done && next_line(&r, line, sizeof line)) {
		int k, lo, hi, fl;
		int32_t L[6];
		if (!strcmp(line, "end")) done = 1;
		else if (!strncmp(line, "size ", 5)) continue;
		else if (sscanf(line, "view %d", &k) == 1) {
			if (k < 0 || k >= t->n) return -1;
			cur = &t->v[k];
		} else if (!strcmp(line, "end view")) cur = NULL;
		else if (sscanf(line, "scalar %63s %d", name, &val) == 2) {
			if (cur) { if (!view_scalar(cur, name, val)) return -1; }
			else if (!strcmp(name, "half")) t->half = val;
			else if (!strcmp(name, "capacity")) t->capacity = val;
			else if (!strcmp(name, "max_points")) t->max_points = val;
			else if (!strcmp(name, "views")) { if (val < 0 || val > GM_M_MAXV) return -1; t->n = val; }
			else if (!strcmp(name, "reference")) t->ref = val;
			else if (!strcmp(name, "learn")) t->learn = val;
			else if (!strcmp(name, "learn_count")) t->learn_count = val;
			else if (!strcmp(name, "canonical")) t->canonical = val;
			else if (ver == 3 && !strcmp(name, "frozen")) t->frozen = val;
			else if (ver == 3 && !strcmp(name, "ring")) t->ring = val;
			else if (ver == 3 && !strcmp(name, "ring_size")) t->ring_size = val;
			else return -1;
		} else if (!strncmp(line, "order", 5)) {
			const char *p = line + 5;
			for (int i = 0; i < t->n; i++) {
				char *e;
				t->order[i] = (int)strtol(p, &e, 10);
				if (e == p) return -1;
				p = e;
			}
		} else if (ver >= 2 && sscanf(line, "link %d %d %d %d %d %d %d %d %d", &lo, &hi, &fl, &L[0], &L[1], &L[2], &L[3],
					      &L[4], &L[5]) == 9) {
			if (lo < 0 || hi >= t->n || lo >= hi) return -1;
			memcpy(t->link[lo][hi], L, sizeof L);
			t->lflag[lo][hi] = fl;
		} else if (ver == 1 && sscanf(line, "link %d %d %d %d %d %d %d %d", &lo, &hi, &L[0], &L[1], &L[2], &L[3], &L[4],
					      &L[5]) == 8) {
			if (lo < 0 || hi >= t->n || lo >= hi) return -1;
			memcpy(t->link[lo][hi], L, sizeof L);
		} else if (cur) {
			int h = feat_section(&r, line, cur, NULL, NULL, NULL);
			if (h != 1) return -1;
		} else
			return -1;
	}
	return done ? 0 : -1;
}

int gm_mprobe_parse(const char *text, gm_mprobe *p)
{
	rd_t r = { text };
	char line[1024], name[64];
	int val;
	memset(p, 0, sizeof *p);
	if (!next_line(&r, line, sizeof line) || strcmp(line, "GMFEAT 1")) return -1;
	int done = 0;
	while (!done && next_line(&r, line, sizeof line)) {
		if (!strcmp(line, "end")) done = 1;
		else if (!strncmp(line, "size ", 5)) continue;
		else if (sscanf(line, "scalar %63s %d", name, &val) == 2) {
			if (view_scalar(&p->f, name, val)) continue;
			if (!strcmp(name, "pos")) p->pos = val;
			else if (!strcmp(name, "dens")) p->dens = val;
			else if (!strcmp(name, "neg")) p->neg = val;
			else if (!strcmp(name, "history")) p->history = val;
			else if (strcmp(name, "mode")) return -1;
		} else if (feat_section(&r, line, &p->f, p->img, p->vote, p->coh) != 1)
			return -1;
	}
	for (int i = 0; i < GM_M_MAXP; i++) p->kept[i] = i;
	return done ? 0 : -1;
}

int gm_mres_format(const gm_mtpl *t0, const gm_mtpl *t, const gm_mprobe *p0, const gm_mprobe *p,
		   const gm_mctx *kx, int history, char *buf, size_t cap)
{
	size_t len = 0;
#define OUT(...)                                                                               \
	do {                                                                                   \
		int r_ = snprintf(buf + len, len < cap ? cap - len : 0, __VA_ARGS__);          \
		if (r_ < 0) return -1;                                                         \
		len += (size_t)r_;                                                             \
	} while (0)
#define A6(a) a[0], a[1], a[2], a[3], a[4], a[5]
	OUT("GMMRES 1\nscore %d\nmatched %d\n", kx->score, kx->matched);
	for (int v = 0; v < GM_M_MAXV; v++)
		if (kx->rec[v].st) OUT("rec %d %d %d %d %d %d %d %d\n", v, kx->rec[v].st, A6(kx->rec[v].A));
	OUT("best %d %d %d %d %d %d %d %d\n", kx->best_v, kx->best_raw, A6(kx->best_A));
	OUT("best_group %d %d %d %d %d %d %d\n", kx->bg_raw, A6(kx->bg_A));
	OUT("flags group %d accepted %d strong %d rotation %d p8 %d\n", kx->anyGroup, kx->accepted, kx->strong,
	    kx->rot, kx->p8);
	for (int v = 0; v < t->n; v++)
		if (t->v[v].hits != t0->v[v].hits) OUT("hits %d %d\n", v, t->v[v].hits);
	for (int v = 0; v < t->n; v++)
		if (t->v[v].state != t0->v[v].state) OUT("state %d %d\n", v, t->v[v].state);
	if (memcmp(t->order, t0->order, sizeof t->order)) {
		OUT("order");
		for (int i = 0; i < t->n; i++) OUT(" %d", t->order[i]);
		OUT("\n");
	}
	OUT("hits_total %d\n", t->hits_total);
	for (int k = 0; k < GM_M_SPARE; k++)
		if (t->age[k] >= 0) OUT("spare %d %d\n", k, t->age[k]);
	OUT("history %d\n", history);
	int changed = p->f.count != p0->f.count || p->f.count0 != p0->f.count0;
	for (int i = 0; i < p->f.count && !changed; i++) changed = p->kept[i] != i;
	if (changed) {
		OUT("probe_count %d\nprobe_count0 %d\nprobe_kept", p->f.count, p->f.count0);
		for (int i = 0; i < p->f.count; i++) OUT(" %d", p->kept[i]);
		OUT("\n");
	}
	OUT("end\n");
#undef A6
#undef OUT
	return len < cap ? (int)len : -1;
}

/* GMTPL 2 (FORMATS §7.1), or GMTPL 3 (§7.1К: the scalars frozen, ring and ring_size after canonical) when
 * frozen > 0. Point columns flag and nbr are always written as 0. */
int gm_mtpl_format(const gm_mtpl *t, char *buf, size_t cap)
{
	size_t len = 0;
#define OUT(...)                                                                               \
	do {                                                                                   \
		int r_ = snprintf(buf + len, len < cap ? cap - len : 0, __VA_ARGS__);          \
		if (r_ < 0) return -1;                                                         \
		len += (size_t)r_;                                                             \
	} while (0)
	OUT("GMTPL %d\nsize 80 64\nscalar half %d\nscalar capacity %d\nscalar max_points %d\nscalar views %d\n"
	    "scalar reference %d\nscalar learn %d\nscalar learn_count %d\nscalar canonical %d\n",
	    t->frozen > 0 ? 3 : 2, t->half, t->capacity, t->max_points, t->n, t->ref, t->learn, t->learn_count,
	    t->canonical);
	if (t->frozen > 0) OUT("scalar frozen %d\nscalar ring %d\nscalar ring_size %d\n", t->frozen, t->ring, t->ring_size);
	OUT("order");
	for (int i = 0; i < t->n; i++) OUT(" %d", t->order[i]);
	OUT("\n");
	static const char *pn[4] = { "hi", "lo", "orient", "roi" };
	for (int k = 0; k < t->n; k++) {
		const gm_mview *v = &t->v[k];
		OUT("view %d\nscalar group %d\nscalar link_base %d\nscalar count %d\nscalar count0 %d\nscalar quality %d\n"
		    "scalar coverage %d\nscalar state %d\nscalar level %d\nscalar hits %d\nscalar seq %d\n",
		    k, v->group, v->link_base, v->count, v->count0, v->quality, v->coverage, v->state, v->level, v->hits,
		    v->seq);
		const uint8_t *pl[4] = { v->hi, v->lo, v->orient, v->roi };
		for (int q = 0; q < 4; q++) {
			int w = q == 3 ? 20 : 40, h = q == 3 ? 16 : 32;
			OUT("plane %s BITS %d %d\n", pn[q], w, h);
			if (len + (size_t)(h * (w + 1)) >= cap) return -1;
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) buf[len++] = (char)('0' + (pl[q][y * w + x] & 1));
				buf[len++] = '\n';
			}
			buf[len] = 0;
		}
		OUT("points anchors %d q=8 cols=type,x,y,angle,band,flag,nbr,d0,d1,d2,d3,e0,e1,e2,e3,e4,e5\n", v->count);
		for (int i = 0; i < v->count; i++) {
			const gm_mpoint *p = &v->pts[i];
			OUT("%d\t%d\t%d\t%d\t%d\t0\t0\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n", p->type, p->x, p->y, p->angle,
			    p->band, p->d[0], p->d[1], p->d[2], p->d[3], p->e[0], p->e[1], p->e[2], p->e[3], p->e[4], p->e[5]);
		}
		OUT("end view\n");
	}
	for (int hi = 1; hi < t->n; hi++)
		for (int lo = 0; lo < hi; lo++) {
			const int32_t *L = t->link[lo][hi];
			OUT("link %d %d %d %d %d %d %d %d %d\n", lo, hi, t->lflag[lo][hi], L[0], L[1], L[2], L[3], L[4], L[5]);
		}
	OUT("end\n");
#undef OUT
	return len < cap ? (int)len : -1;
}
