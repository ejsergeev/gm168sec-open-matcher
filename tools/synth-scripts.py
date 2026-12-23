#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
"""Write the protocol scenarios of the synthetic tests (tests/synth/I-off/<case>/script, FORMATS §11.2).

  synth-scripts.py ENGINE ROOT OUTDIR

ENGINE is an engine binary speaking Protocol.md on stdio (build/gm168-matchd-engine-clean); ROOT is
the synthetic input directory made by synthgen (dark.raw16, dark-bad.raw16, frames/). Choices that
depend on replies (which template a request names) are taken here, so every script runs line by line
without branches. Frame paths in scripts are relative to ROOT/../I (the test root). The engine has no
learning: IDENTIFY requests with Lq = 1 are part of the scenarios and must answer without a template.
"""
import os, struct, subprocess, sys

engine, root, outdir = sys.argv[1:4]
F = lambda name: '../in/frames/syn-%s.raw16' % name


class Run:
    def __init__(self):
        self.p = subprocess.Popen([engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.lines, self.t = [], 0

    def call(self, line, op, pl=b''):
        self.lines.append(line)
        self.p.stdin.write(struct.pack('<II', op, len(pl)) + pl)
        self.p.stdin.flush()
        st, n = struct.unpack('<iI', self.p.stdout.read(8))
        return st, self.p.stdout.read(n) if n else b''

    def frame(self, ref):
        return open(os.path.join(root, ref[6:] if ref.startswith('../in/') else ref), 'rb').read()

    def init(self, ref='@dark'):
        return self.call('INIT ' + ref, 1, self.frame('dark.raw16' if ref == '@dark' else ref))

    def quality(self, ref): return self.call('QUALITY ' + ref, 2, self.frame(ref))
    def ebegin(self): return self.call('EBEGIN', 3)

    def eadd(self, ref, force=0):
        return self.call('EADD %s %d' % (ref, force), 4, self.frame(ref) + bytes([force, 0, 0, 0]))

    def efinish(self):
        st, r = self.call('EFINISH', 5)
        if st == 0:
            self.t += 1
            self.tpl[self.t] = r
        return st, self.t if st == 0 else None

    def identify(self, ref, learn, refs, n=None):
        n = len(refs) if n is None else n
        pl = self.frame(ref) + bytes([learn, 0, 0, 0]) + struct.pack('<I', n)
        for k in refs:
            pl += struct.pack('<I', len(self.tpl[k])) + self.tpl[k]
        st, r = self.call('IDENTIFY %s %d %d %s' % (ref, learn, n, ','.join('T%d' % k for k in refs) or '-'), 6, pl)
        new = None
        if st == 0 and r[11]:
            self.t += 1
            self.tpl[self.t] = r[16:16 + struct.unpack('<I', r[12:16])[0]]
            new = self.t
        idx, score = struct.unpack('<ii', r[:8]) if st == 0 else (None, None)
        return st, idx, score, new

    def raw(self, line, op, pl=b''): return self.call(line, op, pl)

    def save(self, case):
        d = os.path.join(outdir, case)
        os.makedirs(d, exist_ok=True)
        open(os.path.join(d, 'script'), 'w').write('\n'.join(self.lines) + '\n')
        self.p.stdin.close()
        self.p.wait()


Run.tpl = None


def new():
    r = Run()
    r.tpl = {}
    return r


def enrol(r, k, frames=22, extra=()):
    r.ebegin()
    for i in range(frames):
        r.eadd(F('f%d-enroll-%02d' % (k, i)))
        if i == 3:
            r.eadd(F('f%d-enroll-03x' % k))  # the same touch again: duplicate (6)
    for e in extra:
        r.eadd(F(e))
    return r.efinish()[1]


# 1. enrolment and verification of one finger, Lq = 1, impostors in between
r = new()
r.init()
r.raw('PING', 7)
for q in ('f0-touch-00', 'x-faint', 'x-corner', 'x-nofinger', 'x-spikes'):
    r.quality(F(q))
r.ebegin()
for i in range(22):
    r.eadd(F('f2-enroll-%02d' % i))
    if i == 3:
        r.eadd(F('f2-enroll-03x'))
    if i == 5:
        r.eadd(F('x-faint'))   # poor image (4)
        r.eadd(F('x-corner'))  # poor image (4)
r.eadd(F('f2-enroll-03x'), 1)  # after the target: no F, no sample
cur = r.efinish()[1]
for i in range(10):
    for who in ('f2', 'f%d' % (i % 4)):
        st, idx, sc, nw = r.identify(F('%s-touch-%02d' % (who, i)), 1, [cur])
        if nw:
            cur = nw
r.identify(F('x-faint'), 1, [cur])
r.save('enrol-verify-learn')

# 2. three fingers, several candidates per request, Lq = 0 and 1
r = new()
r.init()
ts = [enrol(r, k) for k in (0, 1, 3)]
for i in range(10):
    for k, who in ((0, 'f0'), (1, 'f1'), (2, 'f3'), (None, 'f2')):
        order = ts[:] if i % 2 == 0 else ts[::-1]
        st, idx, sc, nw = r.identify(F('%s-touch-%02d' % (who, i)), i % 3 == 0, order)
        if nw:
            ts[ts.index(order[idx])] = nw
r.save('multi-candidate')

# 3. one finger, every genuine touch twice with Lq = 1 (the case is named learning-chain)
r = new()
r.init()
cur = enrol(r, 3)
for rep in range(2):
    for i in range(10):
        st, idx, sc, nw = r.identify(F('f3-touch-%02d' % i), 1, [cur])
        if nw:
            cur = nw
r.save('learning-chain')

# 4. refusals and protocol edges
r = new()
r.quality(F('f0-touch-00'))                 # 2: not initialised
r.raw('PING', 7)
r.init('../in/dark-bad.raw16')              # 3: dark frame refused
r.init()
r.init()                                    # same dark again: 0
r.init('../in/dark-bad.raw16')              # different dark: 1
r.raw('OP 0', 0)
r.raw('OP 9', 9)
fr = r.frame(F('f0-touch-00'))
r.raw('SHORT 2 %s 100' % F('f0-touch-00'), 2, fr[:100])
r.raw('SHORT 2 %s 10241' % F('f0-touch-00'), 2, fr + b'\0')
r.eadd(F('f0-enroll-00'))                   # no session: 1
r.efinish()                                 # no session
r.ebegin()
r.efinish()                                 # nothing added
r.ebegin()
r.eadd(F('x-faint'))                        # 4
r.eadd(F('f0-enroll-00'))
r.eadd(F('f0-enroll-00'))                   # 6: duplicate
r.eadd(F('f0-enroll-00'), 1)                # forced
r.ebegin()                                  # restarts the session
r.eadd(F('f1-enroll-00'))
r.eadd(F('f1-enroll-05'))
t1 = r.efinish()[1]
r.identify(F('f1-touch-01'), 0, [], n=0)    # 1: n = 0
r.call('IDENTIFY %s 0 1 EMPTY' % F('f1-touch-01'), 6,
       r.frame(F('f1-touch-01')) + bytes(4) + struct.pack('<II', 1, 0))  # 5: empty record
tl = r.tpl[t1]
r.call('IDENTIFY %s 0 2 T%d,LONG' % (F('f1-touch-01'), t1), 6,
       r.frame(F('f1-touch-01')) + bytes(4) + struct.pack('<I', 2) + struct.pack('<I', len(tl)) + tl +
       struct.pack('<I', 1))                # 5: record longer than the request
r.identify(F('f1-touch-01'), 0, [t1], n=2)  # 5: fewer records than n
r.identify(F('x-corner'), 0, [t1])          # 4: poor image
r.identify(F('f1-touch-01'), 0, [t1])
r.identify(F('f1-touch-02'), 1, [t1, t1])
r.save('refusals')
