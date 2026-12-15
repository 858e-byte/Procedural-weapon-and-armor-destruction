r"""Procedural Armor Destruction (plan 2, point 36) - the same 12 outfits struck everywhere (work\lab\partout.py, seed 5), kept
per version in work\regression\<version>, and compared picture by picture with the previous version kept there: the share of
pixels that changed, so that a change nobody asked for shows. Only reads his mods.
Usage (from the plugin folder): py tools\regression.py <version>      e.g. py tools\regression.py 0.17.2
A first run only keeps the pictures. Takes about 10 minutes (Blender)."""
import glob
import os
import shutil
import subprocess
import sys

from PIL import Image, ImageChops

ver = sys.argv[1]
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(root)
out = os.path.join('work', 'regression', ver)
os.makedirs(out, exist_ok=True)
subprocess.run([sys.executable, os.path.join('work', 'lab', 'partout.py'), '5'], check=False, capture_output=True)
for f in glob.glob(os.path.join('work', 'preview', 'PARTOUT_*.png')):
    shutil.copy(f, out)
key = lambda v: [int(x) for x in v.split('.')]
older = sorted((d for d in os.listdir(os.path.dirname(out)) if d != ver and key(d) < key(ver)), key=key)
if not older:
    print(f'{ver}: {len(os.listdir(out))} pictures kept, nothing to compare with yet')
    sys.exit(0)
prev = os.path.join(os.path.dirname(out), older[-1])
print(f'{ver} against {older[-1]}:')
worst = 0.0
for f in sorted(os.listdir(out)):
    a, b = os.path.join(prev, f), os.path.join(out, f)
    if not os.path.exists(a):
        print(f'  {f}: new')
        continue
    d = ImageChops.difference(Image.open(a).convert('RGB'), Image.open(b).convert('RGB')).convert('L').point(lambda x: 255 if x > 24 else 0)
    share = sum(d.histogram()[255:]) / (d.width * d.height)
    worst = max(worst, share)
    print(f'  {f}: {100 * share:.2f} % of the pixels changed')
print('SAME LOOK' if worst < 0.002 else 'THE LOOK CHANGED: look at the pictures')
