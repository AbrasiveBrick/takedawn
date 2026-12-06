#!/usr/bin/env python3
"""sync_report.py <run folder>: how far each racer is on the guest from where
the host has it, at the same wall-clock time (cars step lines,
TAKEDAWN_NET_TRACE: the racer list in racer-index order, a wall ms each).
The host's own position of racer i is interpolated to each guest sample's
time. Racer 0 (the host's car, shown on the guest as the title's remote car)
is the baseline the plan measures the AI proxies (2..5) against."""
import sys, re, statistics

def samples(path):
    out = []
    for l in open(path, errors='replace'):
        m = re.search(r'cars step \d+ ms (\d+):(.*)', l)
        if not m:
            continue
        cars = [tuple(map(float, c.groups())) for c in re.finditer(r'\| [0-9a-f]{8} \d+ (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)', m.group(2))]
        out.append((int(m.group(1)), cars))
    return out

def at(host, t, i):
    for (t0, c0), (t1, c1) in zip(host, host[1:]):
        if t0 <= t <= t1 and len(c0) > i and len(c1) > i:
            if c0[i][1] < -1000.0 or c1[i][1] < -1000.0:
                return (0.0, -100000.0, 0.0)    # parked at either end: not on the road
            f = (t - t0) / (t1 - t0) if t1 > t0 else 0.0
            return tuple(a + (b - a) * f for a, b in zip(c0[i], c1[i]))
    return None

S = sys.argv[1]
host, guest = samples(f'{S}/runH/log.txt'), samples(f'{S}/runG/log.txt')
n = max((len(c) for _, c in host), default=0)
for i in range(n):
    if i == 1:
        continue                        # the guest's own car
    err = []
    parked = 0
    for t, cars in guest:
        if len(cars) <= i:
            continue
        h = at(host, t, i)
        if h and (h[1] < -1000.0 or cars[i][1] < -1000.0):
            parked += 1                 # parked on either copy (a respawn, Road Rage's start): not on the road
            continue
        if h:
            err.append(sum((a - b) ** 2 for a, b in zip(h, cars[i])) ** 0.5)
    if not err:
        print(f'racer {i}: no samples')
        continue
    err.sort()
    kind = 'the host (remote human, baseline)' if i == 0 else 'rival (proxy on the guest)'
    print(f'racer {i} {kind}: {len(err)} samples, error median {statistics.median(err):.1f}, '
          f'p95 {err[int(len(err) * 0.95)]:.1f}, max {err[-1]:.1f} units' + (f' ({parked} parked samples left out)' if parked else ''))
