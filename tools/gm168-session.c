/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-session: whole-session runs of P → F → T and P → F → M on raw frames, with the same command
 * lines and output files as `gm168-oracle enroll --dump` and `gm168-oracle mdump` (FORMATS §5.2, §9;
 * T.md §7; M.md §8). The template is GMTPL 2 text here, where the oracle takes its own token.
 *
 *   gm168-session enroll --dark D [--target N] [--out T.gmtpl] [--dump DIR] RAW...
 *   gm168-session mdump  --dark D --template T.gmtpl --out DIR RAW...
 *
 * enroll: one enrolment session, the caller's rules of I.md §4 (ПРИГ, «цель набрана», duplicate when
 * an overlap measure exceeds 85 and the session already holds a sample). Report on stdout; with
 * --dump: NNN-<name>.feat of every sample that reached ВНЕСТИ, enroll.tsv, NNN-<name>.add.gmtpl,
 * NNN-<name>.discard.gmtpl and final.gmtpl.
 * mdump: every frame is one call of M, whatever P answered (as `gm168-oracle mdump` does) against a fresh copy of the template, s_in = 0; the probe goes
 * in as F left it (verification state carried across frames) with the process history counter Н.
 * Writes tpl.gmtpl, <name>.feat (the probe at the input of M, FORMATS §7.2) and <name>.mres. */
#include "gm168clean.h"
#include "pgm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define QMIN 25
#define CMIN 65
#define PMAX 85
#define TEXTCAP (1u << 21)

static int read_raw(const char *path, uint16_t *v)
{
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	uint8_t b[2 * GM_N + 1];
	size_t n = fread(b, 1, sizeof b, f);
	fclose(f);
	if (n != 2 * GM_N) return -1;
	for (int i = 0; i < GM_N; i++) v[i] = (uint16_t)(b[2 * i] | b[2 * i + 1] << 8);
	return 0;
}

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *b = n >= 0 ? malloc((size_t)n + 1) : NULL;
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	b[n] = 0;
	fclose(f);
	return b;
}

static void frame_name(const char *path, char *out, size_t cap)  /* like gm168-pp: drop the extension */
{
	const char *b = strrchr(path, '/');
	snprintf(out, cap, "%s", b ? b + 1 : path);
	char *dot = strrchr(out, '.');
	if (dot && dot != out) *dot = 0;
}

static void put(const char *dir, const char *name, const char *text, size_t len)
{
	char path[4096];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(text, 1, len, f) != len || fclose(f)) { fprintf(stderr, "cannot write %s\n", path); exit(1); }
}

static char *text;

static void put_tpl(const char *dir, const char *name, const gm_mtpl *t)
{
	int n = gm_mtpl_format(t, text, TEXTCAP);
	if (n < 0) { fprintf(stderr, "template too large\n"); exit(1); }
	put(dir, name, text, (size_t)n);
}

static void usage(void)
{
	fprintf(stderr, "usage: gm168-session enroll --dark D [--target N] [--out T.gmtpl] [--dump DIR] RAW...\n"
			"       gm168-session mdump  --dark D --template T.gmtpl --out DIR RAW...\n");
	exit(2);
}

/* the F feature as text, plus the probe text of FORMATS §7.2 when hist >= 0 */
static int feat_text(const gm_feature *f, const uint8_t *img, int hist, char *buf)
{
	int n = gm_feat_format(f, buf, TEXTCAP);
	if (n < 0 || hist < 0) return n;
	static char tmp[TEXTCAP];
	char *neg = strstr(buf, "\nscalar neg "), *pts = strstr(buf, "\npoints anchors ");
	if (!neg || !pts) return -1;
	neg = strchr(neg + 1, '\n') + 1;
	pts++;
	size_t len = 0;
#define ADD(p, l) (memcpy(tmp + len, (p), (l)), len += (l))
	ADD(buf, (size_t)(neg - buf));
	len += (size_t)sprintf(tmp + len, "scalar rotation 0\nscalar history %d\n", hist);
	ADD(neg, (size_t)(pts - neg));
	const uint8_t *pl[2] = { img, f->vote };
	const char *nm[2] = { "img", "vote" };
	for (int k = 0; k < 2; k++) {
		len += (size_t)sprintf(tmp + len, "plane %s BYTES %d %d\n", nm[k], GM_W, GM_H);
		for (int i = 0; i < GM_N; i++)
			len += (size_t)sprintf(tmp + len, (i % GM_W == GM_W - 1) ? "%02x\n" : "%02x", pl[k][i]);
	}
	ADD(pts, strlen(pts));
#undef ADD
	memcpy(buf, tmp, len + 1);
	return (int)len;
}

static gm_pp *pp;
static gm_feat *fs;
static gm_feature *f;
static gm_mtpl *t, *t0;
static gm_mprobe *p, *p0;
static int run(int argc, char **argv);

int main(int argc, char **argv)
{
	/* mode of the veto layer of M from GM168_VETO (own, none), as the engine program reads it */
	const char *veto = getenv("GM168_VETO");
	if (veto && !strcmp(veto, "none")) gm_match_set_veto(GM_M_VETO_NONE);
	else if (veto && *veto && strcmp(veto, "own")) {
		fprintf(stderr, "unknown veto mode '%s' (own, none)\n", veto);
		return 2;
	}
	int r = run(argc, argv);
	gm_pp_free(pp);
	gm_feat_free(fs);
	free(f), free(t), free(t0), free(p), free(p0), free(text);
	return r;
}

static int run(int argc, char **argv)
{
	if (argc < 2) usage();
	int enroll = !strcmp(argv[1], "enroll");
	if (!enroll && strcmp(argv[1], "mdump")) usage();
	const char *dark = NULL, *out = NULL, *dump = NULL, *tp = NULL;
	int target = 12, i = 2;
	for (; i < argc && !strncmp(argv[i], "--", 2); i++) {
		if (i + 1 >= argc) usage();
		if (!strcmp(argv[i], "--dark")) dark = argv[++i];
		else if (!strcmp(argv[i], "--out")) out = argv[++i];
		else if (enroll && !strcmp(argv[i], "--dump")) dump = argv[++i];
		else if (enroll && !strcmp(argv[i], "--target")) target = atoi(argv[++i]);
		else if (!enroll && !strcmp(argv[i], "--template")) tp = argv[++i];
		else usage();
	}
	if (!dark || (!enroll && (!tp || !out)) || target < 1 || target > 50) usage();

	static uint16_t raw[GM_N];
	static uint8_t img[GM_N];
	if (read_raw(dark, raw)) { fprintf(stderr, "cannot read %s\n", dark); return 1; }
	pp = gm_pp_new(raw);
	fs = gm_feat_new();
	f = malloc(sizeof *f);
	t = malloc(sizeof *t), t0 = malloc(sizeof *t0);
	p = malloc(sizeof *p), p0 = malloc(sizeof *p0);
	text = malloc(TEXTCAP);
	static char ftext[TEXTCAP];
	if (!pp) { fprintf(stderr, "dark frame rejected\n"); return 1; }
	if (!fs || !f || !t || !t0 || !p || !p0 || !text) return 1;

	char name[1024], fn[1200];
	if (enroll) {
		printf("# gm168-clean enroll v1 target=%d min_quality=%d min_coverage=%d max_overlap=%d\n", target, QMIN,
		       CMIN, PMAX);
		printf("# name\tquality\tcoverage\tstatus\toverlap_a\toverlap_b\tcount\n");
		FILE *tsv = NULL;
		if (dump) {
			snprintf(fn, sizeof fn, "%s/enroll.tsv", dump);
			if (!(tsv = fopen(fn, "w"))) { fprintf(stderr, "cannot write %s\n", fn); return 1; }
			fprintf(tsv, "# name\tA\tB\tdecision\tcount\n");
		}
		gm_t_start(t);
		int count = 0, nadd = 0;
		for (; i < argc; i++) {
			frame_name(argv[i], name, sizeof name);
			if (count >= target) { printf("%s\t-\t-\tSKIPPED_FULL\t-\t-\t%d\n", name, count); continue; }
			int q, cov;
			if (read_raw(argv[i], raw)) { printf("%s\t-\t-\tERR_INPUT\t-\t-\t%d\n", name, count); continue; }
			int rc = gm_pp_frame(pp, raw, img, &q, &cov);
			if (rc || q < QMIN || cov < CMIN) { printf("%s\t%d\t%d\tPOOR\t-\t-\t%d\n", name, q, cov, count); continue; }
			gm_feat_extract(fs, img, q, cov, GM_FEAT_ENROLL, f);
			int n = feat_text(f, img, -1, ftext);
			if (n < 0 || gm_mprobe_parse(ftext, p)) { printf("%s\t%d\t%d\tREJECTED\t-\t-\t%d\n", name, q, cov, count); continue; }
			int a, b;
			if (gm_t_add(t, &p->f, &a, &b)) { printf("%s\t%d\t%d\tREJECTED\t-\t-\t%d\n", name, q, cov, count); continue; }
			char nn[1100];
			snprintf(nn, sizeof nn, "%03d-%s", nadd++, name);
			if (dump) {
				snprintf(fn, sizeof fn, "%s.feat", nn);
				put(dump, fn, ftext, (size_t)n);
				snprintf(fn, sizeof fn, "%s.add.gmtpl", nn);
				put_tpl(dump, fn, t);
			}
			int dup = count > 0 && (a > PMAX || b > PMAX);
			if (dup) {
				gm_t_drop(t);
				if (dump) {
					snprintf(fn, sizeof fn, "%s.discard.gmtpl", nn);
					put_tpl(dump, fn, t);
				}
			} else count++;
			const char *d = dup ? "DUPLICATE" : "ACCEPTED";
			printf("%s\t%d\t%d\t%s\t%d\t%d\t%d\n", name, q, cov, d, a, b, count);
			if (tsv) fprintf(tsv, "%s\t%d\t%d\t%s\t%d\n", nn, a, b, d, count);
		}
		if (tsv && fclose(tsv)) return 1;
		printf("# template\t%s\tsamples=%d\n", count ? "OK" : "FAIL", count);
		if (count) {
			gm_t_canon(t);
			if (dump) put_tpl(dump, "final.gmtpl", t);
			if (out) {
				int n = gm_mtpl_format(t, text, TEXTCAP);
				FILE *o = fopen(out, "wb");
				if (n < 0 || !o || fwrite(text, 1, (size_t)n, o) != (size_t)n || fclose(o)) return 1;
			}
		}
		return 0;
	}

	char *tt = slurp(tp);
	int bad = !tt || gm_mtpl_parse(tt, t0);
	free(tt);
	if (bad) { fprintf(stderr, "cannot read template %s\n", tp); return 1; }
	put_tpl(out, "tpl.gmtpl", t0);
	printf("# gm168-clean mdump v1\n# name\tstatus\tscore\n");
	int hist = 0;
	gm_mctx kx;
	for (; i < argc; i++) {
		frame_name(argv[i], name, sizeof name);
		int q, cov;
		if (read_raw(argv[i], raw)) { printf("%s\tERR_INPUT\t-\n", name); continue; }
		gm_pp_frame(pp, raw, img, &q, &cov);  /* whatever rc, F and M take the image P left */
		gm_feat_extract(fs, img, q, cov, GM_FEAT_MATCH, f);  /* no ПРИГ here: M.md §8 */
		int n = feat_text(f, img, hist, ftext);
		if (n < 0 || gm_mprobe_parse(ftext, p0)) return 1;
		snprintf(fn, sizeof fn, "%s.feat", name);
		put(out, fn, ftext, (size_t)n);
		memcpy(t, t0, sizeof *t);
		memcpy(p, p0, sizeof *p);
		int h = hist;
		if (gm_match(t, p, &h, 0, &kx)) { printf("%s\tERR_ENGINE\t-\n", name); continue; }
		printf("%s\tOK\t%d\n", name, kx.score);
		if (gm_mres_format(t0, t, p0, p, &kx, h, text, TEXTCAP) < 0) return 1;
		snprintf(fn, sizeof fn, "%s.mres", name);
		put(out, fn, text, strlen(text));
		hist = h;
		if (kx.score > 0) gm_feat_reset_match(fs);
	}
	return 0;
}
