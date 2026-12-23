/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-feat: command-line driver for module F, same interface as `gm168-oracle feat`
 * (FORMATS §5, §9; F.md §8). --dark is accepted for compatibility and not used. */
#include "gm168clean.h"
#include "pgm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
	fprintf(stderr, "usage: gm168-feat [feat] [--dark D] --pp PP.tsv --mode enroll|match [--reset-each] "
			"[--out DIR] PGM...\n");
	exit(2);
}

int main(int argc, char **argv)
{
	const char *pp = NULL, *out = NULL;
	int mode = -1, reset_each = 0, i = 1;
	if (i < argc && !strcmp(argv[i], "feat")) i++;
	for (; i < argc && !strncmp(argv[i], "--", 2); i++) {
		if (!strcmp(argv[i], "--dark") && i + 1 < argc) i++;
		else if (!strcmp(argv[i], "--pp") && i + 1 < argc) pp = argv[++i];
		else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
		else if (!strcmp(argv[i], "--reset-each")) reset_each = 1;
		else if (!strcmp(argv[i], "--mode") && i + 1 < argc) {
			i++;
			mode = !strcmp(argv[i], "enroll") ? GM_FEAT_ENROLL : !strcmp(argv[i], "match") ? GM_FEAT_MATCH : -2;
		} else
			usage();
	}
	if (!pp || mode < 0 || i >= argc) usage();
	gm_pptab tab;
	if (gm_pptab_load(pp, &tab)) { fprintf(stderr, "cannot read %s\n", pp); return 1; }
	gm_feat *st = gm_feat_new();
	static gm_feature f;
	static char buf[1 << 16];
	static uint8_t img[GM_N];
	printf("# gm168-clean feat v1 mode=%s reset_each=%d\n# name\tstatus\tcount\n",
	       mode == GM_FEAT_ENROLL ? "enroll" : "match", reset_each);
	for (; i < argc; i++) {
		char name[256];
		gm_basename(argv[i], ".pgm", name, sizeof name);
		int q, c;
		if (gm_pgm_read(argv[i], img) || gm_pptab_get(&tab, name, &q, &c)) {
			printf("%s\tERR_INPUT\t0\n", name);
			continue;
		}
		if (reset_each) gm_feat_reset(st);
		gm_feat_extract(st, img, q, c, mode, &f);
		int len = gm_feat_format(&f, buf, sizeof buf);
		printf("%s\tOK\t%d\n", name, f.count);
		if (out) {
			char path[4096];
			snprintf(path, sizeof path, "%s/%s.feat", out, name);
			FILE *fp = fopen(path, "wb");
			if (!fp || fwrite(buf, 1, (size_t)len, fp) != (size_t)len) { perror(path); return 1; }
			fclose(fp);
		}
	}
	gm_feat_free(st);
	gm_pptab_free(&tab);
	return 0;
}
