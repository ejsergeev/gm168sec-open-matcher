/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* Test of module I on protocol vectors (FORMATS §11): every case is one engine, its in/script is
 * run line by line and each reply is checked against expected/requests.tsv (§11.6) and every returned
 * template against expected/templates.tsv (sha256 and length of the bytes on the wire).
 * Usage: test_engine ROOT [CASE...]   (ROOT = vectors/<set>/I; cases: ROOT/sess<N>/<case> and ROOT/syn/<case>).
 * V=1: first difference in detail; KEEP=DIR: write the returned templates as DIR/<case>/T<k>.gmtpl;
 * RECORD=1: no checks — write this engine's answers as <case>/expected/{requests,templates}.tsv and
 * T<k>.gmtpl (used for the synthetic tests, tests/synth). */
#include "gm168clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* ---- SHA-256 (FIPS 180-4) ---- */
static const uint32_t K256[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(uint32_t h[8], const uint8_t *p)
{
	uint32_t w[64], a[8];
	for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
	for (int i = 16; i < 64; i++) {
		uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	memcpy(a, h, sizeof a);
	for (int i = 0; i < 64; i++) {
		uint32_t t1 = a[7] + (ROR(a[4], 6) ^ ROR(a[4], 11) ^ ROR(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K256[i] + w[i];
		uint32_t t2 = (ROR(a[0], 2) ^ ROR(a[0], 13) ^ ROR(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
		memmove(a + 1, a, 7 * sizeof *a);
		a[4] += t1;
		a[0] = t1 + t2;
	}
	for (int i = 0; i < 8; i++) h[i] += a[i];
}

static void sha256_hex(const uint8_t *d, size_t n, char hex[65])
{
	uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	size_t i = 0;
	for (; i + 64 <= n; i += 64) sha_block(h, d + i);
	uint8_t b[128] = { 0 };
	size_t r = n - i;
	memcpy(b, d + i, r);
	b[r] = 0x80;
	size_t L = r + 9 <= 64 ? 64 : 128;
	uint64_t bits = (uint64_t)n * 8;
	for (int k = 0; k < 8; k++) b[L - 1 - k] = (uint8_t)(bits >> (8 * k));
	sha_block(h, b);
	if (L == 128) sha_block(h, b + 64);
	for (int k = 0; k < 8; k++) sprintf(hex + 8 * k, "%08x", h[k]);
}

/* ---- helpers ---- */
static uint8_t *slurp(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = malloc((size_t)n + 1);
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	b[n] = 0;
	fclose(f);
	if (len) *len = (size_t)n;
	return b;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

#define MAXT 512
static const char *ROOT;
static int verbose, record;

typedef struct { uint8_t *b; uint32_t n; } blob;

static int load_frame(const char *ref, uint8_t *dst)
{
	char p[4096];
	if (!strcmp(ref, "@dark")) snprintf(p, sizeof p, "%s/dark.raw16", ROOT);
	else snprintf(p, sizeof p, "%s/%s", ROOT, ref);
	size_t n;
	uint8_t *b = slurp(p, &n);
	if (!b || n != 10240) { fprintf(stderr, "bad frame %s\n", p); exit(2); }
	memcpy(dst, b, 10240);
	free(b);
	return 0;
}

static const char *opname(uint32_t op)
{
	static const char *nm[] = { "OTHER", "INIT", "QUALITY", "ENROLL_BEGIN", "ENROLL_ADD", "ENROLL_FINISH", "IDENTIFY", "PING" };
	return op < 8 ? nm[op] : "OTHER";
}

/* Reply payload length I.md §1.1 allows for (op, status, payload). */
static int len_ok(uint32_t op, int st, const uint8_t *o, uint32_t n)
{
	switch (op) {
	case 7: return st != 0 || n == 0;
	case 1: return st != 0 || n > 0;
	case 2: return st == 0 ? n == 4 : n == 0;
	case 3: return st == 0 ? n == 4 : n == 0;
	case 4: return (st == 0 || st == 4 || st == 6) ? n == 8 : st == 3 ? (n == 0 || n == 8) : n == 0;
	case 5: return st == 0 ? n > 0 : n == 0;
	case 6:
		if (st != 0) return n == 0;
		if (n < 12) return 0;
		return o[11] ? n >= 16 && get32(o + 12) == n - 16 : n == 12;
	}
	return n == 0;
}

static int run_case(const char *dir, const char *label)
{
	char p[16384];
	snprintf(p, sizeof p, "%s/in/script", dir);
	char *script = (char *)slurp(p, NULL);
	snprintf(p, sizeof p, "%s/expected/requests.tsv", dir);
	char *req = (char *)slurp(p, NULL);
	snprintf(p, sizeof p, "%s/expected/templates.tsv", dir);
	char *tpls = (char *)slurp(p, NULL);
	FILE *rq = NULL, *rt = NULL;
	if (record && script) {  /* RECORD: write what the engine answers instead of checking it */
		snprintf(p, sizeof p, "%s/expected", dir);
		mkdir(p, 0755);
		snprintf(p, sizeof p, "%s/expected/requests.tsv", dir);
		rq = fopen(p, "w");
		snprintf(p, sizeof p, "%s/expected/templates.tsv", dir);
		rt = fopen(p, "w");
		if (!rq || !rt) { printf("%-40s cannot write expected/\n", label); return -1; }
		fputs("# seq\top\tstatus\tquality\tcoverage\tusable\tcount\ttarget\toverlap_a\toverlap_b\tindex\tscore"
		      "\tupdated\ttemplate\n", rq);
		fputs("# template\tsha256\tbytes\n", rt);
		free(req), free(tpls);
		req = strdup("#\n"), tpls = strdup("");
	}
	if (!script || !req || !tpls) { printf("%-40s missing files\n", label); return -1; }

	gm_engine *e = gm_engine_new();
	const char *veto = getenv("GM168_VETO");  /* mode of the veto layer, own by default */
	if (veto && *veto && gm_engine_set_veto(e, veto)) { printf("unknown veto mode %s\n", veto); exit(2); }
	static blob T[MAXT];
	int nt = 0;
	uint8_t *pl = malloc(16777216 + 16);
	int seq = 0, ok = 0, total = 0, fail = 0;
	char *sl = script, *rl = req;
	rl = strchr(rl, '\n') + 1;  /* comment */
	while (*sl && !fail) {
		char *se = strchr(sl, '\n');
		if (se) *se = 0;
		char line[65536];
		snprintf(line, sizeof line, "%s", sl);
		sl = se ? se + 1 : sl + strlen(sl);
		if (!*line) continue;
		seq++;
		char *tok[8] = { 0 };
		int nt_ = 0;
		for (char *s = strtok(line, " "); s && nt_ < 8; s = strtok(NULL, " ")) tok[nt_++] = s;
		uint32_t op = 0, len = 0;
		if (!strcmp(tok[0], "INIT")) { op = 1; load_frame(tok[1], pl); len = 10240; }
		else if (!strcmp(tok[0], "QUALITY")) { op = 2; load_frame(tok[1], pl); len = 10240; }
		else if (!strcmp(tok[0], "EBEGIN")) op = 3;
		else if (!strcmp(tok[0], "EADD")) {
			op = 4; load_frame(tok[1], pl);
			pl[10240] = (uint8_t)atoi(tok[2]), pl[10241] = pl[10242] = pl[10243] = 0;
			len = 10244;
		} else if (!strcmp(tok[0], "EFINISH")) op = 5;
		else if (!strcmp(tok[0], "PING")) op = 7;
		else if (!strcmp(tok[0], "OP")) op = (uint32_t)strtoul(tok[1], NULL, 10);
		else if (!strcmp(tok[0], "SHORT")) {
			op = (uint32_t)strtoul(tok[1], NULL, 10);
			load_frame(tok[2], pl);
			len = (uint32_t)strtoul(tok[3], NULL, 10);
			if (len > 10240) memset(pl + 10240, 0, len - 10240);
		} else if (!strcmp(tok[0], "IDENTIFY")) {
			op = 6; load_frame(tok[1], pl);
			pl[10240] = (uint8_t)atoi(tok[2]), pl[10241] = pl[10242] = pl[10243] = 0;
			put32(pl + 10244, (uint32_t)strtoul(tok[3], NULL, 10));
			len = 10248;
			if (strcmp(tok[4], "-")) {
				/* refs; LONG needs the length of what follows, so lay out first */
				char *refs[64];
				int nr = 0;
				for (char *s = strtok(tok[4], ","); s; s = strtok(NULL, ",")) refs[nr++] = s;
				uint32_t sizes[64];
				for (int i = 0; i < nr; i++) {
					if (refs[i][0] == 'T') {
						int k = atoi(refs[i] + 1);
						if (k < 1 || k > nt) { printf("%-40s seq %d: no template %s\n", label, seq, refs[i]); fail = 1; break; }
						sizes[i] = T[k - 1].n;
					} else
						sizes[i] = 0;
				}
				if (fail) break;
				uint32_t pos = 10248;
				for (int i = 0; i < nr; i++) {
					if (!strcmp(refs[i], "LONG")) {
						uint32_t rest = 0;
						for (int j = i + 1; j < nr; j++) rest += 4 + sizes[j];
						put32(pl + pos, rest + 1);
						pos += 4;
					} else {
						put32(pl + pos, sizes[i]);
						pos += 4;
						if (sizes[i]) memcpy(pl + pos, T[atoi(refs[i] + 1) - 1].b, sizes[i]);
						pos += sizes[i];
					}
				}
				len = pos;
			}
		} else { printf("%-40s bad script line %d\n", label, seq); fail = 1; break; }

		const uint8_t *o;
		uint32_t on;
		int st = gm_engine_call(e, op, pl, len, &o, &on);

		char got[512], tn[16] = "-";
		char c[13][16];
		for (int i = 0; i < 13; i++) strcpy(c[i], "-");
		if (op == 2 && st == 0) sprintf(c[3], "%d", o[0]), sprintf(c[4], "%d", o[1]), sprintf(c[5], "%d", o[2]);
		if (op == 3 && st == 0) sprintf(c[7], "%d", o[0]);
		if (op == 4 && on == 8) {
			sprintf(c[3], "%d", o[0]), sprintf(c[4], "%d", o[1]), sprintf(c[6], "%d", o[2]);
			sprintf(c[7], "%d", o[3]), sprintf(c[8], "%d", o[4]), sprintf(c[9], "%d", o[5]);
		}
		const uint8_t *tb = NULL;
		uint32_t tl = 0;
		if (op == 6 && st == 0 && on >= 12) {
			sprintf(c[3], "%d", o[8]), sprintf(c[4], "%d", o[9]), sprintf(c[5], "%d", o[10]);
			sprintf(c[10], "%d", (int32_t)get32(o)), sprintf(c[11], "%d", (int32_t)get32(o + 4)), sprintf(c[12], "%d", o[11]);
			if (o[11] && on >= 16) tb = o + 16, tl = get32(o + 12);
		}
		if (op == 5 && st == 0) tb = o, tl = on;
		if (tb && nt < MAXT) {
			T[nt].b = malloc(tl);
			memcpy(T[nt].b, tb, tl);
			T[nt].n = tl;
			nt++;
			sprintf(tn, "T%d", nt);
		}
		int n = snprintf(got, sizeof got, "%d\t%s\t%d", seq, opname(op), st);
		for (int i = 3; i < 13; i++) n += snprintf(got + n, sizeof got - (size_t)n, "\t%s", op == 1 ? "-" : c[i]);
		snprintf(got + n, sizeof got - (size_t)n, "\t%s", tn);

		if (rq) {
			char hex[65];
			fprintf(rq, "%s\n", got);
			if (tb) {
				sha256_hex(tb, tl, hex);
				fprintf(rt, "%s\t%s\t%u\n", tn, hex, tl);
				snprintf(p, sizeof p, "%s/expected/%s.gmtpl", dir, tn);
				FILE *f = fopen(p, "wb");
				if (!f || fwrite(tb, 1, tl, f) != tl || fclose(f)) { printf("%-40s cannot write %s\n", label, p); fail = 1; }
			}
			total++, ok++;
			continue;
		}
		char *re = strchr(rl, '\n');
		char exp[512];
		size_t el = re ? (size_t)(re - rl) : strlen(rl);
		if (el >= sizeof exp) el = sizeof exp - 1;
		memcpy(exp, rl, el);
		exp[el] = 0;
		rl = re ? re + 1 : rl + strlen(rl);
		/* INIT: status only (§11.6); compare that */
		int match;
		if (op == 1) {
			char *a = strchr(strchr(exp, '\t') + 1, '\t') + 1, *b = strchr(strchr(got, '\t') + 1, '\t') + 1;
			match = atoi(a) == atoi(b) && (atoi(a) != 0 || on > 0);
		} else
			match = !strcmp(exp, got) && len_ok(op, st, o, on);
		total++;
		if (match && tb) {
			/* template line */
			char key[32], *q = tpls, hex[65];
			snprintf(key, sizeof key, "\n%s\t", tn);
			q = strstr(q, key);
			sha256_hex(tb, tl, hex);
			char want[65] = "";
			unsigned long wl = 0;
			if (q) sscanf(q + strlen(key), "%64s %lu", want, &wl);
			total++;
			if (!q || strcmp(want, hex) || wl != tl) {
				printf("%-40s seq %d: template %s sha %.12s… %u bytes, expected %.12s… %lu\n", label, seq, tn, hex, tl, want, wl);
				if (verbose) {
					char cmd[40000];
					snprintf(p, sizeof p, "%s/test_engine_%s.gmtpl", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", tn);
					FILE *f = fopen(p, "wb");
					fwrite(tb, 1, tl, f);
					fclose(f);
					snprintf(cmd, sizeof cmd, "f=%s/expected/%s.gmtpl.gz; [ -f $f ] && gzip -dc $f | diff - %s | head -6", dir, tn, p);
					if (system(cmd)) {}
				}
				fail = 1;
			} else
				ok++;
		}
		if (!match) {
			printf("%-40s seq %d: got %s | expected %s%s\n", label, seq, got, exp, len_ok(op, st, o, on) ? "" : " (payload length)");
			fail = 1;
		} else
			ok++;
	}
	const char *keep = getenv("KEEP");
	if (keep) {
		snprintf(p, sizeof p, "%s/%s", keep, label);
		for (char *s = p + strlen(keep) + 1; *s; s++) if (*s == '/') *s = '_';
		mkdir(keep, 0755);
		mkdir(p, 0755);
		for (int i = 0; i < nt; i++) {
			char q[20000];
			snprintf(q, sizeof q, "%s/T%d.gmtpl", p, i + 1);
			FILE *f = fopen(q, "wb");
			if (f) { fwrite(T[i].b, 1, T[i].n, f); fclose(f); }
		}
	}
	for (int i = 0; i < nt; i++) free(T[i].b);
	if (rq && (fclose(rq) | fclose(rt))) fail = 1;
	if (!fail && *rl) { printf("%-40s script shorter than requests.tsv\n", label); fail = 1; }
	printf("%-40s %d/%d%s\n", label, ok, fail ? -1 : total, fail ? " FAIL" : "");
	free(pl);
	free(script), free(req), free(tpls);
	gm_engine_free(e);
	return fail ? -1 : ok;
}

static int cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: test_engine ROOT [CASE...]\n"); return 2; }
	ROOT = argv[1];
	setvbuf(stdout, NULL, _IOLBF, 0);
	verbose = getenv("V") != NULL;
	record = getenv("RECORD") != NULL;
	char *cases[1024];
	int nc = 0;
	if (argc > 2)
		for (int i = 2; i < argc; i++) cases[nc++] = strdup(argv[i]);
	else {
		DIR *d = opendir(ROOT);
		struct dirent *s;
		while (d && (s = readdir(d)))
			if (!strncmp(s->d_name, "sess", 4) || !strcmp(s->d_name, "syn")) {
				char p[4096];
				snprintf(p, sizeof p, "%s/%s", ROOT, s->d_name);
				DIR *d2 = opendir(p);
				struct dirent *c;
				while (d2 && (c = readdir(d2))) {
					char q[8192];
					struct stat sb;
					snprintf(q, sizeof q, "%s/%s/in/script", p, c->d_name);
					if (c->d_name[0] != '.' && !stat(q, &sb) && nc < 1024) {
						snprintf(q, sizeof q, "%s/%s", s->d_name, c->d_name);
						cases[nc++] = strdup(q);
					}
				}
				if (d2) closedir(d2);
			}
		if (d) closedir(d);
	}
	qsort(cases, (size_t)nc, sizeof *cases, cmp);
	int bad = 0, total = 0;
	for (int i = 0; i < nc; i++) {
		char p[8192];
		snprintf(p, sizeof p, "%s/%s", ROOT, cases[i]);
		int r = run_case(p, cases[i]);
		if (r < 0) bad++;
		else total += r;
		free(cases[i]);
	}
	printf("TOTAL: %d cases ok, %d failed; %d checks\n", nc - bad, bad, total);
	return bad != 0;
}
