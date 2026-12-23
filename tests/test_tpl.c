/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Module T against the enrolment cases of vectors/dev/T (T.md §7). Unit: one line of enroll.tsv or one state file.
 * Usage: test_tpl ROOT [SET/CASE prefix]; V=1 prints the first differing line of each state. */
#include "gm168clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	size_t cap = 1 << 16, n = 0;
	char *b = malloc(cap);
	size_t r;
	while ((r = fread(b + n, 1, cap - n - 1, f)) > 0) {
		n += r;
		if (n + 1 >= cap) b = realloc(b, cap *= 2);
	}
	b[n] = 0;
	fclose(f);
	return b;
}

static char *gunzip(const char *path)
{
	char cmd[4200];
	snprintf(cmd, sizeof cmd, "gzip -dc '%s'", path);
	FILE *f = popen(cmd, "r");
	if (!f) return NULL;
	size_t cap = 1 << 20, n = 0, r;
	char *b = malloc(cap);
	while ((r = fread(b + n, 1, cap - n - 1, f)) > 0) {
		n += r;
		if (n + 1 >= cap) b = realloc(b, cap *= 2);
	}
	b[n] = 0;
	if (pclose(f) != 0 || n == 0) { free(b); return NULL; }
	return b;
}

static int verbose;
static long tot, ok;
static char obuf[1 << 23];

static void first_diff(const char *a, const char *b)
{
	int line = 1;
	while (*a && *b) {
		const char *ea = strchr(a, '\n'), *eb = strchr(b, '\n');
		size_t la = ea ? (size_t)(ea - a) : strlen(a), lb = eb ? (size_t)(eb - b) : strlen(b);
		if (la != lb || memcmp(a, b, la)) {
			printf("      line %d\n      exp: %.*s\n      got: %.*s\n", line, (int)(lb > 160 ? 160 : lb), b,
			       (int)(la > 160 ? 160 : la), a);
			return;
		}
		a += la + (ea != NULL);
		b += lb + (eb != NULL);
		line++;
	}
	printf("      line %d: length differs\n", line);
}

/* Compare the state with a .gmtpl.gz file; one check. */
static int check_state(const gm_mtpl *t, const char *path, const char *what, int *cok, int *ctot)
{
	char *ex = gunzip(path);
	int good = 0;
	if (!ex)
		printf("    %s: cannot read %s\n", what, path);
	else if (gm_mtpl_format(t, obuf, sizeof obuf) < 0)
		printf("    %s: format overflow\n", what);
	else {
		good = !strcmp(obuf, ex);
		if (!good) {
			printf("    %s: state differs\n", what);
			if (verbose) first_diff(obuf, ex);
		}
	}
	free(ex);
	(*ctot)++;
	*cok += good;
	return good;
}

static void check_row(int good, const char *what, const char *exp, const char *got, int *cok, int *ctot)
{
	if (!good) printf("    %s: expected [%s] got [%s]\n", what, exp, got);
	(*ctot)++;
	*cok += good;
}

static void run_enroll(const char *dir, const char *label)
{
	char p[4096], *pol, *tsv;
	snprintf(p, sizeof p, "%s/in/policy", dir);
	pol = slurp(p);
	snprintf(p, sizeof p, "%s/expected/enroll.tsv", dir);
	tsv = slurp(p);
	if (!pol || !tsv) { printf("%s: missing policy/enroll.tsv\n", label); exit(2); }
	int target = 0;
	if (sscanf(pol, "target %d", &target) != 1) { printf("%s: bad policy\n", label); exit(2); }
	gm_mtpl *t = malloc(sizeof *t), *c = malloc(sizeof *c);
	gm_mprobe *pz = malloc(sizeof *pz);
	gm_t_start(t);
	int count = 0, cok = 0, ctot = 0;
	char *save = NULL;
	for (char *ln = strtok_r(tsv, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
		if (ln[0] == '#') continue;
		char name[512], A[32], B[32], dec[32];
		int ecount;
		if (sscanf(ln, "%511s %31s %31s %31s %d", name, A, B, dec, &ecount) != 5) { printf("bad row %s\n", ln); exit(2); }
		snprintf(p, sizeof p, "%s/in/%s.feat", dir, name);
		char *ft = slurp(p);
		if (!ft || gm_mprobe_parse(ft, pz)) { printf("%s: bad sample %s\n", label, name); exit(2); }
		free(ft);
		char got[128], exp[128];
		if (!strcmp(dec, "REJECTED")) {
			int a, b, rc = count >= target ? -1 : gm_t_add(t, &pz->f, &a, &b);
			check_row(rc > 0, name, "REJECTED", "accepted", &cok, &ctot);
			continue;
		}
		int a = 0, b = 0, rc = count >= target ? -1 : gm_t_add(t, &pz->f, &a, &b);
		if (rc == 0) count++;
		if (rc == 0 && !strcmp(dec, "DUPLICATE")) {
			/* the add state is compared before the discard */
		}
		snprintf(exp, sizeof exp, "%s %s", A, B);
		snprintf(got, sizeof got, "%d %d", a, b);
		int rowgood = rc == 0 && !strcmp(exp, got);
		snprintf(p, sizeof p, "%s/expected/%s.add.gmtpl.gz", dir, name);
		check_state(t, p, name, &cok, &ctot);
		if (!strcmp(dec, "DUPLICATE")) {
			gm_t_drop(t);
			count--;
			snprintf(p, sizeof p, "%s/expected/%s.discard.gmtpl.gz", dir, name);
			check_state(t, p, name, &cok, &ctot);
		}
		rowgood = rowgood && count == ecount;
		snprintf(exp + strlen(exp), sizeof exp - strlen(exp), " count %d", ecount);
		snprintf(got + strlen(got), sizeof got - strlen(got), " count %d rc %d", count, rc);
		check_row(rowgood, name, exp, got, &cok, &ctot);
	}
	memcpy(c, t, sizeof *c);
	gm_t_canon(c);
	snprintf(p, sizeof p, "%s/expected/final.gmtpl.gz", dir);
	check_state(c, p, "final", &cok, &ctot);
	printf("%-36s %d/%d\n", label, cok, ctot);
	tot += ctot;
	ok += cok;
	free(t); free(c); free(pz); free(pol); free(tsv);
}

static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int list_dirs(const char *path, char **out, int max)
{
	DIR *d = opendir(path);
	if (!d) return 0;
	int n = 0;
	struct dirent *e;
	while ((e = readdir(d)) && n < max) {
		if (e->d_name[0] == '.' || !strcmp(e->d_name, "templates")) continue;
		char q[4096];
		snprintf(q, sizeof q, "%s/%s", path, e->d_name);
		DIR *t = opendir(q);
		if (t) { closedir(t); out[n++] = strdup(e->d_name); }
	}
	closedir(d);
	qsort(out, (size_t)n, sizeof out[0], cmpstr);
	return n;
}

int main(int argc, char **argv)
{
	const char *root = argc > 1 ? argv[1] : "vectors/dev/T";
	const char *only = argc > 2 ? argv[2] : NULL;
	verbose = getenv("V") != NULL;
	char *sets[64], *cs[256];
	int ns = list_dirs(root, sets, 64);
	for (int s = 0; s < ns; s++) {
		char p[4096];
		snprintf(p, sizeof p, "%s/%s", root, sets[s]);
		int nc = list_dirs(p, cs, 256);
		for (int c = 0; c < nc; c++) {
			char label[512], dir[4600];
			snprintf(label, sizeof label, "%s/%s", sets[s], cs[c]);
			snprintf(dir, sizeof dir, "%s/%s", root, label);
			if (!only || !strncmp(label, only, strlen(only))) {
				if (!strncmp(cs[c], "enroll-", 7)) run_enroll(dir, label);  /* the other cases are learning */
			}
			free(cs[c]);
		}
		free(sets[s]);
	}
	printf("TOTAL: %ld/%ld\n", ok, tot);
	return ok == tot ? 0 : 1;
}
