/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* L3 test of module F against the oracle references in vectors/dev/F (F.md §8):
 * every <set>/<case>, four references (enroll, match, enroll-fresh, match-fresh), byte-exact .feat.
 * usage: test_feat VECTORS_DIR [SET[/CASE]] */
#include "gm168clean.h"
#include "../tools/pgm.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int list(const char *dir, const char *suffix, int dirs, char ***out)
{
	DIR *d = opendir(dir);
	if (!d) return -1;
	struct dirent *e;
	int n = 0, cap = 0;
	*out = NULL;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		size_t l = strlen(e->d_name), s = strlen(suffix);
		if (dirs) {
			char p[4096];
			snprintf(p, sizeof p, "%s/%s/in", dir, e->d_name);
			DIR *t = opendir(p);
			if (!t) {
				snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
				t = opendir(p);
				if (!t || e->d_type == DT_REG) { if (t) closedir(t); continue; }
			}
			closedir(t);
		} else if (l <= s || strcmp(e->d_name + l - s, suffix))
			continue;
		if (n == cap) { cap = cap ? 2 * cap : 64; *out = realloc(*out, (size_t)cap * sizeof **out); }
		(*out)[n++] = strdup(e->d_name);
	}
	closedir(d);
	qsort(*out, (size_t)n, sizeof **out, cmpstr);
	return n;
}

static char *slurp(const char *path, long *len)
{
	FILE *fp = fopen(path, "rb");
	if (!fp) return NULL;
	fseek(fp, 0, SEEK_END);
	*len = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	char *b = malloc((size_t)*len + 1);
	if (fread(b, 1, (size_t)*len, fp) != (size_t)*len) { free(b); fclose(fp); return NULL; }
	b[*len] = 0;
	fclose(fp);
	return b;
}

static void first_diff(const char *a, const char *b, char *msg, size_t cap)
{
	int line = 1;
	const char *la = a, *lb = b;
	while (*a && *a == *b) {
		if (*a == '\n') { line++; la = a + 1; lb = b + 1; }
		a++;
		b++;
	}
	const char *ea = strchr(la, '\n'), *eb = strchr(lb, '\n');
	int na = ea ? (int)(ea - la) : (int)strlen(la), nb = eb ? (int)(eb - lb) : (int)strlen(lb);
	snprintf(msg, cap, "line %d: expected \"%.*s\" got \"%.*s\"", line, na > 150 ? 150 : na, la,
		 nb > 150 ? 150 : nb, lb);
}

static int total_ok, total_n;

static void run_case(const char *vec, const char *set, const char *cs)
{
	static const char *ref[4] = { "enroll", "match", "enroll-fresh", "match-fresh" };
	char in[4096], pp[4096];
	snprintf(in, sizeof in, "%s/%s/%s/in", vec, set, cs);
	snprintf(pp, sizeof pp, "%s/pp.tsv", in);
	char **pgm;
	int np = list(in, ".pgm", 0, &pgm);
	gm_pptab tab;
	if (np <= 0 || gm_pptab_load(pp, &tab)) { printf("%s/%s: no input\n", set, cs); return; }
	gm_feat *st = gm_feat_new();
	static gm_feature f;
	static char buf[1 << 16];
	static uint8_t img[GM_N];
	for (int r = 0; r < 4; r++) {
		int mode = (r & 1) ? GM_FEAT_MATCH : GM_FEAT_ENROLL, fresh = r >= 2, ok = 0;
		char msg[512] = "";
		gm_feat_reset(st);
		for (int k = 0; k < np; k++) {
			char path[4096], name[256], exp[4096];
			snprintf(path, sizeof path, "%s/%s", in, pgm[k]);
			gm_basename(pgm[k], ".pgm", name, sizeof name);
			int q = 0, c = 0;
			if (gm_pgm_read(path, img) || gm_pptab_get(&tab, name, &q, &c)) {
				if (!*msg) snprintf(msg, sizeof msg, "%s: bad input", name);
				continue;
			}
			if (fresh) gm_feat_reset(st);
			gm_feat_extract(st, img, q, c, mode, &f);
			int len = gm_feat_format(&f, buf, sizeof buf);
			snprintf(exp, sizeof exp, "%s/%s/%s/%s/%s.feat", vec, set, cs, ref[r], name);
			long el;
			char *e = slurp(exp, &el);
			if (e && el == len && !memcmp(e, buf, (size_t)len)) ok++;
			else if (!*msg) {
				char d[400];
				if (e) first_diff(e, buf, d, sizeof d);
				else snprintf(d, sizeof d, "no reference");
				snprintf(msg, sizeof msg, "%s: %s", name, d);
			}
			free(e);
		}
		printf("%s/%s/%s: %d/%d%s%s\n", set, cs, ref[r], ok, np, *msg ? "  first: " : "", msg);
		total_ok += ok;
		total_n += np;
	}
	gm_feat_free(st);
	gm_pptab_free(&tab);
	for (int k = 0; k < np; k++) free(pgm[k]);
	free(pgm);
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: test_feat VECTORS_DIR [SET[/CASE]]\n"); return 2; }
	const char *vec = argv[1];
	char want_set[256] = "", want_case[256] = "";
	if (argc > 2) {
		snprintf(want_set, sizeof want_set, "%s", argv[2]);
		char *sl = strchr(want_set, '/');
		if (sl) { *sl = 0; snprintf(want_case, sizeof want_case, "%s", sl + 1); }
	}
	static const char *sets[] = { "syn", "sess1", "sess2", "sess3" };
	for (int s = 0; s < 4; s++) {
		if (*want_set && strcmp(want_set, sets[s])) continue;
		char d[4096];
		snprintf(d, sizeof d, "%s/%s", vec, sets[s]);
		char **cases;
		int nc = list(d, "", 1, &cases);
		for (int c = 0; c < nc; c++) {
			if (!*want_case || !strcmp(want_case, cases[c])) run_case(vec, sets[s], cases[c]);
			free(cases[c]);
		}
		if (nc > 0) free(cases);
	}
	printf("TOTAL: %d/%d\n", total_ok, total_n);
	return total_ok == total_n ? 0 : 1;
}
