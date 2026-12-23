r"""Procedural Armor Destruction (0.22.0, point 48) - for the desk test of src\HairFit.h: helmets split in two (the rule of helmet_split.py),
the game's head, and hairs with and without physics, all in the space of the head's bone. Only reads the nifs.
  py export.py <out.bin> [helmets]"""
import glob
import math
import os
import random
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import pad_rule as R  # noqa: E402

D = r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes'
M = os.path.expandvars(r'%APPDATA%\Vortex\skyrimse\mods')
HAIRS = [r"KS Hairdo's\Haunting.nif", r"KS Hairdo's\HauntingHL.nif", r'!UBE\AdiSanko\Hair\KSSMP_BabyDoll.nif', r'513_Ava hair V2\KSSMP_Sparklers_HL.nif',
         r'actors\Erin\Hair\Hair04_01.nif', r'actors\character\character assets\hair\male\hair13.nif']
HEAD = 'NPC Head [Head]'
# side gone and seed of the cut, by helmet file name (lower case): the cases kept for good. BascinetNasalF_1.nif, its left half gone:
# 1 021 triangles left, the two stretched hairs of the 0.30.11 to 0.31.3 checks (KSSMP_Sparklers_HL.nif, hair13.nif)
FIXED_CUTS = {'bascinetnasalf_1.nif': (-1, 3)}


def in_head(s):
    """a shape's vertices in the space of the head's bone, or None"""
    if HEAD not in s.bone_names:
        return None
    x = s.get_shape_skin_to_bone(HEAD)
    r, t, k = [list(q) for q in x.rotation], list(x.translation), x.scale
    return [tuple(k * sum(r[i][j] * v[j] for j in range(3)) + t[i] for i in range(3)) for v in s.verts]


def put(f, name, verts, tris):
    b = name.encode('utf-8', 'replace')[:60]
    f.write(struct.pack('<I', len(b)) + b + struct.pack('<II', len(verts), len(tris)))
    for v in verts:
        f.write(struct.pack('<3f', *v))
    for t in tris:
        f.write(struct.pack('<3H', *t))


def main():
    R.load()
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 12
    with open(sys.argv[1], 'wb') as f:
        s = R.pn.NifFile(os.path.join(D, r'actors\character\character assets\malehead.nif')).shapes[0]
        put(f, 'head', in_head(s), s.tris)
        hairs = []
        for h in HAIRS:
            p = os.path.join(D, h)
            if not os.path.exists(p):
                print('not there:', h)
                continue
            for s in R.pn.NifFile(p).shapes:
                v = in_head(s) if s.tris and not R.is_collision(s.name) else None
                if v:
                    smp = any('hdt' in b.lower() or not re.search('head|neck|spine|clavicle|root|pelvis|com', b, re.I) for b in s.bone_names)
                    hairs.append((os.path.basename(h) + (' (smp)' if smp else ''), v, s.tris))
        f.write(struct.pack('<I', len(hairs)))
        for h in hairs:
            put(f, *h)
        random.seed(4)
        paths = [p for p in glob.iglob(M + r'\*\meshes\**\*_1.nif', recursive=True) if re.search(r'helm|bascinet', os.path.basename(p), re.I) and '1st' not in p.lower()]
        paths += [p for p in glob.iglob(D + r'\armor\*\male\helmet.nif')]
        random.shuffle(paths)
        paths.sort(key=lambda p: 'bascinet' not in p.lower() and 'wind' not in p.lower())
        # 0.30.3: the same helmets every time: a mod installed in between changed the draw, and the verdict with it
        fixed = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'work', f'hair_helmets_{count}.txt')
        if os.path.exists(fixed):
            kept = [x for x in open(fixed, encoding='utf-8').read().splitlines() if x]
            there = [x for x in kept if os.path.exists(x)]
            print(len(there), 'of', len(kept), 'helmets of the fixed list are there')
            paths = there + [x for x in paths if x not in set(there)]
        used = []
        got = []
        for p in paths:
            verts, tris = [], []
            try:
                for s in R.pn.NifFile(p).shapes:
                    v = in_head(s) if s.tris and not R.is_collision(s.name) and not R.is_skin(s) else None
                    if v:
                        tris += [tuple(i + len(verts) for i in t) for t in s.tris]
                        verts += v
            except Exception:
                continue
            if not verts or len(verts) > 65000 or abs(sum(v[2] for v in verts) / len(verts)) > 12:
                continue
            name = os.path.basename(p)
            if any(g[0] == name and len(g[1]) == len(verts) for g in got):
                continue
            side, seed = (1 if len(got) % 2 else -1), len(got) + 3
            # 0.32.0: the cut of a helmet followed its rank, so the same helmet was cut otherwise in the 4 and the 24 series
            # (1 021 triangles left in one, 1 046 in the other) and only one of them failed. A helmet named here is cut the same way in both
            side, seed = FIXED_CUTS.get(name.lower(), (side, seed))

            def gone(t):
                m = [sum(verts[i][k] for i in t) / 3 for k in range(3)]
                return m[0] * side > 0.9 * math.sin((m[2] + 120.34) * 0.9 + seed) + 0.5 * math.sin((m[1] - 1.55) * 1.7 + 2 * seed)
            got.append((name, verts, [t for t in tris if not gone(t)], side))
            used.append(p)
            print(len(got), name, p.split('mods\\')[-1][:60], len(verts), 'side gone', side)
            if len(got) == count:
                break
        if not os.path.exists(fixed):
            open(fixed, 'w', encoding='utf-8').write('\n'.join(used))
        f.write(struct.pack('<I', len(got)))
        for n, v, t, side in got:
            f.write(struct.pack('<i', side))
            put(f, n, v, t)
    print(len(hairs), 'hair shapes,', len(got), 'helmets')


main()
