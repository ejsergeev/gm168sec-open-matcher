/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-accuracy: accept rates over a sequence of recorded touches, enrolled and tried as a driver does.
 *
 *   gm168-accuracy --dark DARK --enroll DIR [--times FILE] [--gap S] [--enroll-all] [--target N]
 *                  [--veto V,V...] [--touches FILE] [--features FILE] [--impostor DIR]... NAME=DIR[,DIR...]...
 *
 * Touches. The frames of a directory are put in the order of their capture times and cut into touches
 * where two neighbours are more than S seconds apart (default 0.7). The time of a frame is its
 * modification time, or, with --times, the seconds that FILE gives for it: lines "PATH<TAB>SECONDS",
 * where PATH is the whole path of the frame or its last components. A frame that FILE does not list is
 * an error.
 * Enrolment (the protocol calls the driver libfprint-goodix-gm168sec makes). ENROLL_BEGIN; for each
 * touch, QUALITY of every frame; of the usable ones the best is taken (larger coverage, then quality;
 * the later one of equals), and only that frame goes to ENROLL_ADD. A touch without a usable frame is
 * skipped; a touch answered 4 or 6 (poor frame, duplicate) is lost and the enrolment goes on. At N accepted
 * touches (default 12), or at the end of the frames, ENROLL_FINISH.
 * Verification. Every frame goes to IDENTIFY in order, with the enrolled template as the only candidate. A
 * touch is accepted when one of its frames is. A driver stops at the first accepted frame; here the rest of
 * the touch is tried too, so that every frame counts as an attempt in the counts by frame.
 * --enroll-all is the former measurement, kept for comparison: name order, every frame offered to
 * ENROLL_ADD until the target is reached, every frame a touch of its own.
 *
 * A session NAME is a run of genuine attempts (its directories one after another). The template never
 * changes: the engine has no learning. Attempts answered 3 are counted apart. Impostor frames are tried
 * once, after the enrolment, on a fresh engine with the same template.
 * --veto runs the measurement under each mode of the veto layer given (own, none; default own).
 * --touches FILE writes one row per frame tried: veto, session, kind, name, accepted, score, touch. A genuine
 * row has its session NAME, an impostor row "enrol" as session. score is the score of the reply (0 or negative
 * when not accepted); touch is the number of the touch in its session, from 0.
 * --features FILE writes the inputs of the veto layer: one row per call of each place of the layer
 * while the frames are tried in the mode none (then --veto must contain none; without --veto it is
 * none alone). Columns: set (session NAME, or "enrol" for an impostor), role (genuine, impostor),
 * frame, checkpoint (0 for an impostor; for a genuine frame the quarters of the sessions before it),
 * view (view of the template, -1: none), point (the place), every input of every place by name ("-"
 * where the place has no such input), then frame_score and frame_accepted of the frame in the mode none
 * ("-" when the engine did not answer 0). The enrolment frames are not written.
 * Output (TSV): first the enrolment (genuine = frames used, genuine_touches = touches used,
 * touches_accepted = touches in the template), with the impostors; then each quarter of each session
 * (cut between touches): genuine frames, accepted, of them usable / accepted, mean and lowest score of the
 * accepted ones, answers 3, views of the template, impostor frames, accepted, highest score (as in the
 * first row), genuine touches, accepted, impostor touches, accepted. */
#include "gm168clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define FRAME 10240
#define TCAP (2 * 1024 * 1024)
#define MAXF 4096
#define MAXS 16

static uint8_t dark[FRAME], *pl;
static int target = 12;
static const uint8_t *rout;
static uint32_t rlen;

static int call(gm_engine *e, uint32_t op, uint32_t len) { return gm_engine_call(e, op, pl, len, &rout, &rlen); }

static int load(const char *p, uint8_t *buf)
{
	FILE *f = fopen(p, "rb");
	if (!f) return -1;
	size_t r = fread(buf, 1, FRAME, f);
	fclose(f);
	return r == FRAME ? 0 : -1;
}

/* A recorded frame: its path, capture time and the number of its touch in its list. */
typedef struct { char *path; double t; int touch; } shot;

static int enroll_all;     /* --enroll-all */
static double gap = 0.7;   /* --gap */
static struct { char *path; double t; } *times;  /* --times */
static int ntimes = -1;

static void times_open(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
	char line[4096];
	int cap = 0;
	ntimes = 0;
	while (fgets(line, sizeof line, f)) {
		char *tab = strchr(line, '\t'), *end;
		if (!tab || tab == line) { fprintf(stderr, "%s: line %d has no time\n", path, ntimes + 1); exit(2); }
		*tab = 0;
		if (ntimes == cap && !(times = realloc(times, (size_t)(cap = cap ? 2 * cap : 1024) * sizeof *times))) exit(1);
		times[ntimes].path = strdup(line);
		times[ntimes].t = strtod(tab + 1, &end);
		if (end == tab + 1) { fprintf(stderr, "%s: line %d has no time\n", path, ntimes + 1); exit(2); }
		ntimes++;
	}
	fclose(f);
}

static double time_of(const char *path)
{
	if (ntimes < 0) {
		struct stat st;
		if (stat(path, &st)) { fprintf(stderr, "cannot stat %s\n", path); exit(2); }
		return (double)st.st_mtim.tv_sec + 1e-9 * (double)st.st_mtim.tv_nsec;
	}
	size_t l = strlen(path);
	for (int i = 0; i < ntimes; i++) {
		size_t k = strlen(times[i].path);
		if (k <= l && !strcmp(path + l - k, times[i].path) && (k == l || path[l - k - 1] == '/')) return times[i].t;
	}
	fprintf(stderr, "no time for %s\n", path);
	exit(2);
}

static int by_name(const void *a, const void *b) { return strcmp(((const shot *)a)->path, ((const shot *)b)->path); }

static int by_time(const void *a, const void *b)
{
	double s = ((const shot *)a)->t, t = ((const shot *)b)->t;
	return s < t ? -1 : s > t ? 1 : by_name(a, b);
}

/* Regular files of dir, in order and cut into touches, appended to list. */
static int list_dir(const char *dir, shot *list, int n)
{
	DIR *d = opendir(dir);
	if (!d) { fprintf(stderr, "cannot open %s\n", dir); exit(2); }
	int n0 = n;
	struct dirent *de;
	while ((de = readdir(d))) {
		if (de->d_name[0] == '.') continue;
		if (n == MAXF) { fprintf(stderr, "more than %d frames\n", MAXF); exit(2); }
		size_t l = strlen(dir) + strlen(de->d_name) + 2;
		list[n].path = malloc(l);
		snprintf(list[n].path, l, "%s/%s", dir, de->d_name);
		list[n].t = enroll_all ? 0 : time_of(list[n].path);
		n++;
	}
	closedir(d);
	qsort(list + n0, (size_t)(n - n0), sizeof *list, enroll_all ? by_name : by_time);
	for (int i = n0; i < n; i++) {
		int same = i > n0 && !enroll_all && list[i].t - list[i - 1].t <= gap;
		list[i].touch = i == 0 ? 0 : list[i - 1].touch + !same;
	}
	return n;
}

static int touches_of(const shot *s, int n) { return n ? s[n - 1].touch + 1 : 0; }

static const char *veto = "own";
static FILE *tf;  /* --touches */

/* --features: the calls of the veto layer during one IDENTIFY are kept until its reply is known. */
#define MAXCOLS 96
#define MAXCALLS 1024
static FILE *ff;
static const char *cols[MAXCOLS];
static int ncols;
static struct { const char *point; int view; char has[MAXCOLS]; int64_t val[MAXCOLS]; } calls[MAXCALLS];
static int ncalls, collect, dropped;

static int col_of(const char *name)
{
	for (int i = 0; i < ncols; i++)
		if (!strcmp(cols[i], name)) return i;
	return -1;
}

static void on_call(void *user, const gm_veto_call *c)
{
	(void)user;
	if (!collect) return;
	if (ncalls == MAXCALLS) { dropped++; return; }
	calls[ncalls].point = c->point;
	calls[ncalls].view = c->view;
	memset(calls[ncalls].has, 0, sizeof calls[ncalls].has);
	for (int i = 0; i < c->n; i++) {
		int k = col_of(c->names[i]);
		calls[ncalls].has[k] = 1;
		calls[ncalls].val[k] = c->values[i];
	}
	ncalls++;
}

static void features_open(const char *path)
{
	if (!(ff = fopen(path, "w"))) { fprintf(stderr, "cannot write %s\n", path); exit(2); }
	const char *pn;
	const char *const *nm;
	for (int i = 0; (nm = gm_veto_point(i, &pn)); i++)
		for (; *nm; nm++)
			if (col_of(*nm) < 0) {
				if (ncols == MAXCOLS) { fprintf(stderr, "too many inputs of the veto layer\n"); exit(1); }
				cols[ncols++] = *nm;
			}
	fprintf(ff, "set\trole\tframe\tcheckpoint\tview\tpoint");
	for (int i = 0; i < ncols; i++) fprintf(ff, "\t%s", cols[i]);
	fprintf(ff, "\tframe_score\tframe_accepted\n");
	gm_veto_set_trace(on_call, NULL);
}

static void features_flush(const char *set, const char *role, const char *frame, int ck, int st, int acc, int sc)
{
	for (int j = 0; j < ncalls; j++) {
		fprintf(ff, "%s\t%s\t%s\t%d\t%d\t%s", set, role, frame, ck, calls[j].view, calls[j].point);
		for (int i = 0; i < ncols; i++) {
			if (calls[j].has[i]) fprintf(ff, "\t%lld", (long long)calls[j].val[i]);
			else fprintf(ff, "\t-");
		}
		if (st) fprintf(ff, "\t-\t-\n");
		else fprintf(ff, "\t%d\t%d\n", sc, acc);
	}
	ncalls = 0;
}

/* identify() of one measured touch, with its rows of --features. */
static int identify(gm_engine *e, const char *frame, const char *tpl, int *acc, int *use, int *sc);
static const char *base(const char *p);
static int touch(gm_engine *e, const char *set, const char *role, int ck, const char *frame, const char *tpl, int *acc,
		 int *use, int *sc)
{
	collect = ff && !strcmp(veto, "none");
	ncalls = 0;
	int st = identify(e, frame, tpl, acc, use, sc);
	if (collect) features_flush(set, role, base(frame), ck, st, *acc, st ? 0 : *sc);
	collect = 0;
	return st;
}

static gm_engine *engine(void)
{
	gm_engine *e = gm_engine_new();
	if (!e || gm_engine_set_veto(e, veto)) exit(1);
	if (gm_engine_set_target(e, target)) { fprintf(stderr, "bad target %d\n", target); exit(2); }
	memcpy(pl, dark, FRAME);
	if (call(e, 1, FRAME)) { fprintf(stderr, "INIT refused\n"); exit(1); }
	return e;
}

/* IDENTIFY, one candidate. Returns the status; *acc = matched, *use = ПРИГ, *sc = score. */
static int identify(gm_engine *e, const char *frame, const char *tpl, int *acc, int *use, int *sc)
{
	if (load(frame, pl)) { fprintf(stderr, "cannot read %s\n", frame); exit(2); }
	uint32_t n = (uint32_t)strlen(tpl);
	memset(pl + FRAME, 0, 4);
	uint8_t h[8] = { 1, 0, 0, 0, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
	memcpy(pl + FRAME + 4, h, 8);
	memcpy(pl + FRAME + 12, tpl, n);
	int st = call(e, 6, FRAME + 12 + n);
	*acc = *use = 0;
	if (st) return st;
	*acc = rout[0] == 0 && rout[1] == 0 && rout[2] == 0 && rout[3] == 0;  /* idx 0 */
	*sc = (int32_t)(rout[4] | rout[5] << 8 | rout[6] << 16 | (uint32_t)rout[7] << 24);
	*use = rout[10];
	return 0;
}

static shot imp[MAXF];
static int nimp;

static const char *base(const char *p)
{
	const char *b = strrchr(p, '/');
	return b ? b + 1 : p;
}

/* Frames and touches of one run of attempts. */
typedef struct { int n, acc, use, use_acc, err, mn, mx, touches, touches_acc; long sum; } counts;

static counts attempts(gm_engine *e, const char *set, const char *role, int ck, const shot *s, int lo, int hi,
		       const char *tpl)
{
	counts c = { .mx = -2147483647 };
	int last = -1, hit = 0;
	for (int i = lo; i < hi; i++) {
		int a, u, sc = 0;
		if (s[i].touch != last) c.touches++, last = s[i].touch, hit = 0;
		if (touch(e, set, role, ck, s[i].path, tpl, &a, &u, &sc)) { c.err++; continue; }
		if (tf) fprintf(tf, "%s\t%s\t%s\t%s\t%d\t%d\t%d\n", veto, set, role, base(s[i].path), a, sc, s[i].touch);
		c.n++, c.acc += a, c.use += u, c.use_acc += a && u;
		if (sc > c.mx) c.mx = sc;
		if (!a) continue;
		if (c.acc == 1 || sc < c.mn) c.mn = sc;
		c.sum += sc;
		c.touches_acc += !hit;
		hit = 1;
	}
	return c;
}

/* One ENROLL_ADD. Returns 1 when the target is reached; *added counts the accepted touches. */
static int add(gm_engine *e, const char *frame, int *added)
{
	if (load(frame, pl)) { fprintf(stderr, "cannot read %s\n", frame); exit(2); }
	memset(pl + FRAME, 0, 4);
	if (call(e, 4, FRAME + 4)) return 0;
	(*added)++;
	return rout[2] >= rout[3];
}

/* The enrolment, up to ENROLL_FINISH. Returns the number of frames used. */
static int enrol(gm_engine *e, const shot *s, int n, int *added)
{
	*added = 0;
	for (int i = 0; i < n;) {
		int best = -1, bq = 0, bc = 0, k = i;
		if (enroll_all) best = k++;
		else
			for (; k < n && s[k].touch == s[i].touch; k++) {
				if (load(s[k].path, pl)) { fprintf(stderr, "cannot read %s\n", s[k].path); exit(2); }
				if (call(e, 2, FRAME) || !rout[2]) continue;
				if (best < 0 || rout[1] > bc || (rout[1] == bc && rout[0] >= bq)) best = k, bq = rout[0], bc = rout[1];
			}
		i = k;
		if (best >= 0 && add(e, s[best].path, added)) return i;
	}
	return n;
}

int main(int argc, char **argv)
{
	const char *darkp = NULL, *enrol_dir = NULL;
	char veto_arg[256] = "";
	const char *features = NULL;
	const char *sname[MAXS];
	static shot sess[MAXS][MAXF];
	int ns = 0, nsf[MAXS];
	/* how the directories are read must be known before the first of them */
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--enroll-all")) enroll_all = 1;
		else if (!strcmp(argv[i], "--times") && i + 1 < argc) times_open(argv[++i]);
		else if (!strcmp(argv[i], "--gap") && i + 1 < argc) gap = atof(argv[++i]);
	}
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--dark") && i + 1 < argc) darkp = argv[++i];
		else if (!strcmp(argv[i], "--enroll") && i + 1 < argc) enrol_dir = argv[++i];
		else if (!strcmp(argv[i], "--enroll-all")) continue;
		else if ((!strcmp(argv[i], "--times") || !strcmp(argv[i], "--gap")) && i + 1 < argc) i++;
		else if (!strcmp(argv[i], "--target") && i + 1 < argc) target = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--veto") && i + 1 < argc) snprintf(veto_arg, sizeof veto_arg, "%s", argv[++i]);
		else if (!strcmp(argv[i], "--touches") && i + 1 < argc) {
			if (!(tf = fopen(argv[++i], "w"))) { fprintf(stderr, "cannot write %s\n", argv[i]); return 2; }
			fprintf(tf, "veto\tsession\tkind\tname\taccepted\tscore\ttouch\n");
		} else if (!strcmp(argv[i], "--features") && i + 1 < argc) features = argv[++i];
		else if (!strcmp(argv[i], "--impostor") && i + 1 < argc) nimp = list_dir(argv[++i], imp, nimp);
		else if (strchr(argv[i], '=') && ns < MAXS) {
			char *a = strdup(argv[i]), *eq = strchr(a, '=');
			*eq = 0;
			sname[ns] = a;
			nsf[ns] = 0;
			for (char *d = strtok(eq + 1, ","); d; d = strtok(NULL, ",")) nsf[ns] = list_dir(d, sess[ns], nsf[ns]);
			ns++;
		} else {
			fprintf(stderr, "usage: %s --dark DARK --enroll DIR [--times FILE] [--gap S] [--enroll-all] [--target N] "
					"[--veto V,V...] [--touches FILE] [--features FILE] [--impostor DIR]... "
					"NAME=DIR[,DIR...]...\n", argv[0]);
			return 2;
		}
	}
	pl = malloc(FRAME + 16 + TCAP);
	static char tpl[TCAP + 1];
	static gm_mtpl en;
	static shot enr[MAXF];
	if (!darkp || !enrol_dir || !ns || !pl || load(darkp, dark)) {
		fprintf(stderr, "need --dark, --enroll and at least one session\n");
		return 2;
	}
	int nenr = list_dir(enrol_dir, enr, 0);
	const char *vetos[8];
	int nv = 0, has_none = 0;
	if (!*veto_arg) snprintf(veto_arg, sizeof veto_arg, "%s", features ? "none" : "own");
	for (char *t = strtok(veto_arg, ","); t && nv < 8; t = strtok(NULL, ",")) {
		vetos[nv++] = t;
		has_none |= !strcmp(t, "none");
	}
	if (features && !has_none) { fprintf(stderr, "--features needs the mode none in --veto\n"); return 2; }
	if (features) features_open(features);
	printf("# target %d, enrolment: %s\n", target, enroll_all ? "every frame" : "best frame of each touch");
	printf("# veto\tsession\tquarter\tgenuine\taccepted\tusable\tusable_accepted\tmean_score\tmin_score\terrors"
	       "\tviews\timpostor\timpostor_accepted\timpostor_max"
	       "\tgenuine_touches\ttouches_accepted\timpostor_touches\timpostor_touches_accepted\n");
	for (int c = 0; c < nv; c++) {
		veto = vetos[c];
		gm_engine *e = gm_engine_new();
		int rv = e ? gm_engine_set_veto(e, veto) : -1;
		gm_engine_free(e);
		if (rv) { fprintf(stderr, "unknown veto mode %s\n", veto); return 2; }
		e = engine();
		call(e, 3, 0);
		int added, used = enrol(e, enr, nenr, &added);
		if (call(e, 5, 0)) { fprintf(stderr, "enrolment failed\n"); return 1; }
		memcpy(tpl, rout, rlen);
		tpl[rlen] = 0;
		if (gm_mtpl_parse(tpl, &en)) return 1;
		gm_engine *ei = engine();
		counts m = attempts(ei, "enrol", "impostor", 0, imp, 0, nimp, tpl);
		gm_engine_free(ei);
		printf("%s\tenrol\t-\t%d\t-\t-\t-\t-\t-\t-\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", veto, used, en.n, m.n, m.acc,
		       m.mx, used ? enr[used - 1].touch + 1 : 0, added, m.touches, m.touches_acc);
		int ck = 0;
		for (int s = 0; s < ns; s++)
			for (int q = 0, lo = 0, hi; q < 4; q++, lo = hi) {
				int end = touches_of(sess[s], nsf[s]) * (q + 1) / 4;
				for (hi = lo; hi < nsf[s] && sess[s][hi].touch < end; hi++) {}
				counts g = attempts(e, sname[s], "genuine", ck++, sess[s], lo, hi, tpl);
				printf("%s\t%s\t%d\t%d\t%d\t%d\t%d\t%ld\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", veto, sname[s],
				       q + 1, g.n, g.acc, g.use, g.use_acc, g.acc ? g.sum / g.acc : 0, g.mn, g.err, en.n, m.n, m.acc, m.mx,
				       g.touches, g.touches_acc, m.touches, m.touches_acc);
				fflush(stdout);
			}
		gm_engine_free(e);
	}
	if (tf) fclose(tf);
	if (ff) fclose(ff);
	if (dropped) fprintf(stderr, "--features: %d calls not written (more than %d in one touch)\n", dropped, MAXCALLS);
	free(pl);
	return 0;
}
