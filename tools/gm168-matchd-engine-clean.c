/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* gm168-matchd-engine-clean: the matchd engine over stdin/stdout (SPEC/I.md §1, Protocol.md).
 * Usage: gm168-matchd-engine-clean [--veto MODE]. The mode of the veto layer of M comes from
 * --veto own|none, else from GM168_VETO, else it is own. Any other option or mode: exit code 2. */
#include "gm168clean.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LMAX 16777216u

static int read_all(void *buf, size_t n)
{
	return fread(buf, 1, n, stdin) == n;
}

int main(int argc, char **argv)
{
	const char *veto = getenv("GM168_VETO");
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--veto") && i + 1 < argc) veto = argv[++i];
		else if (!strncmp(argv[i], "--veto=", 7)) veto = argv[i] + 7;
		else {
			fprintf(stderr, "usage: %s [--veto own|none]\n", argv[0]);
			return 2;
		}
	}
	gm_engine *e = gm_engine_new();
	uint8_t *pl = malloc(LMAX);
	if (!e || !pl) return 1;
	if (veto && *veto && gm_engine_set_veto(e, veto)) {
		fprintf(stderr, "%s: unknown veto mode '%s' (own, none)\n", argv[0], veto);
		free(pl);
		gm_engine_free(e);
		return 2;
	}
	for (;;) {
		uint8_t h[8];
		if (!read_all(h, 8)) break;
		uint32_t op = h[0] | h[1] << 8 | h[2] << 16 | (uint32_t)h[3] << 24;
		uint32_t len = h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24;
		if (len > LMAX || !read_all(pl, len)) break;
		const uint8_t *out;
		uint32_t n;
		int32_t st = gm_engine_call(e, op, pl, len, &out, &n);
		uint8_t r[8] = { (uint8_t)st, (uint8_t)(st >> 8), (uint8_t)(st >> 16), (uint8_t)((uint32_t)st >> 24),
				 (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
		if (fwrite(r, 1, 8, stdout) != 8 || fwrite(out, 1, n, stdout) != n || fflush(stdout)) break;
	}
	free(pl);
	gm_engine_free(e);
	return 0;
}
