/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Runs module P over test vectors (FORMATS.md §9) and compares with the reference outputs of the
 * fresh mode (every frame as the first of a session), which is how P processes every frame (A-S8p1).
 * The session-mode references (fresh/ vs session/) are not compared: they include adaptation between
 * frames, which this tree does not have.
 * usage: test_pp VECTORS/dev/P [set...]   — prints "N/M совпало" per case and the first mismatch. */
#include "gm168clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_file(const char *path, uint8_t *buf, size_t want)
{
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	size_t n = fread(buf, 1, want + 1, f);
	fclose(f);
	return n == want ? 0 : -1;
}

static int read_raw(const char *path, uint16_t *v)
{
	static uint8_t b[2 * GM_N];
	if (read_file(path, b, sizeof b)) return -1;
	for (int i = 0; i < GM_N; i++) v[i] = (uint16_t)(b[2 * i] | b[2 * i + 1] << 8);
	return 0;
}

static int read_pgm(const char *path, uint8_t *img)
{
	static uint8_t b[13 + GM_N];
	if (read_file(path, b, sizeof b) || memcmp(b, "P5\n80 64\n255\n", 13)) return -1;
	memcpy(img, b + 13, GM_N);
	return 0;
}

static int is_dir_entry(const struct dirent *e) { return e->d_name[0] != '.'; }
static int is_raw(const struct dirent *e)
{
	size_t l = strlen(e->d_name);
	return l > 6 && !strcmp(e->d_name + l - 6, ".raw16");
}

typedef struct { char name[256]; char rc[32]; int q, c; } row_t;

static int read_tsv(const char *path, row_t *rows, int max)
{
	FILE *f = fopen(path, "r");
	if (!f) return -1;
	char line[1024];
	int n = 0;
	while (fgets(line, sizeof line, f) && n < max) {
		if (line[0] == '#' || line[0] == '\n') continue;
		char q[32] = "-", c[32] = "-";
		if (sscanf(line, "%255s %31s %31s %31s", rows[n].name, rows[n].rc, q, c) < 2) continue;
		rows[n].q = atoi(q);
		rows[n].c = atoi(c);
		n++;
	}
	fclose(f);
	return n;
}

static int total_ok, total_all, verbose;

static void run_case(const char *dark_path, const char *casedir, const char *label)
{
	static uint16_t dark[GM_N], raw[GM_N];
	if (read_raw(dark_path, dark)) { printf("%s: cannot read dark\n", label); return; }
	char p[4096];
	snprintf(p, sizeof p, "%s/in", casedir);
	struct dirent **ents;
	int nf = scandir(p, &ents, is_raw, alphasort);
	if (nf < 0) { printf("%s: no in/\n", label); return; }

	{
		const char *mname = "fresh";
		static row_t rows[1024];
		snprintf(p, sizeof p, "%s/%s/pp.tsv", casedir, mname);
		int nr = read_tsv(p, rows, 1024);
		gm_pp *s = gm_pp_new(dark);
		int ok = 0, first = 1;
		for (int k = 0; k < nf; k++) {
			char name[256];
			snprintf(name, sizeof name, "%s", ents[k]->d_name);
			name[strlen(name) - 6] = 0;
			snprintf(p, sizeof p, "%s/in/%s", casedir, ents[k]->d_name);
			read_raw(p, raw);
			uint8_t img[GM_N], ref[GM_N];
			int q, c, rc = gm_pp_frame(s, raw, img, &q, &c);
			char rcs[32];
			snprintf(rcs, sizeof rcs, "%d", rc);
			const row_t *r = k < nr ? &rows[k] : NULL;
			char why[512] = "";
			if (!r || strcmp(r->name, name)) snprintf(why, sizeof why, "no reference row");
			else if (strcmp(r->rc, rcs)) snprintf(why, sizeof why, "rc expected %s got %s", r->rc, rcs);
			else if (r->q != q) snprintf(why, sizeof why, "quality expected %d got %d", r->q, q);
			else if (r->c != c) snprintf(why, sizeof why, "coverage expected %d got %d", r->c, c);
			else {
				snprintf(p, sizeof p, "%s/%s/%s.pgm", casedir, mname, name);
				if (read_pgm(p, ref)) snprintf(why, sizeof why, "cannot read %s", p);
				else {
					int nd = 0, fx = -1, fy = -1;
					for (int i = 0; i < GM_N; i++)
						if (img[i] != ref[i]) {
							if (!nd) { fx = i % GM_W; fy = i / GM_W; }
							nd++;
						}
					if (nd)
						snprintf(why, sizeof why,
							 "image: %d px differ, first (%d,%d) expected %d got %d",
							 nd, fx, fy, ref[fy * GM_W + fx], img[fy * GM_W + fx]);
				}
			}
			if (!why[0]) ok++;
			else if (first || verbose) {
				printf("  %s/%s %s: %s\n", label, mname, name, why);
				first = 0;
			}
		}
		printf("%s/%s: %d/%d\n", label, mname, ok, nf);
		total_ok += ok;
		total_all += nf;
		gm_pp_free(s);
	}
	for (int k = 0; k < nf; k++) free(ents[k]);
	free(ents);
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: test_pp [-v] VECTORS/dev/P [set...]\n"); return 2; }
	int a = 1;
	if (!strcmp(argv[a], "-v")) { verbose = 1; a++; }
	const char *root = argv[a++];
	char dark[4096];
	snprintf(dark, sizeof dark, "%s/dark.raw16", root);
	const char *defsets[] = { "syn", "sess1", "sess2", "sess3" };
	const char **sets = a < argc ? (const char **)argv + a : defsets;
	int nsets = a < argc ? argc - a : 4;
	for (int si = 0; si < nsets; si++) {
		char sd[4096];
		snprintf(sd, sizeof sd, "%s/%s", root, sets[si]);
		struct dirent **cs;
		int nc = scandir(sd, &cs, is_dir_entry, alphasort);
		if (nc < 0) continue;
		for (int c = 0; c < nc; c++) {
			char cd[4096], label[512];
			snprintf(cd, sizeof cd, "%s/%s", sd, cs[c]->d_name);
			snprintf(label, sizeof label, "%s/%s", sets[si], cs[c]->d_name);
			run_case(dark, cd, label);
			free(cs[c]);
		}
		free(cs);
	}
	printf("TOTAL: %d/%d\n", total_ok, total_all);
	return total_ok == total_all ? 0 : 1;
}
