/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module M against vectors/dev/M (M.md §8): every probe is a separate call on a fresh template. */
#include "gm168clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *b = malloc((size_t)n + 1);
	if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	b[n] = 0;
	fclose(f);
	return b;
}

static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int verbose;
static long tot, ok;

static void first_diff(const char *a, const char *b)
{
	int line = 1;
	while (*a && *b) {
		const char *ea = strchr(a, '\n'), *eb = strchr(b, '\n');
		size_t la = ea ? (size_t)(ea - a) : strlen(a), lb = eb ? (size_t)(eb - b) : strlen(b);
		if (la != lb || memcmp(a, b, la)) {
			printf("    line %d\n    exp: %.*s\n    got: %.*s\n", line, (int)lb, b, (int)la, a);
			return;
		}
		a += la + (ea != NULL);
		b += lb + (eb != NULL);
		line++;
	}
	printf("    line %d: length differs\n", line);
}

static void run_case(const char *dir, const char *label)
{
	char p[4096];
	snprintf(p, sizeof p, "%s/in/tpl.gmtpl", dir);
	char *tt = slurp(p);
	if (!tt) return;
	gm_mtpl *t0 = malloc(sizeof *t0), *t = malloc(sizeof *t);
	gm_mprobe *p0 = malloc(sizeof *p0), *pr = malloc(sizeof *pr);
	gm_mctx kx;
	if (gm_mtpl_parse(tt, t0)) { printf("%s: bad template\n", label); exit(2); }
	snprintf(p, sizeof p, "%s/in", dir);
	DIR *d = opendir(p);
	char *names[4096];
	int nn = 0;
	struct dirent *e;
	while ((e = readdir(d))) {
		size_t l = strlen(e->d_name);
		if (l > 5 && !strcmp(e->d_name + l - 5, ".feat")) names[nn++] = strndup(e->d_name, l - 5);
	}
	closedir(d);
	qsort(names, (size_t)nn, sizeof names[0], cmpstr);
	int cok = 0;
	char *buf = malloc(1 << 16);
	for (int i = 0; i < nn; i++) {
		snprintf(p, sizeof p, "%s/in/%s.feat", dir, names[i]);
		char *ft = slurp(p);
		if (gm_mprobe_parse(ft, p0)) { printf("%s/%s: bad probe\n", label, names[i]); exit(2); }
		free(ft);
		memcpy(t, t0, sizeof *t);
		memcpy(pr, p0, sizeof *pr);
		int hist = pr->history;
		int rc = gm_match(t, pr, &hist, 0, &kx);
		snprintf(p, sizeof p, "%s/expected/%s.mres", dir, names[i]);
		char *ex = slurp(p);
		int good;
		if (rc != 0) {
			good = ex == NULL;
			if (!good) printf("  %s/%s: error, expected result\n", label, names[i]);
		} else if (!ex) {
			good = 0;
			printf("  %s/%s: result, expected error\n", label, names[i]);
		} else {
			if (gm_mres_format(t0, t, p0, pr, &kx, hist, buf, 1 << 16) < 0) { printf("format overflow\n"); exit(2); }
			good = !strcmp(buf, ex);
			if (!good && verbose) { printf("  %s/%s:\n", label, names[i]); first_diff(buf, ex); }
		}
		free(ex);
		cok += good;
		tot++;
		ok += good;
		free(names[i]);
	}
	printf("%-36s %d/%d\n", label, cok, nn);
	free(buf); free(t0); free(t); free(p0); free(pr); free(tt);
}

int main(int argc, char **argv)
{
	const char *root = argc > 1 ? argv[1] : "vectors/dev/M";
	const char *only = argc > 2 ? argv[2] : NULL;
	verbose = getenv("V") != NULL;
	/* sets: every subdirectory of ROOT (dev: sess1, sess2, syn), sorted */
	char *sets[512];
	int ns = 0;
	{
		DIR *r = opendir(root);
		if (!r) { perror(root); return 2; }
		struct dirent *e;
		while ((e = readdir(r)) && ns < 512) {
			char q[4096];
			snprintf(q, sizeof q, "%s/%s", root, e->d_name);
			DIR *t = e->d_name[0] != '.' && strcmp(e->d_name, "templates") ? opendir(q) : NULL;
			if (t) { closedir(t); sets[ns++] = strdup(e->d_name); }
		}
		closedir(r);
		qsort(sets, (size_t)ns, sizeof sets[0], cmpstr);
	}
	for (int s = 0; s < ns; s++) {
		char p[4096];
		snprintf(p, sizeof p, "%s/%s", root, sets[s]);
		DIR *d = opendir(p);
		if (!d) continue;
		char *cs[256];
		int nc = 0;
		struct dirent *e;
		while ((e = readdir(d)))
			if (e->d_name[0] != '.') cs[nc++] = strdup(e->d_name);
		closedir(d);
		qsort(cs, (size_t)nc, sizeof cs[0], cmpstr);
		for (int c = 0; c < nc; c++) {
			char label[512], dir[4096];
			snprintf(label, sizeof label, "%s/%s", sets[s], cs[c]);
			snprintf(dir, sizeof dir, "%s/%s", root, label);
			if (!only || !strncmp(label, only, strlen(only))) run_case(dir, label);
			free(cs[c]);
		}
		free(sets[s]);
	}
	printf("TOTAL: %ld/%ld\n", ok, tot);
	return ok == tot ? 0 : 1;
}
