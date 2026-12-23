/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* The veto layer of module M: the places where a comparison that the matcher would accept can still be
 * refused, and the quantities each place is given. The layer is this project's own; its rules are in
 * src/veto.c (one rule, at view_overlap). The lists below are the single definition of the inputs: the
 * structures, the names of the trace (gm_veto_set_trace) and the columns of `gm168-accuracy --features`
 * are all made from them. */
#ifndef GM168CLEAN_VETO_H
#define GM168CLEAN_VETO_H

#include <stdint.h>

/* One alignment of the probe on one view of the template.
 *   pairs_first    point pairs found by the first search (after its corrections, at most 31)
 *   pairs          point pairs of the final alignment
 *   score          score of the agreement of the ridge planes, 128 = undecided
 *   agree          agreement ratio of the ridge planes in the common area, 0..256
 *   cover          size of the common area, 137 = the whole window
 *   zeros, ones    second plane: agreement over the cells where either side is 0 / is 1, 0..256
 *   agree_ones     agree + ones
 *   near_pct       probe points inside the view's window that have a view point nearby, %
 *   pair_pct       pairs relative to the probe points inside the view's window, %
 *   skew           1 if the alignment is skewed beyond the first limit
 *   distort        number of distortion marks of the alignment (scale, skew, strong skew), 0..3
 *   probe_quality, view_quality, quality_sum (their sum), probe_coverage: the values of P
 *   agree_net      agree − 3·distort
 *   ones_net       ones − 3·distort
 *   net_sum        agree_net + ones_net
 *   total          score + agree + ones
 *   total_net      score + agree_net + ones_net */
#define GM_VETO_FIT(X) \
	X(pairs_first) X(pairs) X(score) X(agree) X(cover) X(zeros) X(ones) X(agree_ones) X(near_pct) X(pair_pct) \
	X(skew) X(distort) X(probe_quality) X(view_quality) X(quality_sum) X(probe_coverage) X(agree_net) \
	X(ones_net) X(net_sum) X(total) X(total_net)

/* What else the places inside the loop over the views are given.
 *   strong, weak     the two verdicts on the view so far: strong 0..2, weak 0 or 1
 *   area_x100        100 · the number of window cells that the alignment maps into the other window
 *                    (the larger of the two directions); the window has 5120 cells
 *   level            the larger of the probe's level and the level of the probe and view combined
 *   probe_level      level taken from the probe alone, 0..5
 *   caller_level     strictness asked by the caller of M; this engine always passes 0
 *   views_refused    views that the overlap place has refused so far in this call
 *   ratio            reserved input of the flags place; the matcher passes 0
 *   vote_pct         share of the probe image that the vote map marks, % */
#define GM_VETO_VIEW(X) \
	X(strong) X(weak) X(area_x100) X(level) X(probe_level) X(caller_level) X(views_refused) X(ratio) X(vote_pct)

/* What the place after the loop is given.
 *   strict_class     0..2, from caller_level, the probe's level and the history of refusals
 *   quality_gap      mean quality of the views − quality of the probe
 *   new_area         cells of the probe's mask (40 × 32) that no grouped view covers; −1 without a
 *                    grouped match
 *   vote_class       0..2, from vote_pct
 *   vote_pct         as above
 *   strong_on_base   1 if a view in its initial state was accepted strongly
 *   caller_extra     further scalar of the caller of M; this engine always passes 0
 *   points_lost_pct  probe points removed in this call, % of those it had
 *   points_outside   probe points expected outside the common area of the best alignment
 *   points_margin    points_outside − the number of points removed
 *   best_ones, best_agree, best_pairs_first, best_pair_pct: the best alignment, named as in the fit */
#define GM_VETO_FRAME(X) \
	X(strict_class) X(quality_gap) X(new_area) X(vote_class) X(vote_pct) X(strong_on_base) X(caller_extra) \
	X(points_lost_pct) X(points_outside) X(points_margin) X(best_ones) X(best_agree) X(best_pairs_first) \
	X(best_pair_pct)

#define GM_VETO_FIELD(n) int64_t n;
typedef struct { GM_VETO_FIT(GM_VETO_FIELD) } gm_veto_fit;
typedef struct { GM_VETO_VIEW(GM_VETO_FIELD) } gm_veto_view;
typedef struct { GM_VETO_FRAME(GM_VETO_FIELD) } gm_veto_frame;
#undef GM_VETO_FIELD

/* The places. `view` is the number of the view in the template. Each is given the whole gm_veto_view;
 * the fields that matter at a place are listed with it, the others are 0 there.
 *
 * after_cascade: the view has its verdicts from the acceptance cascade (strong, weak). The place may
 * lower *strong and *weak. */
void gm_veto_after_cascade(int view, const gm_veto_fit *f, const gm_veto_view *v, int *strong, int *weak);
/* view_overlap: area_x100, level, caller_level, views_refused. Returns 1 to refuse the view; the
 * matcher then counts it in views_refused and goes to the next view. */
int gm_veto_view_overlap(int view, const gm_veto_fit *f, const gm_veto_view *v);
/* view_flags: strong, weak, probe_level, caller_level, ratio. The place may lower *strong and *weak. */
void gm_veto_view_flags(int view, const gm_veto_fit *f, const gm_veto_view *v, int *strong, int *weak);
/* view_changed: only for a view that is not in its initial state, once the view counts as agreeing;
 * vote_pct. Returns 1 to refuse the view. */
int gm_veto_view_changed(int view, const gm_veto_fit *f, const gm_veto_view *v);
/* frame_strong: after the loop, when the call still holds a strong accept. `view` is the view of the
 * best alignment, −1 if there is none. Returns 1 to take the strong accept away. */
int gm_veto_frame_strong(int view, const gm_veto_frame *fr);

#endif
