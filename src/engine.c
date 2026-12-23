/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module I: the engine behind the matchd protocol (SPEC/I.md v1, protocol/Protocol.md).
 * One gm_engine is one engine process: request in, reply out; P, F, M and T do the work.
 * There is no learning: step 7 of IDENTIFY (I.md §5) is not done, and IDENTIFY never returns a template. */
#include "gm168clean.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAME 10240
#define TARGET 12  /* ЦЕЛЬ, default */
#define QMIN 25
#define CMIN 65
#define PMAX 85
#define NMAX 32
#define FEATCAP (64 * 1024)
#define TPLCAP (2 * 1024 * 1024)  /* GMTPL 2 of a full template is about 1.2 MB */

enum { OP_INIT = 1, OP_QUALITY, OP_EBEGIN, OP_EADD, OP_EFINISH, OP_IDENTIFY, OP_PING };

struct gm_engine {
	int init;              /* иниц */
	uint8_t dark[FRAME];   /* ТК */
	gm_pp *pp;             /* Сп */
	gm_feat *feat;         /* Из and Пр* (F.md §6.1, §6.2) */
	int history;           /* Н */
	int session;           /* Сеанс ≠ «нет» */
	int count, ovA, ovB;   /* Сеанс.count, ovA, ovB (target = ЦЕЛЬ) */
	int sc;                /* сч */
	gm_mtpl *tpl;          /* Ш of the session */
	gm_mtpl *cand, *chk;   /* candidate in IDENTIFY; scratch for validation */
	gm_mprobe *probe, *pr; /* Пр after F; working copy given to M */
	gm_feature *f;
	char *text;            /* GMTPL / GMFEAT text */
	uint8_t *out;          /* reply payload */
	uint32_t outlen;
	uint8_t img[GM_N];
	char version[96];      /* V */
	int target;            /* ЦЕЛЬ */
	int veto;              /* mode of the veto layer, GM_M_VETO_* */
};

static const char *const veto_names[] = { "own", "none" };

/* V: the text is the one this engine has always answered without learning. It does not name the mode
 * of the veto layer, so the two modes answer the same bytes while the layer is empty. */
static void set_version(gm_engine *e)
{
	snprintf(e->version, sizeof e->version, "gm168-clean engine 0.8 (I.md v1, learning off)");
}

int gm_engine_set_veto(gm_engine *e, const char *mode)
{
	for (int i = 0; i < 2; i++)
		if (mode && !strcmp(mode, veto_names[i])) {
			e->veto = i;
			return 0;
		}
	return -1;
}

gm_engine *gm_engine_new(void)
{
	gm_engine *e = calloc(1, sizeof *e);
	if (!e) return NULL;
	e->feat = gm_feat_new();
	e->tpl = malloc(sizeof *e->tpl);
	e->cand = malloc(sizeof *e->cand);
	e->chk = malloc(sizeof *e->chk);
	e->probe = malloc(sizeof *e->probe);
	e->pr = malloc(sizeof *e->pr);
	e->f = malloc(sizeof *e->f);
	e->text = malloc(TPLCAP + 1);
	e->out = malloc(16 + TPLCAP);
	e->veto = GM_M_VETO_OWN;
	set_version(e);
	e->target = TARGET;
	if (!e->feat || !e->tpl || !e->cand || !e->chk || !e->probe || !e->pr || !e->f || !e->text || !e->out) {
		gm_engine_free(e);
		return NULL;
	}
	return e;
}

int gm_engine_set_target(gm_engine *e, int target)
{
	if (target < 1 || target > GM_T_CAP) return -1;
	e->target = target;
	return 0;
}

void gm_engine_free(gm_engine *e)
{
	if (!e) return;
	gm_pp_free(e->pp);
	gm_feat_free(e->feat);
	free(e->tpl), free(e->cand), free(e->chk), free(e->probe), free(e->pr), free(e->f), free(e->text), free(e->out);
	free(e);
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int usable(int q, int cov) { return q >= QMIN && cov >= CMIN; }  /* ПРИГ */

/* P on a protocol frame (u16 little endian). */
static int run_p(gm_engine *e, const uint8_t *frame, int *q, int *cov)
{
	uint16_t raw[GM_N];
	for (int i = 0; i < GM_N; i++) raw[i] = (uint16_t)(frame[2 * i] | frame[2 * i + 1] << 8);
	return gm_pp_frame(e->pp, raw, e->img, q, cov);
}

/* F on the last P image; the feature as M and T read it (FORMATS §7.2, the same path as the vectors). */
static int run_f(gm_engine *e, int q, int cov, int mode, gm_mprobe *p)
{
	gm_feat_extract(e->feat, e->img, q, cov, mode, e->f);
	if (gm_feat_format(e->f, e->text, FEATCAP) < 0 || gm_mprobe_parse(e->text, p)) return -1;
	memcpy(p->img, e->img, GM_N);
	memcpy(p->vote, e->f->vote, GM_N);
	return 0;
}

/* GMTPL text of the canonical form of t into e->text (GMTPL 3 when frozen > 0); length or −1. */
static int tpl_text(gm_engine *e, const gm_mtpl *t)
{
	return gm_mtpl_format(t, e->text, TPLCAP + 1);
}

/* I.md §6: the bytes must be GMTPL 2 or GMTPL 3 that serialises back to themselves, in a state the
 * engine could have produced. For the three scalars of GMTPL 3 (FORMATS §7.1К; Fз = frozen,
 * Ук = ring, Rк = ring_size) the accepted states are those accepted before:
 * 1 ≤ Fз ≤ N, 0 ≤ Rк, Fз + Rк = N; Rк > 0: 0 ≤ Ук < Rк, Rк = 0: Ук = 0; order is the identity.
 * This engine writes Fз = N, Ук = 0, Rк = 0 and never reads the scalars after this check. Fills e->cand. */
static int tpl_valid(gm_engine *e, const uint8_t *b, uint32_t n)
{
	int v3 = n >= 8 && !memcmp(b, "GMTPL 3\n", 8);
	if (n > TPLCAP || n < 8 || (!v3 && memcmp(b, "GMTPL 2\n", 8)) || memchr(b, 0, n)) return 0;
	memcpy(e->text, b, n);
	e->text[n] = 0;
	gm_mtpl *t = e->cand;
	if (gm_mtpl_parse(e->text, t)) return 0;
	int N = t->n;
	if (t->canonical != 1 || t->half != 1 || t->capacity != 50 || t->max_points != 120 || N < 1 || N > 50) return 0;
	if (t->ref < -1 || t->ref >= N || (t->learn != 0 && t->learn != 1) || t->learn_count < 0) return 0;
	if (v3) {
		int F = t->frozen, R = t->ring_size, P = t->ring;
		if (F < 1 || F > N || R < 0 || F + R > GM_T_CAP || N > F + R) return 0;
		if (R > 0 ? P < 0 || P >= R || F + P > N : P != 0) return 0;
		if (F + R != N) return 0;
		for (int k = 0; k < N; k++)
			if (t->order[k] != k) return 0;
	}
	int seen[GM_M_MAXV] = { 0 };
	for (int i = 0; i < N; i++) {
		if (t->order[i] < 0 || t->order[i] >= N || seen[t->order[i]]++) return 0;
		const gm_mview *v = &t->v[i];
		if (v->count < 1 || v->count > 120 || (v->group != 0 && v->group != 1)) return 0;
		if (t->ref == -1 && v->group) return 0;  /* T never pairs group 1 with ref = −1; M's ЛИНК and МОЗ need ref */
	}
	for (int j = 1; j < N; j++)
		for (int i = 0; i < j; i++) {
			int fl = t->lflag[i][j];
			if (fl != -1 && fl != 0 && fl != 2 && fl < 5) return 0;
		}
	int len = gm_mtpl_format(t, (char *)e->out, TPLCAP + 1);  /* e->out is free during parsing */
	return len == (int)n && !memcmp(e->out, b, n);
}

/* ---------------------------------------------------------------------------------------------- */

static int op_init(gm_engine *e, const uint8_t *pl, uint32_t len)
{
	if (len != FRAME) return 1;
	if (e->init) {
		if (memcmp(pl, e->dark, FRAME)) return 1;
	} else {
		uint16_t dark[GM_N];
		for (int i = 0; i < GM_N; i++) dark[i] = (uint16_t)(pl[2 * i] | pl[2 * i + 1] << 8);
		e->pp = gm_pp_new(dark);
		if (!e->pp) {
			static const char msg[] = "dark frame rejected";
			memcpy(e->out, msg, sizeof msg - 1);
			e->outlen = sizeof msg - 1;
			return 3;
		}
		memcpy(e->dark, pl, FRAME);
		e->init = 1;
	}
	e->outlen = (uint32_t)strlen(e->version);
	memcpy(e->out, e->version, e->outlen);
	return 0;
}

static int op_quality(gm_engine *e, const uint8_t *pl, uint32_t len)
{
	int q, cov;
	if (len != FRAME) return 1;
	if (run_p(e, pl, &q, &cov)) return 3;
	e->out[0] = (uint8_t)q, e->out[1] = (uint8_t)cov, e->out[2] = (uint8_t)usable(q, cov), e->out[3] = 0;
	e->outlen = 4;
	return 0;
}

static int op_ebegin(gm_engine *e)
{
	/* КОНЕЦ of a previous session: nothing to free, the template is overwritten */
	gm_t_start(e->tpl);
	e->session = 1;
	e->count = e->ovA = e->ovB = 0;
	e->sc = 0;
	e->out[0] = (uint8_t)e->target, e->out[1] = e->out[2] = e->out[3] = 0;
	e->outlen = 4;
	return 0;
}

static int op_eadd(gm_engine *e, const uint8_t *pl, uint32_t len)
{
	int q, cov;
	if (len != FRAME + 4 || !e->session) return 1;
	int force = pl[FRAME];
	if (run_p(e, pl, &q, &cov)) return 3;
	uint8_t *r = e->out;
	r[0] = (uint8_t)q, r[1] = (uint8_t)cov, r[2] = (uint8_t)e->sc, r[3] = (uint8_t)e->target;
	r[4] = r[5] = r[6] = r[7] = 0;
	e->outlen = 8;
	if (!usable(q, cov)) return 4;
	if (e->count < e->target) {  /* step 5: «цель набрана» skips F and ОБРАЗЕЦ */
		if (run_f(e, q, cov, GM_FEAT_ENROLL, e->pr)) return 3;
		int a, b;
		if (gm_t_add(e->tpl, &e->pr->f, &a, &b)) return 3;  /* «отказ» */
		e->count++;
		e->ovA = a, e->ovB = b;
	}
	r[4] = (uint8_t)e->ovA, r[5] = (uint8_t)e->ovB;
	if (!force && e->sc > 0 && (r[4] > PMAX || r[5] > PMAX)) {  /* дубликат: ОТМЕНА */
		gm_t_drop(e->tpl);
		e->count--;
		return 6;
	}
	e->sc++;
	r[2] = (uint8_t)e->sc;
	return 0;
}

static int op_efinish(gm_engine *e)
{
	if (!e->session || e->sc < 1) return 1;
	memcpy(e->chk, e->tpl, sizeof *e->chk);  /* ИТОГ: КАНОН of a copy */
	e->chk->frozen = e->chk->n;  /* GMTPL 3 with Fз = N, Ук = 0, Rк = 0 */
	e->chk->ring = e->chk->ring_size = 0;
	gm_t_canon(e->chk);  /* with frozen > 0 also order = identity */
	int len = tpl_text(e, e->chk);
	e->session = 0;
	e->sc = 0;
	if (len < 0) return 3;
	memcpy(e->out, e->text, (size_t)len);
	e->outlen = (uint32_t)len;
	return 0;
}

static int op_identify(gm_engine *e, const uint8_t *pl, uint32_t len)
{
	int q, cov;
	if (len < FRAME + 8) return 1;
	int lq = pl[FRAME];
	uint32_t n = get32(pl + FRAME + 4);
	if (n < 1 || n > NMAX) return 1;
	if (run_p(e, pl, &q, &cov)) return 3;

	/* step 3: every record before F and M */
	uint32_t off[NMAX], sz[NMAX], pos = FRAME + 8;
	for (uint32_t j = 0; j < n; j++) {
		if (len - pos < 4) return 5;
		uint32_t d = get32(pl + pos);
		pos += 4;
		if (d == 0 || d > len - pos) return 5;
		if (!tpl_valid(e, pl + pos, d)) return 5;
		off[j] = pos, sz[j] = d;
		pos += d;
	}

	/* step 4: F once, continuing Пр* */
	if (run_f(e, q, cov, GM_FEAT_MATCH, e->probe)) return 3;

	int s = 0, idx = -1;
	gm_mctx kx;
	for (uint32_t j = 0; j < n; j++) {
		memcpy(e->text, pl + off[j], sz[j]);  /* valid (step 3): parse again from the request */
		e->text[sz[j]] = 0;
		if (gm_mtpl_parse(e->text, e->cand)) return 3;
		memcpy(e->pr, e->probe, sizeof *e->pr);
		e->pr->history = e->history;
		gm_match_set_veto(e->veto);
		if (gm_match(e->cand, e->pr, &e->history, s, &kx)) return 3;
		s = kx.score;
		if (s > 0) {
			idx = (int)j;
			break;
		}
	}
	if (idx >= 0) gm_feat_reset_match(e->feat);  /* step 8: Пр* := «отсутствует» */
	/* step 7 (learning) is not done: Lq is read and ignored, «обновлён» is always 0 */
	(void)lq;
	uint8_t *r = e->out;
	put32(r, (uint32_t)idx);
	put32(r + 4, (uint32_t)s);
	r[8] = (uint8_t)q, r[9] = (uint8_t)cov, r[10] = (uint8_t)usable(q, cov), r[11] = 0;
	e->outlen = 12;
	return 0;
}

int gm_engine_call(gm_engine *e, uint32_t op, const uint8_t *pl, uint32_t len, const uint8_t **out, uint32_t *outlen)
{
	int st;
	e->outlen = 0;
	if (op == OP_PING) st = 0;
	else if (op == OP_INIT) st = op_init(e, pl, len);
	else if (!e->init) st = 2;
	else if (op == OP_QUALITY) st = op_quality(e, pl, len);
	else if (op == OP_EBEGIN) st = op_ebegin(e);
	else if (op == OP_EADD) st = op_eadd(e, pl, len);
	else if (op == OP_EFINISH) st = op_efinish(e);
	else if (op == OP_IDENTIFY) st = op_identify(e, pl, len);
	else st = 1;
	if (st == 1 || st == 2 || st == 5 || (st == 3 && op != OP_INIT && op != OP_EADD)) e->outlen = 0;
	*out = e->out;
	*outlen = e->outlen;
	return st;
}
