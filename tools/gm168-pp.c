/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-pp: run module P like `gm168-oracle pp --reset-each` (FORMATS.md §5.1). */
#include "gm168clean.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void frame_name(const char *path, char *out, size_t sz)
{
	const char *b = strrchr(path, '/');
	b = b ? b + 1 : path;
	snprintf(out, sz, "%s", b);
	char *dot = strrchr(out, '.');
	if (dot && dot != out) *dot = 0;
}

int main(int argc, char **argv)
{
	const char *dark = NULL, *outdir = NULL;
	int i = 1;
	if (argc > 1 && !strcmp(argv[1], "pp")) i++;
	for (; i < argc && argv[i][0] == '-'; i++) {
		if (!strcmp(argv[i], "--dark") && i + 1 < argc) dark = argv[++i];
		else if (!strcmp(argv[i], "--out") && i + 1 < argc) outdir = argv[++i];
		else break;
	}
	if (!dark) {
		fprintf(stderr, "usage: gm168-pp [pp] --dark D [--out DIR] RAW...\n");
		return 2;
	}
	static uint16_t d[GM_N], raw[GM_N];
	if (read_raw(dark, d)) { fprintf(stderr, "bad dark frame %s\n", dark); return 1; }
	gm_pp *s = gm_pp_new(d);
	if (!s) { fprintf(stderr, "dark frame rejected\n"); return 1; }
	/* every frame is processed on its own (the oracle's --reset-each) */
	printf("# gm168-clean pp v2\n# name\trc\tquality\tcoverage\n");
	for (; i < argc; i++) {
		char name[256];
		frame_name(argv[i], name, sizeof name);
		if (read_raw(argv[i], raw)) { printf("%s\tERR_INPUT\t-\t-\n", name); continue; }
		uint8_t img[GM_N];
		int q, c, rc = gm_pp_frame(s, raw, img, &q, &c);
		printf("%s\t%d\t%d\t%d\n", name, rc, q, c);
		if (outdir) {
			char p[4096];
			snprintf(p, sizeof p, "%s/%s.pgm", outdir, name);
			FILE *f = fopen(p, "wb");
			if (f) { fprintf(f, "P5\n80 64\n255\n"); fwrite(img, 1, GM_N, f); fclose(f); }
		}
	}
	gm_pp_free(s);
	return 0;
}
