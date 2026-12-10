r"""Procedural Armor Destruction - compares src\Dds.h (dds_test.exe) with Pillow, pixel by pixel, on real textures.
Usage: py check.py <dds_test.exe> <work dir> <how many> <folder> [<folder> ...]"""
import collections
import glob
import os
import random
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

exe, work, n = os.path.abspath(sys.argv[1]), sys.argv[2], int(sys.argv[3])
files = sorted(f for d in sys.argv[4:] for f in glob.glob(d + '/**/*.dds', recursive=True) if os.path.getsize(f) < 25_000_000)
random.seed(5)
files = random.sample(files, min(n, len(files)))
open(work + '/list.txt', 'w', encoding='utf-8', newline='\n').write('\n'.join(files) + '\n')
print(subprocess.run([exe, work + '/list.txt', work + '/out.bin', '100000'], capture_output=True, text=True).stdout.strip())
b = open(work + '/out.bin', 'rb')
c, bad = collections.Counter(), []
for f in files:
    w, h = struct.unpack('<2i', b.read(8))
    mine = np.frombuffer(b.read(w * h * 4), np.uint8).reshape(h, w, 4).astype(int) if w else None
    raw = open(f, 'rb').read(148)
    kind = raw[84:88].decode('latin1').strip('\0') or f'raw{struct.unpack_from("<I", raw, 88)[0]}'
    kind = 'dxgi%d' % struct.unpack_from('<I', raw, 128)[0] if kind == 'DX10' else kind
    if mine is None:
        c[kind, 'not read'] += 1
        continue
    try:
        im = Image.open(f)
        mode = im.mode
        ref = np.asarray(im.convert('RGBA')).astype(int)
    except Exception:
        c[kind, 'Pillow cannot'] += 1
        continue
    ch = [0] if mode == 'L' or kind in ('BC4U', 'ATI1', 'dxgi80') else [0, 1] if kind in ('BC5U', 'ATI2', 'dxgi83') else [0, 1, 2, 3] if mode == 'RGBA' else [0, 1, 2]
    gap = int(np.abs(mine[..., ch] - ref[..., ch]).max()) if mine.shape == ref.shape else 999
    c[kind, 'same' if gap <= 2 else 'DIFFERENT'] += 1
    if gap > 2:
        bad.append((gap, kind, mode, f))
print(dict(c))
for x in bad[:8]:
    print(x)
print('ALL OK' if not bad else 'FAILED')
