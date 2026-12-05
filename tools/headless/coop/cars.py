#!/usr/bin/env python3
"""cars.py <run folder>: from each copy's cars step lines (TAKEDAWN_NET_TRACE),
how far each car moved, and the link-loss lines; the last [SR7] 2 s line."""
import sys, re, math
S = sys.argv[1]
for r in ('runH', 'runG'):
    try:
        L = open(f'{S}/{r}/log.txt', errors='replace').read().split('\n')
    except OSError:
        print(r, 'no log')
        continue
    pos = {}
    for l in L:
        if 'cars step' not in l:
            continue
        for m in re.finditer(r'\| ([0-9a-f]{8}) \d+ (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)', l):
            pos.setdefault(m.group(1), []).append(tuple(map(float, m.group(2, 3, 4))))
    out = []
    for car, p in pos.items():
        steps = [math.dist(p[i], p[i + 1]) for i in range(len(p) - 1)]
        out.append(f'{car}: {len(p)} samples, moved in {sum(1 for s in steps if s > 1.0)}, path {sum(steps):.0f}')
    lost = sum(1 for l in L if 'link was lost' in l or 'not linked after' in l)
    sr7 = [l for l in L if '[SR7] 2s' in l]
    print(r, ' | '.join(out), f'| link lost/not linked lines {lost} | SR7 2s lines {len(sr7)}')
    if sr7:
        print('   last:', sr7[-1][:400])
