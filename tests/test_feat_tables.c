/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Tables T1–T4 of module F (SPEC/F-tables.md v2).
 *
 *   test_feat_tables OUTDIR
 *
 * 1. Builds the tables again in this process (gm_feat_tables_build, compiled with the flags of this
 *    build) and compares them with the arrays compiled into the library.
 * 2. Writes the compiled-in tables to OUTDIR/T1.bin … T4.bin in a fixed byte layout; tests/feat_tables.sh
 *    compares their sha256 with tests/feat_tables.sha256. No table value is written in the tests.
 *
 * Layout: T1 — the 13 kernels L0…L8, A0, A1, B0, B1 one after another, each tap as u32 little-endian;
 * T2 — 12 × 7 × (dx, dy) as signed bytes; T3, T4 — 256 bytes each. */
#include "../src/feat_tables.h"

#include <stdio.h>
#include <string.h>

static int put(const char *dir, const char *name, const uint8_t *p, size_t n)
{
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(p, 1, n, f) != n || fclose(f)) {
		fprintf(stderr, "test_feat_tables: cannot write %s\n", path);
		return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	static const uint32_t *const K[GM_T1_KERNELS] = {
		GM_T1_L0, GM_T1_L1, GM_T1_L2, GM_T1_L3, GM_T1_L4, GM_T1_L5, GM_T1_L6,
		GM_T1_L7, GM_T1_L8, GM_T1_A0, GM_T1_A1, GM_T1_B0, GM_T1_B1 };
	static const int KN[GM_T1_KERNELS] = { 7, 9, 7, 7, 9, 9, 11, 13, 15, 9, 7, 9, 7 };
	static gm_feat_tables t;
	static uint8_t b1[GM_T1_KERNELS * GM_T1_MAXLEN * 4];
	gm_feat_tables_margin m;
	size_t n1 = 0;
	int bad = 0;
	if (argc != 2) {
		fprintf(stderr, "usage: test_feat_tables OUTDIR\n");
		return 2;
	}
	gm_feat_tables_build(&t, &m);
	for (int i = 0; i < GM_T1_KERNELS; i++) {
		if (t.t1[i].n != KN[i]) { printf("T1 %s: length %d, declared %d\n", t.t1[i].name, t.t1[i].n, KN[i]); bad++; continue; }
		for (int k = 0; k < KN[i]; k++) {
			if (t.t1[i].w[k] != K[i][k]) {
				if (!bad) printf("first difference: T1 %s tap %d\n", t.t1[i].name, k);
				bad++;
			}
			for (int s = 0; s < 4; s++) b1[n1++] = (uint8_t)(K[i][k] >> (8 * s));
		}
	}
	for (int j = 0; j < 12; j++)
		for (int k = 0; k < 7; k++)
			for (int c = 0; c < 2; c++)
				if (t.t2[j][k][c] != GM_T2[j][k][c]) {
					if (!bad) printf("first difference: T2 direction %d offset %d\n", j, k);
					bad++;
				}
	for (int i = 0; i < 256; i++) {
		if (t.t3[i] != GM_T3[i]) { if (!bad) printf("first difference: T3 index %d\n", i); bad++; }
		if (t.t4[i] != GM_T4[i]) { if (!bad) printf("first difference: T4 index %d\n", i); bad++; }
	}
	printf("feat tables: rebuilt %s the compiled-in ones (%d differences); margins T1 %.3e T2 %.3e T3 %.3e\n",
	       bad ? "DIFFER from" : "equal", bad, m.t1, m.t2, m.t3);
	if (put(argv[1], "T1.bin", b1, n1) || put(argv[1], "T2.bin", (const uint8_t *)GM_T2, sizeof GM_T2) ||
	    put(argv[1], "T3.bin", GM_T3, 256) || put(argv[1], "T4.bin", GM_T4, 256))
		return 1;
	return bad != 0;
}
