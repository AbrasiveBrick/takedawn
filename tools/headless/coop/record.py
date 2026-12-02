#!/usr/bin/env python3
"""record.py <rundir> <framesdir> <stopfile>: a test run's video frames.

Asks for a frame every STEP flips (2: 30 frames a second of game time) with
lines in <rundir>/video.txt (bursts.txt's format, never collected), CHUNK frames each, a new one before the
last runs out (td3_lib.sh's feeder, running once the driver's first burst
started it, puts the flips in dumpat.txt). Each fb_flip_NNNNN.bmp becomes
<framesdir>/NNNNNN.jpg and the BMP goes, unless another burst asked for that
flip (its folder needs it). Ends when <stopfile> exists, after a last pass."""
import glob, os, re, sys, time
from PIL import Image

STEP, CHUNK = 1, 3000   # every flip: a headless copy presents about 15 a second of game time
rd, out, stop = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(out, exist_ok=True)
bursts = os.path.join(rd, 'bursts.txt')
video = os.path.join(rd, 'video.txt')
video_end = 0

def cur_flip():
    try:
        with open(os.path.join(rd, 'events.txt'), 'rb') as f:
            f.seek(0, 2)
            f.seek(max(0, f.tell() - 4096))
            m = re.findall(rb'\[GPU\] flip (\d+)', f.read())
            return int(m[-1]) if m else 0
    except OSError:
        return 0

def feed():
    global video_end
    if not os.path.exists(bursts):         # no feeder yet: the driver's first burst starts it
        return
    c = cur_flip()
    if not c or video_end - c > CHUNK * STEP // 2:
        return
    f0 = max(video_end, c + 30)
    with open(video, 'a') as f:
        f.write('video %d %d %d\n' % (f0, STEP, CHUNK))
    video_end = f0 + STEP * CHUNK

def others():
    keep = []
    try:
        for line in open(bursts):
            p = line.split()
            if len(p) == 4 and p[0] != 'video':
                keep.append((int(p[1]), int(p[2]), int(p[3])))
    except OSError:
        pass
    return keep

def wanted(n, keep):
    return any(f0 <= n and (n - f0) % st == 0 and (n - f0) // st < k for f0, st, k in keep)

def one_pass():
    keep = others()
    now = time.time()
    for f in glob.glob(os.path.join(rd, 'fb_flip_*.bmp')):
        try:
            if now - os.path.getmtime(f) < 2:
                continue
            n = int(os.path.basename(f)[8:-4])
            im = Image.open(f).convert('RGB')
            if im.size[1] > 480:
                im = im.resize((round(im.size[0] * 480 / im.size[1]), 480))
            im.save(os.path.join(out, '%06d.jpg' % n), quality=85)
            if not wanted(n, keep):
                os.remove(f)
        except Exception:
            pass

while not os.path.exists(stop):
    feed()
    one_pass()
    time.sleep(0.5)
time.sleep(3)
one_pass()
