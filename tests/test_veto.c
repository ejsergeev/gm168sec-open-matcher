/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* The rules of the veto layer (src/veto.c) on hand-written quantities: rule R5 at view_overlap at and
 * around its threshold, its monotony, the stand-in for ones when it was not measured, the other places
 * doing nothing, and the mode none refusing nothing. */
#include "gm168clean.h"
#include "../src/veto.h"

#include <stdio.h>

static int fails;

static void expect(const char *what, int got, int want)
{
	if (got != want) {
		printf("FAIL %s: got %d, want %d\n", what, got, want);
		fails++;
	}
}

static gm_veto_fit fit(int pairs_first, int pairs, int agree, int zeros, int ones)
{
	gm_veto_fit f = { 0 };
	f.pairs_first = pairs_first;
	f.pairs = pairs;
	f.score = 228;
	f.agree = agree;
	f.zeros = zeros;
	f.ones = ones;
	f.agree_ones = agree + ones;
	f.cover = 80;
	f.near_pct = 50;
	f.pair_pct = 20;
	return f;
}

static int overlap(const gm_veto_fit *f)
{
	gm_veto_view v = { 0 };
	return gm_veto_view_overlap(3, f, &v);
}

int main(void)
{
	/* E = agree + ones + 3 * pairs_first + 2 * pairs; refused below 484 */
	static const struct { int pairs_first, pairs, agree, zeros, ones, own; } r5[] = {
		{ 10, 12, 215, 150, 215, 0 },  /* 484 */
		{ 9, 12, 215, 150, 215, 1 },   /* 481: one pair of the first search fewer */
		{ 10, 11, 215, 150, 215, 1 },  /* 482: one pair of the final alignment fewer */
		{ 10, 12, 214, 150, 215, 1 },  /* 483: one point of either plane fewer */
		{ 10, 12, 215, 150, 214, 1 },
		/* few pairs: the best ridges of another finger do not save the view */
		{ 3, 6, 216, 160, 214, 1 },    { 5, 6, 215, 150, 215, 1 },
		/* many pairs with ordinary ridges, and the reverse */
		{ 20, 22, 200, 130, 190, 0 },  { 6, 8, 230, 170, 220, 0 },
		{ 13, 16, 202, 130, 190, 1 },
		/* ones not measured: agree stands in for it */
		{ 10, 12, 215, 0, 0, 0 },      { 10, 12, 214, 0, 0, 1 },
		/* zeros measured, ones really 0: no stand-in */
		{ 10, 12, 215, 1, 0, 1 },
		{ 0, 0, 0, 0, 0, 1 },
	};
	for (int mode = GM_M_VETO_OWN; mode <= GM_M_VETO_NONE; mode++) {
		int own = mode == GM_M_VETO_OWN;
		gm_match_set_veto(mode);
		for (size_t i = 0; i < sizeof r5 / sizeof r5[0]; i++) {
			gm_veto_fit f = fit(r5[i].pairs_first, r5[i].pairs, r5[i].agree, r5[i].zeros, r5[i].ones);
			char what[128];
			snprintf(what, sizeof what, "%s view_overlap pairs_first %d pairs %d agree %d zeros %d ones %d", own ? "own" : "none",
				 r5[i].pairs_first, r5[i].pairs, r5[i].agree, r5[i].zeros, r5[i].ones);
			expect(what, overlap(&f), own ? r5[i].own : 0);
		}
		/* monotone: a view that passes still passes with more of any one quantity */
		for (int p = 0; p <= 30; p += 3)
			for (int q = 0; q <= 30; q += 3)
				for (int a = 190; a <= 240; a += 5)
					for (int o = 180; o <= 240; o += 5) {
						gm_veto_fit f = fit(p, q, a, 150, o);
						if (overlap(&f)) continue;
						gm_veto_fit g[4] = { fit(p + 1, q, a, 150, o), fit(p, q + 1, a, 150, o), fit(p, q, a + 1, 150, o),
								     fit(p, q, a, 150, o + 1) };
						for (int k = 0; k < 4; k++) expect("monotone", overlap(&g[k]), 0);
					}
		/* the empty places: verdicts unchanged, nothing refused */
		gm_veto_fit f = fit(3, 6, 200, 130, 190);
		gm_veto_view v = { .strong = 2, .weak = 1 };
		int strong = 2, weak = 1;
		gm_veto_after_cascade(0, &f, &v, &strong, &weak);
		gm_veto_view_flags(0, &f, &v, &strong, &weak);
		expect("after_cascade/view_flags keep strong", strong, 2);
		expect("after_cascade/view_flags keep weak", weak, 1);
		expect("a verdict does not save a view", overlap(&f), own);
		expect("view_changed", gm_veto_view_changed(0, &f, &v), 0);
		gm_veto_frame fr = { 0 };
		fr.best_pairs_first = 4;
		fr.best_pair_pct = 9;
		expect("frame_strong", gm_veto_frame_strong(0, &fr), 0);
	}
	gm_match_set_veto(GM_M_VETO_OWN);
	printf("veto rules: %s\n", fails ? "FAILED" : "ok");
	return fails != 0;
}
