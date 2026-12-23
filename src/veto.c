/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* The veto layer of module M (src/veto.h). The mode `none` lets every comparison through; the mode `own`
 * applies this project's rules, each in the function of its place. There is one rule, R5, at view_overlap
 * (DECISIONS, "The veto layer", V-17; it replaced V-15, V-12, V-9 and V-6); the other places are empty. */
#include "veto.h"
#include "gm168clean.h"

#include <stddef.h>

static int mode = GM_M_VETO_OWN;
static gm_veto_trace_fn trace_fn;
static void *trace_user;

void gm_match_set_veto(int m) { mode = m; }

void gm_veto_set_trace(gm_veto_trace_fn fn, void *user)
{
	trace_fn = fn;
	trace_user = user;
}

/* The inputs of each place: the fit, then the fields of the place, in the order of the trace. */
typedef struct { const char *name; size_t off; } col;
#define FIT(n) { #n, offsetof(gm_veto_fit, n) },
#define VW(n) { #n, offsetof(gm_veto_view, n) }
#define FR(n) { #n, offsetof(gm_veto_frame, n) },
static const col fit_cols[] = { GM_VETO_FIT(FIT) };
static const col cascade_cols[] = { VW(strong), VW(weak) };
static const col overlap_cols[] = { VW(area_x100), VW(level), VW(caller_level), VW(views_refused) };
static const col flags_cols[] = { VW(strong), VW(weak), VW(probe_level), VW(caller_level), VW(ratio) };
static const col changed_cols[] = { VW(vote_pct) };
static const col frame_cols[] = { GM_VETO_FRAME(FR) };

#define NFIT (sizeof fit_cols / sizeof fit_cols[0])
#define LEN(a) (sizeof(a) / sizeof(a)[0])
#define MAXCOL 48

enum { P_CASCADE, P_OVERLAP, P_FLAGS, P_CHANGED, P_FRAME, NPOINT };
static const struct {
	const char *name;
	int fit;  /* the place gets a fit */
	const col *cols;
	size_t n;
} points[NPOINT] = {
	{ "after_cascade", 1, cascade_cols, LEN(cascade_cols) }, { "view_overlap", 1, overlap_cols, LEN(overlap_cols) },
	{ "view_flags", 1, flags_cols, LEN(flags_cols) },        { "view_changed", 1, changed_cols, LEN(changed_cols) },
	{ "frame_strong", 0, frame_cols, LEN(frame_cols) },
};

static const char *point_names[NPOINT][MAXCOL + 1];

const char *const *gm_veto_point(int i, const char **name)
{
	if (i < 0 || i >= NPOINT) return NULL;
	const char **nm = point_names[i];
	size_t k = 0;
	if (points[i].fit)
		for (size_t j = 0; j < NFIT; j++) nm[k++] = fit_cols[j].name;
	for (size_t j = 0; j < points[i].n; j++) nm[k++] = points[i].cols[j].name;
	nm[k] = NULL;
	if (name) *name = points[i].name;
	return nm;
}

static inline int64_t at(const void *s, size_t off) { return *(const int64_t *)(const void *)((const char *)s + off); }

/* Every call of a place is reported to the trace, in either mode, before the place decides. */
static void trace(int p, int view, const gm_veto_fit *f, const void *rest)
{
	if (!trace_fn) return;
	int64_t val[MAXCOL];
	int n = 0;
	if (points[p].fit)
		for (size_t j = 0; j < NFIT; j++) val[n++] = at(f, fit_cols[j].off);
	for (size_t j = 0; j < points[p].n; j++) val[n++] = at(rest, points[p].cols[j].off);
	gm_veto_call c = { points[p].name, view, n, gm_veto_point(p, NULL), val };
	trace_fn(trace_user, &c);
}

void gm_veto_after_cascade(int view, const gm_veto_fit *f, const gm_veto_view *v, int *strong, int *weak)
{
	trace(P_CASCADE, view, f, v);
	if (mode == GM_M_VETO_NONE) return;
	/* own rules: none yet */
	(void)strong;
	(void)weak;
}

/* Rule R5, "enough evidence" (DECISIONS V-17; it replaced R4 of V-15). The evidence that a view shows the
 * same finger is one sum,
 *     E = agree_ones + 3 * pairs_first + 2 * pairs,
 * and the view is refused when E < 484.
 * Why. Different fingers of one hand have ridges of similar width and flow, so an alignment with another
 * finger can agree fairly well over the common area; what it lacks are point pairs. Neither quantity
 * separates the fingers alone: impostor views reach agree_ones 430 with 3 pairs, and 13 pairs with
 * agree_ones 402. What none of them has is both. So a view with few pairs must have ridges that agree far
 * better than those of any other finger measured, and a view with ordinary ridges must have many pairs;
 * each pair of the first search is worth 3 points of agreement, each pair of the final alignment 2.
 * R4 was a staircase in the same two quantities; its corner (5 pairs, agree_ones 424) was where an impostor
 * passed on the live sensor.
 * ones is not measured (zeros = ones = 0) when the matcher's first check already judged the view strong over a
 * large area; agree, the same measure on the other ridge plane, then stands in for it.
 * Monotone: fewer pairs or lower agreement never turns a refusal into a pass. The weights and the threshold
 * come from tools/veto-fit.py; the highest impostor view measured has E = 474. They can be set at build time
 * only to measure other values (-DR5_...). */
#ifndef R5_W_FIRST
#define R5_W_FIRST 3
#endif
#ifndef R5_W_PAIRS
#define R5_W_PAIRS 2
#endif
#ifndef R5_EVIDENCE_MIN
#define R5_EVIDENCE_MIN 484
#endif

int gm_veto_view_overlap(int view, const gm_veto_fit *f, const gm_veto_view *v)
{
	trace(P_OVERLAP, view, f, v);
	if (mode == GM_M_VETO_NONE) return 0;
	int64_t ridges = f->zeros || f->ones ? f->agree_ones : 2 * f->agree;
	return ridges + R5_W_FIRST * f->pairs_first + R5_W_PAIRS * f->pairs < R5_EVIDENCE_MIN;
}

void gm_veto_view_flags(int view, const gm_veto_fit *f, const gm_veto_view *v, int *strong, int *weak)
{
	trace(P_FLAGS, view, f, v);
	if (mode == GM_M_VETO_NONE) return;
	/* own rules: none yet */
	(void)strong;
	(void)weak;
}

int gm_veto_view_changed(int view, const gm_veto_fit *f, const gm_veto_view *v)
{
	trace(P_CHANGED, view, f, v);
	if (mode == GM_M_VETO_NONE) return 0;
	/* own rules: none yet */
	return 0;
}

int gm_veto_frame_strong(int view, const gm_veto_frame *fr)
{
	trace(P_FRAME, view, NULL, fr);
	if (mode == GM_M_VETO_NONE) return 0;
	/* own rules: none yet */
	return 0;
}
