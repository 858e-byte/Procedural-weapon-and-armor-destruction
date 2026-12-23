r"""Procedural Armor Destruction - step 4: a whole fight simulated on each piece, with the rule of pad_rule.py (same as the
plugin): 15 tears growing from 3.5 to 7 units (piece damage 40 -> 100) and 4 chips (at 25, 50, 75, 100), at random points
of the piece's surface. Files only read.
(Hair is left out: it is to be excluded from breaking, step 16.)
Usage: py tears_chips_survey.py <out_dir> <sample size> <list.jsonl> [<list.jsonl> ...]"""
import json
import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402

FACE = ('face', 'eye', 'mouth', 'teeth', 'brow', 'lash', 'head', 'tongue', 'hair')


def kind(path):
    p = path.lower()
    if any(k in p for k in ('clothes', 'robe', 'dress', 'outfit', 'cloth', 'shirt', 'pants')):
        return 'vêtement'
    return 'armure'


def main():
    out_dir, n = sys.argv[1], int(sys.argv[2])
    paths = []
    for lst in sys.argv[3:]:
        paths += [json.loads(line)['path'] for line in open(lst, encoding='utf-8')]
    hair = ('hair', 'wig', 'hairdo', 'facepart', 'brow', 'beard')
    paths = [p for p in paths if not any(k in p.lower() for k in hair)]  # hair: excluded from breaking (step 16)
    random.seed(9122026)
    paths = random.sample(paths, min(n, len(paths)))
    R.load()
    os.makedirs(out_dir, exist_ok=True)
    t0 = time.time()
    with open(os.path.join(out_dir, 'tears_chips.jsonl'), 'w', encoding='utf-8') as fo:
        for i, path in enumerate(paths, 1):
            rec = {'path': path, 'kind': kind(path)}
            try:
                f = R.pn.NifFile(os.path.normpath(path))
                shapes = [s for s in f.shapes if s.bone_names]
                arm = [s for s in shapes if not R.is_skin(s) and s.tris]
                total = sum(len(s.tris) for s in arm)
                if not arm or total == 0:
                    rec['skip'] = 'no armour shape'
                else:
                    rnd = random.Random(path)
                    pts = []
                    for _ in range(15):
                        s = rnd.choice(arm)
                        pts.append(s.verts[rnd.randrange(len(s.verts))])
                    # tears: the 15 of the fight at once, at their mean size (5.25 units; 3.5 at 40 -> 7 at 100)
                    radius = 5.25
                    torn = R.tears(shapes, pts, radius)
                    refused = 0
                    for c in pts:  # a tear with nothing kept near it was refused (nothing under it)
                        near = False
                        for s in arm:
                            for t in torn.get(s.name, ()):
                                v = s.verts[s.tris[t][0]]
                                if (v[0] - c[0]) ** 2 + (v[1] - c[1]) ** 2 + (v[2] - c[2]) ** 2 <= (radius * 1.5) ** 2:
                                    near = True
                                    break
                            if near:
                                break
                        refused += 0 if near else 1
                    gone = sum(len(v) for v in torn.values())
                    emptied = [s.name for s in arm if s.name in torn and len(torn[s.name]) > 0.8 * len(s.tris)]
                    rec.update(tris=total, torn=gone, torn_share=round(gone / total, 4), tears_refused=refused, emptied=emptied)
                    # chips: 4 points, each the separate piece nearest it
                    cpts = pts[:4]
                    ch = R.chips(shapes, cpts)
                    cs = {name: len(t) for name, t in ch.items()}
                    by = {s.name: len(s.tris) for s in arm}
                    rec['chips'] = {name: round(c / by[name], 4) for name, c in cs.items() if by.get(name)}
                    rec['chip_face'] = [name for name in cs if any(k in name.lower() for k in FACE)]
            except Exception as e:  # noqa: BLE001
                rec['error'] = str(e)[:200]
            fo.write(json.dumps(rec, ensure_ascii=False) + '\n')
            if i % 100 == 0:
                fo.flush()
                print(f'{i}/{len(paths)}  {time.time() - t0:.0f} s', flush=True)
    print('done', len(paths), f'{time.time() - t0:.0f} s')


if __name__ == '__main__':
    main()
