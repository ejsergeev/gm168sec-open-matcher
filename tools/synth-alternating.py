# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
# Alternating full-contact synthetic session (no biometric data), 125 frames; keeps n growing past 100.
# usage: synth-alternating.py DARK OUTDIR SEED NOISE DEPTH
import math, struct, sys, random
W,H=80,64; dark_path, out, seed, noise, depth = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5])
dark=struct.unpack('<5120H',open(dark_path,'rb').read())
rnd=random.Random(seed)
for k in range(125):
    th = (k % 4) * math.pi / 4; per = 6 + (k % 3); ph0 = rnd.uniform(0, 6.28)
    fr=[]
    for y in range(H):
        for x in range(W):
            s = 400 + depth*(0.5+0.5*math.sin(2*math.pi*(x*math.cos(th)+y*math.sin(th))/per + ph0)) + rnd.gauss(0, noise)
            fr.append(max(0, min(65535, dark[y*W+x]-int(s))))
    open(f'{out}/{k:03d}-alt{seed}.raw16','wb').write(struct.pack('<5120H',*fr))
