/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-clean: independent matcher for Goodix GM168SEC — public interface. */
#ifndef GM168CLEAN_H
#define GM168CLEAN_H

#include <stdint.h>

#define GM_W 80
#define GM_H 64
#define GM_N (GM_W * GM_H)

/* Module P: frame preprocessor (SPEC/P.md v5). */

#define GM_PP_OK          0
#define GM_PP_UNDERFILL   10666
#define GM_PP_SUSPICIOUS  30001
#define GM_PP_ARTIFACTS   50001

typedef struct gm_pp gm_pp;

/* Start a session from a dark frame. Returns NULL if the dark frame fails the 85 % fill check.
 * The dark frame is the whole state of a session: P processes every frame on its own, so the result
 * for a frame does not depend on the frames processed before it. */
gm_pp *gm_pp_new(const uint16_t dark[GM_N]);
void gm_pp_free(gm_pp *s);

/* Process one raw frame. Returns rc; img, quality and coverage are always filled (rc 10666: zeros).
 * Not reentrant: uses static work buffers. */
int gm_pp_frame(const gm_pp *s, const uint16_t raw[GM_N], uint8_t img[GM_N], int *quality, int *coverage);

/* Module F: feature extraction (SPEC/F.md v1). */

#include <stddef.h>

#define GM_FEAT_ENROLL   0
#define GM_FEAT_MATCH    1
#define GM_FEAT_MAXPTS   120
#define GM_FEAT_COH      180

typedef struct {
	uint8_t type;      /* 0/1 (6.5) */
	uint16_t x, y;     /* Q8, rounded to 1/16 pixel (6.9) */
	int16_t angle;     /* Q12 */
	uint8_t band;      /* 0, 1 = top, 2 = bottom (6.9) */
	int8_t flag;       /* −1, 0, 2, 3 (6.8, Ф8, Ф14) */
	uint8_t nbr;       /* Ф14 */
	uint32_t d[4];     /* Ф12 */
	uint32_t e[6];     /* Ф12 */
} gm_anchor;

typedef struct {
	int mode, quality, coverage;
	int count, count0, level, pos, dens, neg;
	uint8_t hi[(GM_W / 2) * (GM_H / 2)], lo[(GM_W / 2) * (GM_H / 2)], orient[(GM_W / 2) * (GM_H / 2)];
	uint8_t roi[(GM_W / 4) * (GM_H / 4)];
	gm_anchor pts[GM_FEAT_MAXPTS];
	uint8_t coh[GM_FEAT_COH];
	uint8_t vote[GM_N];  /* Ф8 class map 255/128/0, all 0 if Ф8 stopped at step 1 (M.md §6.7.1) */
} gm_feature;

typedef struct gm_feat gm_feat;

/* F state (F.md §6): enrolment history and the verification state, both zero at start. */
gm_feat *gm_feat_new(void);
void gm_feat_free(gm_feat *st);
/* Back to the initial state (process restart, §6.3 "fresh"). */
void gm_feat_reset(gm_feat *st);
/* Drop the verification feature state only (§6.2: done by I after a successful match). */
void gm_feat_reset_match(gm_feat *st);

/* Extract the feature of one P output image (with its quality and coverage). mode is
 * GM_FEAT_ENROLL or GM_FEAT_MATCH. Returns 0. */
int gm_feat_extract(gm_feat *st, const uint8_t img[GM_N], int quality, int coverage, int mode, gm_feature *f);

/* GMFEAT text (FORMATS §6). Returns the length, or −1 if cap is too small (16 KiB is enough). */
int gm_feat_format(const gm_feature *f, char *buf, size_t cap);

/* Module M: matching (SPEC/M.md v3, identification, sensor type 24). */

#define GM_M_MAXV  50    /* views per template (capacity) */
#define GM_M_MAXP  180   /* points per feature (Ω is 180 × 180) */
#define GM_M_SPARE 20
#define GM_M_ERR_NODATA (-1)

typedef struct {
	int type, x, y, angle, band, flag, nbr;
	uint32_t d[4], e[6];
} gm_mpoint;

/* A view of a template, a spare cell, or the feature part of a probe. */
typedef struct {
	int count, count0, quality, coverage, level, rotation;
	int group, link_base, state, hits, seq;  /* views */
	uint8_t hi[1280], lo[1280], orient[1280], roi[320];
	gm_mpoint pts[GM_M_MAXP];
} gm_mview;

typedef struct {
	int half, capacity, max_points, n, ref, learn, learn_count, canonical, hits_total;
	int frozen, ring, ring_size;  /* the three scalars of GMTPL 3 (FORMATS §7.1К); frozen = 0: GMTPL 2 */
	int order[GM_M_MAXV];
	gm_mview v[GM_M_MAXV];
	int32_t link[GM_M_MAXV][GM_M_MAXV][6];  /* Λ(i, j), i < j */
	int32_t lflag[GM_M_MAXV][GM_M_MAXV];    /* f(i, j), i < j (T.md §0.3; M does not read it) */
	gm_mview spare[GM_M_SPARE];
	int age[GM_M_SPARE];
} gm_mtpl;

typedef struct {
	gm_mview f;
	int pos, dens, neg, history;
	uint8_t coh[GM_M_MAXP];
	uint8_t img[GM_N], vote[GM_N];
	int kept[GM_M_MAXP];  /* original index of each point (changes only in В5) */
} gm_mprobe;

typedef struct {
	int score, matched;
	struct { int st; int32_t A[6]; } rec[GM_M_MAXV];
	int best_v, best_raw;
	int32_t best_A[6];
	int bg_raw;
	int32_t bg_A[6];
	int anyGroup, accepted, strong, rot, p8;
} gm_mctx;

/* Text formats (FORMATS §7). Return 0 on success. GMTPL 2 and 3 are read (§7.1, §7.1К); a template is
 * written as GMTPL 3 when frozen > 0, otherwise as GMTPL 2. */
int gm_mtpl_parse(const char *text, gm_mtpl *t);
int gm_mtpl_format(const gm_mtpl *t, char *buf, size_t cap);  /* returns length or −1 */
int gm_mprobe_parse(const char *text, gm_mprobe *p);
/* One call of M (M.md §1.1): t, p and *history are updated in place. s_in is the input score cell.
 * Returns 0 or GM_M_ERR_NODATA. */
int gm_match(gm_mtpl *t, gm_mprobe *p, int *history, int s_in, gm_mctx *kx);
/* The veto layer of M (src/veto.h): the places where this project's own rules may refuse a comparison
 * that the matcher would accept. OWN (default) asks the layer; NONE goes past it. Process-wide; set it
 * before gm_match. */
#define GM_M_VETO_OWN  0
#define GM_M_VETO_NONE 1
void gm_match_set_veto(int mode);
/* Trace of the layer, for measurements: fn is called at every call of every place, in either mode, with
 * the name of the place, the view of the template (−1: none) and the n inputs of the place by name.
 * The data is valid during the call only. fn = NULL turns the trace off. Process-wide. */
typedef struct {
	const char *point;
	int view, n;
	const char *const *names;
	const int64_t *values;
} gm_veto_call;
typedef void (*gm_veto_trace_fn)(void *user, const gm_veto_call *c);
void gm_veto_set_trace(gm_veto_trace_fn fn, void *user);
/* Place number i (from 0): its name in *name and the NULL-terminated names of its inputs, in the order
 * of the trace; NULL when there is no place i. */
const char *const *gm_veto_point(int i, const char **name);
/* GMMRES text (FORMATS §7.3); t0/p0 are the template and probe before the call. */
int gm_mres_format(const gm_mtpl *t0, const gm_mtpl *t, const gm_mprobe *p0, const gm_mprobe *p,
		   const gm_mctx *kx, int history, char *buf, size_t cap);

/* Module T: template enrolment and canonical form (SPEC/T.md v1; no learning). The template state is
 * gm_mtpl (GMTPL, FORMATS §7.1); working fields (hits_total, spare cells) are not part of it. */

#define GM_T_FULL  1  /* ВНЕСТИ: template full */
#define GM_T_NOPTS 2  /* ВНЕСТИ: sample has no points */

void gm_t_start(gm_mtpl *t);                                           /* СТАРТ (template part) */
int gm_t_add(gm_mtpl *t, const gm_mview *sample, int *ovA, int *ovB);  /* ВНЕСТИ; 0 or GM_T_* */
void gm_t_drop(gm_mtpl *t);                                            /* СНЯТЬ */
void gm_t_canon(gm_mtpl *t);                                           /* КАНОН, in place */

#define GM_T_CAP 50  /* capacity of a template, views */

/* Module I: the engine of the matchd protocol (SPEC/I.md v1). One gm_engine is one engine process. */

typedef struct gm_engine gm_engine;

gm_engine *gm_engine_new(void);
/* Mode of the veto layer of M: "own" (default) or "none". Returns 0 or −1. */
int gm_engine_set_veto(gm_engine *e, const char *mode);
/* ЦЕЛЬ (I.md §0.1), 12 by default; 1..50. For measurements only. Returns 0 or −1. */
int gm_engine_set_target(gm_engine *e, int target);
void gm_engine_free(gm_engine *e);
/* One request (op, payload of len bytes; the caller enforces LMAX). Returns the status; *out and
 * *outlen give the reply payload, valid until the next call. */
int gm_engine_call(gm_engine *e, uint32_t op, const uint8_t *pl, uint32_t len, const uint8_t **out, uint32_t *outlen);

#endif
