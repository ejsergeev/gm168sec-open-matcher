/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Small file helpers for the tools and tests: IMG8 PGM (FORMATS §3), pp.tsv (FORMATS §5.1). */
#ifndef GM168CLEAN_PGM_H
#define GM168CLEAN_PGM_H

#include "gm168clean.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int n; char (*name)[256]; int *q, *c; } gm_pptab;

static inline void gm_basename(const char *path, const char *ext, char *out, size_t cap)
{
	const char *b = strrchr(path, '/');
	b = b ? b + 1 : path;
	snprintf(out, cap, "%s", b);
	size_t l = strlen(out), e = strlen(ext);
	if (l > e && !strcmp(out + l - e, ext)) out[l - e] = 0;
}

static inline int pgm_token(FILE *fp, int *v)
{
	int ch;
	for (;;) {
		ch = fgetc(fp);
		if (ch == '#') { while (ch != '\n' && ch != EOF) ch = fgetc(fp); continue; }
		if (!isspace(ch)) break;
	}
	if (!isdigit(ch)) return -1;
	*v = 0;
	while (isdigit(ch)) { *v = *v * 10 + (ch - '0'); ch = fgetc(fp); }
	return isspace(ch) ? 0 : -1;  /* exactly one whitespace after maxval is consumed here */
}

/* Accepts any valid P5 80×64 with maxval 255. */
static inline int gm_pgm_read(const char *path, uint8_t img[GM_N])
{
	FILE *fp = fopen(path, "rb");
	if (!fp) return -1;
	int w, h, mx, ok = fgetc(fp) == 'P' && fgetc(fp) == '5' && !pgm_token(fp, &w) && !pgm_token(fp, &h) &&
			      !pgm_token(fp, &mx) && w == GM_W && h == GM_H && mx == 255 &&
			      fread(img, 1, GM_N, fp) == GM_N;
	fclose(fp);
	return ok ? 0 : -1;
}

static inline int gm_pptab_load(const char *path, gm_pptab *t)
{
	FILE *fp = fopen(path, "r");
	if (!fp) return -1;
	char line[1024];
	int cap = 0;
	memset(t, 0, sizeof *t);
	while (fgets(line, sizeof line, fp)) {
		if (line[0] == '#') continue;
		char nm[256];
		int rc, q, c;
		if (sscanf(line, "%255s %d %d %d", nm, &rc, &q, &c) != 4) continue;
		if (t->n == cap) {
			cap = cap ? 2 * cap : 64;
			t->name = realloc(t->name, (size_t)cap * sizeof *t->name);
			t->q = realloc(t->q, (size_t)cap * sizeof *t->q);
			t->c = realloc(t->c, (size_t)cap * sizeof *t->c);
		}
		snprintf(t->name[t->n], 256, "%s", nm);
		t->q[t->n] = q;
		t->c[t->n] = c;
		t->n++;
	}
	fclose(fp);
	return 0;
}

static inline int gm_pptab_get(const gm_pptab *t, const char *name, int *q, int *c)
{
	for (int i = 0; i < t->n; i++)
		if (!strcmp(t->name[i], name)) { *q = t->q[i]; *c = t->c[i]; return 0; }
	return -1;
}

static inline void gm_pptab_free(gm_pptab *t)
{
	free(t->name);
	free(t->q);
	free(t->c);
}

#endif
