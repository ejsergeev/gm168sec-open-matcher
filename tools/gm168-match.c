/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-match: command-line driver for module M on text inputs (FORMATS §7, M.md §8).
 * Every probe is matched against a fresh copy of the template, with s_in = 0 and H from the probe.
 * Writes NAME.mres into DIR (none on the «no data» error) and an mdump-style table to stdout. */
#include "gm168clean.h"
#include "pgm.h"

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
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	b[n] = 0;
	fclose(f);
	return b;
}

int main(int argc, char **argv)
{
	const char *tp = NULL, *out = NULL;
	int i = 1;
	for (; i < argc && !strncmp(argv[i], "--", 2); i++) {
		if (!strcmp(argv[i], "--template") && i + 1 < argc) tp = argv[++i];
		else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
		else i = argc;
	}
	if (!tp || i >= argc) {
		fprintf(stderr, "usage: gm168-match --template T.gmtpl [--out DIR] PROBE.feat...\n");
		return 2;
	}
	char *tt = slurp(tp);
	gm_mtpl *t0 = malloc(sizeof *t0), *t = malloc(sizeof *t);
	gm_mprobe *p0 = malloc(sizeof *p0), *p = malloc(sizeof *p);
	static char buf[1 << 16];
	gm_mctx kx;
	if (!tt || gm_mtpl_parse(tt, t0)) { fprintf(stderr, "cannot read template %s\n", tp); return 1; }
	printf("# gm168-clean match v1\n# name\tstatus\tscore\n");
	for (; i < argc; i++) {
		char *ft = slurp(argv[i]);
		if (!ft || gm_mprobe_parse(ft, p0)) { fprintf(stderr, "cannot read probe %s\n", argv[i]); return 1; }
		free(ft);
		memcpy(t, t0, sizeof *t);
		memcpy(p, p0, sizeof *p);
		int h = p->history;
		char name[1024];
		gm_basename(argv[i], ".feat", name, sizeof name);
		if (gm_match(t, p, &h, 0, &kx)) { printf("%s\tERR_ENGINE\t-\n", name); continue; }
		printf("%s\tOK\t%d\n", name, kx.score);
		if (out) {
			if (gm_mres_format(t0, t, p0, p, &kx, h, buf, sizeof buf) < 0) return 1;
			char path[4096];
			snprintf(path, sizeof path, "%s/%s.mres", out, name);
			FILE *f = fopen(path, "wb");
			if (!f || fputs(buf, f) < 0 || fclose(f)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
		}
	}
	return 0;
}
