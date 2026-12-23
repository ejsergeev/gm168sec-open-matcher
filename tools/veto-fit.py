#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
# Copyright (C) 2026 gm168-clean contributors
"""veto-fit: choose the weights and the threshold of the veto rule R5 (src/veto.c) from `--features` tables.

    tools/veto-fit.py [--cv] [--extra EXTRA.tsv] [--held FEATURES.tsv]... [--check WF,WP,T] FEATURES.tsv...

The rule: a view is refused when E = agree_ones + WF * pairs_first + WP * pairs is below T. Where the
matcher did not measure ones (zeros = ones = 0), 2 * agree stands for agree_ones.

Each FEATURES.tsv is the output of `gm168-accuracy --features` for one template. The finger of the template
is the file name up to its first dot, so several templates of a finger can be given (left-thumb.e1.tsv,
left-thumb.e2.tsv). The finger and the day of a frame are known from the table where it is genuine (the day
is the name of its session); a frame that is genuine nowhere has the owner "?". The tables are measurements
of fingerprints: keep them local.

The unit is a frame, the evidence of a frame is the largest E of its accepting views (rows of the place
view_flags with weak = 1). A frame accepted in the mode none stays accepted when its evidence reaches T.

The fit. For every pair of weights (WF 0 to 8, WP 0 to 4), T is the level that impostor frames as many as
those accepted in the mode none would exceed --target times on average (default 0.05): the largest
quarter of their evidence is taken as an exponential tail. Among the weights that keep at least 99 % of the
genuine frames that the best pair keeps, the pair with the smallest sum is taken (then the one that keeps
most). Tables given with --held are fitted together with the others for the thresholds; their genuine frames
are not used to choose the weights, and the cross-checks count them apart.
--extra reads accepting views of impostors measured elsewhere (columns pairs_first, pairs, agree, ones);
they are only counted, never fitted.

Output: the weights and T; the highest impostor evidence; per template finger the genuine frames, those
accepted in none and those kept, and the impostor frames accepted in none and passing. With --cv, the fit
is repeated without a part of the data and counted on that part: "closest" is T minus the highest impostor
evidence of the part (negative: an impostor passes).
"""
import argparse
import collections
import csv
import math
import multiprocessing
import os


def ridges(v):
    return v['agree'] + v['ones'] if v['zeros'] or v['ones'] else 2 * v['agree']


def read(paths, held):
    out, owner = [], {}
    for p in paths:
        name = os.path.basename(p)
        rows = {}
        with open(p, newline='') as fh:
            for x in csv.DictReader(fh, delimiter='\t'):
                key = (x['role'], x['frame'])
                r = rows.get(key)
                if r is None:
                    r = rows[key] = {'finger': name.split('.')[0], 'tpl': name, 'role': x['role'], 'frame': x['frame'],
                                     'held': held, 'acc': x['frame_accepted'] == '1', 'views': set()}
                    if x['role'] == 'genuine':
                        owner[x['frame']] = (r['finger'], x['set'])
                if r['acc'] and x['point'] == 'view_flags' and x['weak'] == '1':
                    v = {k: int(x[k]) for k in ('pairs_first', 'pairs', 'agree', 'zeros', 'ones')}
                    r['views'].add((ridges(v), v['pairs_first'], v['pairs']))
        out.extend(rows.values())
    return out, owner


def evidence(r, wf, wp):
    return max((a + wf * f + wp * p for a, f, p in r['views']), default=-1)


def level(x, target):
    """The level that a sample like x exceeds `target` times on average (exponential upper quarter)."""
    x = sorted(x, reverse=True)
    k = max(8, len(x) // 4)
    if len(x) <= k:
        raise SystemExit('too few accepted impostor frames to fit')
    u = x[k]
    return math.ceil(u + sum(y - u for y in x[:k]) / k * math.log(k / target))


def fit(rows, target, weights=None):
    imp = [r for r in rows if r['role'] == 'impostor' and r['acc']]
    gen = [r for r in rows if r['role'] == 'genuine' and r['acc'] and not r['held']]
    gen = gen or [r for r in rows if r['role'] == 'genuine' and r['acc']]
    res = []
    for wf, wp in [weights] if weights else [(a, b) for a in range(9) for b in range(5)]:
        t = level([evidence(r, wf, wp) for r in imp], target)
        res.append((sum(evidence(r, wf, wp) >= t for r in gen), wf, wp, t))
    best = max(res)[0]
    return min((r for r in res if r[0] >= 0.99 * best), key=lambda r: (r[1] + r[2], -r[0]))[1:]


def count(rows, rule):
    wf, wp, t = rule
    c = {'genuine': [0, 0, 0], 'impostor': [0, 0, 0]}
    top = None
    for r in rows:
        e = evidence(r, wf, wp) if r['acc'] else -1
        n = c[r['role']]
        n[0] += 1
        n[1] += r['acc']
        n[2] += r['acc'] and e >= t
        if r['role'] == 'impostor' and r['acc']:
            top = e if top is None or e > top else top
    return c, top


ROWS = []


def fold(a):
    name, out, target = a
    train = [r for r, o in zip(ROWS, out) if not o]
    test = [r for r, o in zip(ROWS, out) if o]
    line = [name]
    for w in (None, (3, 2)):
        rule = fit(train, target, w)
        c, top = count(test, rule)
        line += ['%d,%d,%d' % rule, f"{c['genuine'][2]}/{c['genuine'][1]}", f"{c['impostor'][2]}/{c['impostor'][1]}",
                 '-' if top is None else rule[2] - top]
    return '\t'.join(map(str, line))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--target', type=float, default=0.05)
    ap.add_argument('--cv', action='store_true')
    ap.add_argument('--check', help='count this rule instead of the fitted one: WF,WP,T')
    ap.add_argument('--extra')
    ap.add_argument('--held', action='append', default=[], help='a further table (repeat)')
    ap.add_argument('features', nargs='+')
    a = ap.parse_args()
    global ROWS
    rows, owner = read(a.features, False)
    more, owner2 = read(a.held, True)
    ROWS = rows + more
    owner = {**owner2, **owner}
    for r in ROWS:
        r['owner'], r['day'] = owner.get(r['frame'], ('?', '?'))
    rule = tuple(int(x) for x in a.check.split(',')) if a.check else fit(ROWS, a.target)
    print('# refuse the view if agree_ones + %d * pairs_first + %d * pairs < %d' % rule)
    c, top = count(ROWS, rule)
    print(f"# highest impostor evidence {top}, {rule[2] - top} below the threshold")
    print('tables\tfinger\tgenuine_with_rows\taccepted_none\tkept\timpostor_accepted_none\tpassing')
    for held in (False, True):
        by = collections.OrderedDict()
        for r in ROWS:
            if r['held'] == held:
                by.setdefault(r['finger'], []).append(r)
                by.setdefault('total', []).append(r)
        by.move_to_end('total') if by else None
        for f, rs in by.items():
            c, _ = count(rs, rule)
            print('held' if held else 'main', f, *c['genuine'], *c['impostor'][1:], sep='\t')
    if a.extra:
        with open(a.extra, newline='') as fh:
            e = [int(x['agree']) + int(x['ones']) + rule[0] * int(x['pairs_first']) + rule[1] * int(x['pairs'])
                 for x in csv.DictReader(fh, delimiter='\t')]
        print(f"# extra impostor views: {len(e)}, passing {sum(x >= rule[2] for x in e)}, evidence {sorted(e, reverse=True)}")
    if not a.cv:
        return
    folds = [(f'finger {f} out', [f in (r['finger'], r['owner']) for r in ROWS]) for f in sorted({r['finger'] for r in ROWS})]
    for d in sorted({r['day'] for r in ROWS if r['day'][0] == 'd'}):
        folds.append((f'frames of {d} out', [r['day'] == d for r in ROWS]))
    if a.held:
        folds.append(('held tables out', [r['held'] for r in ROWS]))
        folds.append(('main tables out', [not r['held'] for r in ROWS]))
    print('# cross-check: fitted without the part, counted on it; first with free weights, then with the weights 3,2')
    print('fold' + 2 * '\trule\tgenuine_kept\timpostor_passing\tclosest')
    with multiprocessing.get_context('fork').Pool() as pool:  # fork: the workers share ROWS
        for line in pool.imap(fold, [(n, o, a.target) for n, o in folds]):
            print(line)


if __name__ == '__main__':
    main()
