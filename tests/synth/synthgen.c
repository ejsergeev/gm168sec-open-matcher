/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Copyright (C) 2026 gm168-clean contributors */
/* synthgen: synthetic GM168SEC frames for the public tests (no biometric data).
 *
 *   synthgen OUTDIR
 *
 * Writes OUTDIR/dark.raw16 (a synthetic dark frame), OUTDIR/dark-bad.raw16 (a dark frame the engine
 * must refuse) and OUTDIR/frames/syn-*.raw16. Everything is integer arithmetic driven by one fixed seed
 * (SEED below), so the bytes are the same on every platform.
 *
 * A synthetic "finger" is a ridge field on a 192x160 plane: a plane wave whose direction turns slowly
 * across the plane (curved ridges), plus phase singularities at random points (each one ends or splits
 * a ridge — the minutiae). A touch is a 80x64 window of that plane, shifted and slightly rotated,
 * pressed with an elliptic contact area, mapped to raw values as dark - signal (FORMATS §2). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEED 0x47313638u /* "G168" */
#define W 80
#define H 64
#define N (W * H)
#define TURN 65536 /* full turn in phase units */

static uint64_t rs;
static uint32_t rnd(void) /* splitmix64 */
{
	uint64_t z = (rs += 0x9e3779b97f4a7c15ull);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
	return (uint32_t)((z ^ (z >> 31)) >> 32);
}
static int urange(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }
static int gauss(int sd) /* sum of four uniforms, about N(0, sd) */
{
	int s = 0;
	for (int i = 0; i < 4; i++) s += (int)(rnd() & 0xffff) - 32768;
	return (int)((int64_t)s * sd / 37837);
}

/* CORDIC, 1.15 fixed point angles in TURN units: atan(2^-i) * TURN / (2*pi), rounded */
static const int32_t ATAN_T[16] = { 8192, 4836, 2555, 1297, 651, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1, 0 };
#define CORDIC_K 39797 /* 65536 * prod(1/sqrt(1+2^-2i)) */

static void sincos_t(int32_t a, int32_t *s, int32_t *c) /* a in TURN units; result scaled by 65536 */
{
	a &= TURN - 1;
	int q = a / (TURN / 4);
	a -= q * (TURN / 4);
	if (a > TURN / 8) { /* reduce to [0, 1/8] with the complementary angle */
		int32_t s2, c2;
		sincos_t(TURN / 4 - a, &s2, &c2);
		int32_t t = s2; s2 = c2; c2 = t;
		for (int k = 0; k < q; k++) { t = s2; s2 = c2; c2 = -t; }
		*s = s2; *c = c2;
		return;
	}
	int64_t x = CORDIC_K, y = 0, z = a;
	for (int i = 0; i < 16; i++) {
		int64_t nx, ny;
		if (z >= 0) { nx = x - (y >> i); ny = y + (x >> i); z -= ATAN_T[i]; }
		else { nx = x + (y >> i); ny = y - (x >> i); z += ATAN_T[i]; }
		x = nx; y = ny;
	}
	int32_t ss = (int32_t)y, cc = (int32_t)x;
	for (int k = 0; k < q; k++) { int32_t t = ss; ss = cc; cc = -t; }
	*s = ss; *c = cc;
}

static int32_t atan2_t(int32_t y, int32_t x) /* TURN units, 0..TURN-1 */
{
	if (!x && !y) return 0;
	int32_t base = 0;
	int64_t X = x, Y = y;
	if (X < 0) { X = -X; Y = -Y; base = TURN / 2; }
	X <<= 8; Y <<= 8;
	int64_t z = 0;
	for (int i = 0; i < 16; i++) {
		int64_t nx, ny;
		if (Y > 0) { nx = X + (Y >> i); ny = Y - (X >> i); z += ATAN_T[i]; }
		else { nx = X - (Y >> i); ny = Y + (X >> i); z -= ATAN_T[i]; }
		X = nx; Y = ny;
	}
	return (int32_t)((base + z) & (TURN - 1));
}

/* ---- fingers ---------------------------------------------------------------------------------- */

#define PW 192
#define PH 160
#define MAXSING 24

typedef struct {
	int per;        /* ridge period, 1/16 pixel */
	int th0, dth_x, dth_y; /* direction at the centre and its drift per 64 px (TURN units) */
	int ns, sx[MAXSING], sy[MAXSING], sg[MAXSING];
	int32_t phase[PW * PH]; /* TURN units */
} finger;

static void make_finger(finger *f)
{
	f->per = urange(7 * 16, 9 * 16);
	f->th0 = urange(0, TURN - 1);
	f->dth_x = urange(-3000, 3000);
	f->dth_y = urange(-3000, 3000);
	f->ns = urange(14, MAXSING);
	for (int i = 0; i < f->ns; i++) {
		f->sx[i] = urange(8, PW - 9);
		f->sy[i] = urange(8, PH - 9);
		f->sg[i] = (rnd() & 1) ? 1 : -1;
	}
	/* integrate the wave along rows and columns so that the turning direction stays smooth */
	for (int y = 0; y < PH; y++)
		for (int x = 0; x < PW; x++) {
			int u = x - PW / 2, v = y - PH / 2;
			int32_t th = f->th0 + (int32_t)((int64_t)f->dth_x * u / 64) + (int32_t)((int64_t)f->dth_y * v / 64);
			int32_t s, c;
			sincos_t(th, &s, &c);
			int64_t d = ((int64_t)u * c + (int64_t)v * s) >> 4; /* projection, 1/4096 px */
			int32_t ph = (int32_t)(d * TURN / ((int64_t)f->per * 256));
			for (int i = 0; i < f->ns; i++) ph += f->sg[i] * atan2_t(y - f->sy[i], x - f->sx[i]);
			f->phase[y * PW + x] = ph;
		}
}

typedef struct {
	int dx, dy, rot;    /* window centre offset on the plane (px) and rotation (TURN units) */
	int base, depth;    /* signal offset and ridge depth (raw units) */
	int noise;          /* noise sd */
	int rx, ry, ecx, ecy; /* contact ellipse radii and centre (px); rx = 0: no finger at all */
	int spikes;         /* number of 0 / 4095 / 65535 pixels */
} touch;

static uint16_t dark[N];

static void make_dark(void)
{
	int col[W];
	for (int x = 0; x < W; x++) col[x] = gauss(40) + (x == 0 ? -400 : 0);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int v = 2450 + col[x] - (y < 8 ? (8 - y) * 90 : 0) + y * 2 + gauss(25);
			dark[y * W + x] = (uint16_t)v;
		}
}

static void render(const finger *f, const touch *t, uint16_t *out)
{
	int32_t s, c;
	sincos_t(t->rot, &s, &c);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			int sig = gauss(t->noise) + 30;
			if (t->rx) {
				int u = x - W / 2, v = y - H / 2;
				int64_t pu = ((int64_t)u * c - (int64_t)v * s) >> 16, pv = ((int64_t)u * s + (int64_t)v * c) >> 16;
				int px = PW / 2 + t->dx + (int)pu, py = PH / 2 + t->dy + (int)pv;
				px = px < 0 ? 0 : px >= PW ? PW - 1 : px;
				py = py < 0 ? 0 : py >= PH ? PH - 1 : py;
				int64_t ex = (int64_t)(x - t->ecx) * 256 / t->rx, ey = (int64_t)(y - t->ecy) * 256 / t->ry;
				int64_t e2 = ex * ex + ey * ey; /* 65536 at the contact edge */
				if (e2 < 65536 * 3 / 2) {
					int32_t rs_, rc_;
					sincos_t(f->phase[py * PW + px], &rs_, &rc_);
					int ridge = (65536 + rs_) / 2; /* 0..65536 */
					int amp = e2 < 65536 ? 256 : (int)(256 - (e2 - 65536) * 256 / 32768);
					sig += (t->base + (int)((int64_t)t->depth * ridge >> 16)) * amp / 256;
				}
			}
			int v = dark[y * W + x] - sig;
			out[y * W + x] = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
		}
	for (int i = 0; i < t->spikes; i++) {
		static const uint16_t SV[3] = { 0, 4095, 65535 };
		out[urange(0, N - 1)] = SV[rnd() % 3];
	}
}

static const char *outdir;

static void save(const char *name, const uint16_t *v)
{
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", outdir, name);
	FILE *fp = fopen(path, "wb");
	if (!fp) { perror(path); exit(1); }
	for (int i = 0; i < N; i++) { fputc(v[i] & 0xff, fp); fputc(v[i] >> 8, fp); }
	if (fclose(fp)) { perror(path); exit(1); }
}

static touch normal_touch(void)
{
	touch t = { 0 };
	t.dx = urange(-14, 14); t.dy = urange(-12, 12);
	t.rot = urange(-1400, 1400);
	t.base = urange(300, 450); t.depth = urange(550, 800);
	t.noise = urange(15, 45);
	t.rx = urange(36, 60); t.ry = urange(30, 52);
	t.ecx = W / 2 + urange(-8, 8); t.ecy = H / 2 + urange(-6, 6);
	return t;
}

#define NFINGER 4
static finger fing[NFINGER];

int main(int argc, char **argv)
{
	if (argc != 2) { fprintf(stderr, "usage: synthgen OUTDIR\n"); return 2; }
	outdir = argv[1];
	rs = SEED;
	make_dark();
	save("dark.raw16", dark);
	uint16_t fr[N];
	memset(fr, 0, sizeof fr); /* fills nothing: refused at INIT (P0, 85 % check) */
	save("dark-bad.raw16", fr);
	for (int k = 0; k < NFINGER; k++) make_finger(&fing[k]);

	char name[256];
	/* per finger: enrolment touches near the centre, verification touches anywhere */
	static const int NE = 22, NG = 10;
	for (int k = 0; k < NFINGER; k++) {
		for (int i = 0; i < NE; i++) {
			touch t = normal_touch();
			t.dx = urange(-22, 22); t.dy = urange(-18, 18); t.rot = urange(-2500, 2500);
			render(&fing[k], &t, fr);
			snprintf(name, sizeof name, "frames/syn-f%d-enroll-%02d.raw16", k, i);
			save(name, fr);
			if (i == 3) { /* the same touch again: a duplicate */
				snprintf(name, sizeof name, "frames/syn-f%d-enroll-%02dx.raw16", k, i);
				save(name, fr);
			}
		}
		for (int i = 0; i < NG; i++) {
			touch t = normal_touch();
			render(&fing[k], &t, fr);
			snprintf(name, sizeof name, "frames/syn-f%d-touch-%02d.raw16", k, i);
			save(name, fr);
		}
	}
	/* special frames, all on finger 0 */
	touch t = normal_touch();
	t.rx = 0;
	render(&fing[0], &t, fr);
	save("frames/syn-x-nofinger.raw16", fr); /* nothing pressed */
	t = normal_touch();
	t.rx = 16; t.ry = 14; t.ecx = 14; t.ecy = 12;
	render(&fing[0], &t, fr);
	save("frames/syn-x-corner.raw16", fr); /* small contact: low coverage */
	t = normal_touch();
	t.depth = 25; t.noise = 60;
	render(&fing[0], &t, fr);
	save("frames/syn-x-faint.raw16", fr); /* no ridge contrast: low quality */
	t = normal_touch();
	t.spikes = 900;
	render(&fing[0], &t, fr);
	save("frames/syn-x-spikes.raw16", fr); /* defective pixels */
	memset(fr, 0, sizeof fr);
	save("frames/syn-x-zero.raw16", fr); /* fails the fill check (rc 10666) */
	for (int i = 0; i < N; i++) fr[i] = (uint16_t)(i & 1 ? 4095 : 0);
	save("frames/syn-x-stripes.raw16", fr);
	return 0;
}
