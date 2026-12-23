# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# Synthetic RAW16 session generator (no biometric data): usage: synth-session.py DARK OUTDIR SEED NFRAMES
import math, random, struct, sys, os
W, H, N = 80, 64, 5120
dark_path, outdir, seed, nframes = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
rnd = random.Random(seed)
d = open(dark_path, 'rb').read()
dark = list(struct.unpack('<5120H', d))
os.makedirs(outdir, exist_ok=True)

def frame(k, p):
    th = p['th'] + (rnd.uniform(-0.3, 0.3) if p['jitter'] else 0)
    per = p['per']; depth = p['depth'] * rnd.uniform(0.7, 1.3) if p['vary'] else p['depth']
    cx, cy = 40 + rnd.uniform(-p['move'], p['move']), 32 + rnd.uniform(-p['move'], p['move'])
    out = []
    for y in range(H):
        for x in range(W):
            if p['curved']:
                r = math.hypot(x - cx, y - cy) + p['spiral'] * math.atan2(y - cy, x - cx)
                ph = 2 * math.pi * r / per
            else:
                ph = 2 * math.pi * ((x - cx) * math.cos(th) + (y - cy) * math.sin(th)) / per
            s = p['base'] + depth * (0.5 + 0.5 * math.sin(ph))
            s *= p['colgain'][x]
            if p['contact'] and math.hypot((x - cx) / p['rx'], (y - cy) / p['ry']) > 1:
                s = p['edge'] * rnd.random()
            s += rnd.gauss(0, p['noise'])
            v = dark[y * W + x] - int(s) + p['offset']
            if rnd.random() < p['spike']:
                v = rnd.choice([0, 4095, 65535, dark[y * W + x] - 3000, dark[y * W + x] + 500])
            if p['deadrect'] and 20 <= x < 30 and 20 <= y < 26:
                v = 10
            out.append(max(0, min(65535, v)))
    return out

P = dict(th=rnd.uniform(0, math.pi), per=rnd.choice([5, 6, 7, 8, 10, 13, 18]),
         depth=rnd.choice([60, 150, 300, 700, 1400, 2500]), base=rnd.choice([0, 100, 400, 1200]),
         noise=rnd.choice([0, 5, 30, 120]), curved=rnd.random() < 0.4, spiral=rnd.choice([0, 0, 3]),
         contact=rnd.random() < 0.4, rx=rnd.uniform(15, 45), ry=rnd.uniform(15, 40), edge=rnd.choice([0, 80, 300]),
         offset=rnd.choice([0, 0, -200, 300]), spike=rnd.choice([0, 0, 0.002, 0.02]),
         deadrect=rnd.random() < 0.2, jitter=rnd.random() < 0.5, vary=rnd.random() < 0.5,
         move=rnd.choice([0, 0, 1, 4]))
stripes = rnd.random() < 0.35
P['colgain'] = [(1 + (rnd.uniform(-0.6, 0.6) if stripes and rnd.random() < 0.4 else 0)) for _ in range(W)]
repeat = rnd.random() < 0.3
prev = None
for k in range(nframes):
    if repeat and prev is not None and rnd.random() < 0.5:
        fr = prev
    else:
        if rnd.random() < 0.15:  # occasional change of regime inside the session
            P['depth'] = rnd.choice([40, 150, 700, 2500]); P['contact'] = rnd.random() < 0.5
            P['noise'] = rnd.choice([0, 30, 200])
        fr = frame(k, P)
    prev = fr
    open(os.path.join(outdir, '%03d-s%d.raw16' % (k, seed)), 'wb').write(struct.pack('<5120H', *fr))
