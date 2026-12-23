r"""Procedural Armor Destruction (plan 2, points 1-2) - checks src\Spots.h on the game's naked bodies: the places it gives must be
on the skin or just outside (where an armour is), never inside the body nor far in the air, for every part of the body.
The table and the formula are read from Spots.h itself (never copied by hand). Only reads.
Usage: py spots_check.py [male|female] [--png=<out.png>]   ALL OK when every part has 95 % of its places from 9 units in to 12 out (3 out is aimed at; the engine looks for the blow's
surface from 14 units before the place to 12 after it and keeps the first one, LocalCore.h Land)"""
import math
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402

D = r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets'
HERE = os.path.dirname(os.path.abspath(__file__))


def table():
    src = open(os.path.join(HERE, '..', 'src', 'Spots.h'), encoding='utf-8').read()
    rows = re.findall(r'\{ "([^"]+)", ([\d.]+)f, \{ ([^}]*) \}, \{ ([^}]*) \}, \{ ([^}]*) \}, ([\d.]+)f, ([\d.]+)f, ([\d.]+)f, ([\d.]+)f, (-?[\d.]+)f \}', src)
    pair = lambda s: [None if x.strip() == 'nullptr' else x.strip().strip('"') for x in s.split(',')]
    return [dict(name=n, weight=float(w), a=pair(a), b=pair(b), before=pair(bf), extend=float(e), radius=float(r), wide=float(wd), ahead=float(ah), start=float(st))
            for n, w, a, b, bf, e, r, wd, ah, st in rows]


def place(p, frm, to, toward, ahead, t, spread):
    """same as Spots.h Place"""
    axis = to - frm
    ln = np.linalg.norm(axis)
    u = axis / ln if ln > 1e-6 else np.array([0, 0, 1.0])

    def square(v):
        s = v - u * v.dot(u)
        l = np.linalg.norm(s)
        return s / l if l > 1e-3 else np.zeros(3)
    out = square(toward)
    if np.linalg.norm(out) < 0.5:
        out = square(np.array([-u[1], u[0], 0.0])) if abs(u[2]) < 0.9 else np.array([1.0, 0, 0])
    side = np.cross(u, out)
    turn = spread * 1.05
    radial = out * math.cos(turn) + side * math.sin(turn)
    fwd = square(ahead)
    c = radial.dot(fwd) if np.linalg.norm(fwd) > 0.5 else 1.0
    r = math.sqrt(c * c * p['radius'] ** 2 + (1 - c * c) * p['wide'] ** 2)
    return frm + axis * (p['start'] + (0.92 - p['start']) * t) + fwd * p['ahead'] + radial * (r + 3.0)


def main():
    sex = 'female' if 'female' in sys.argv else 'male'
    R.load()
    parts = table()
    assert len(parts) == 8, f'Spots.h table not read ({len(parts)} rows)'
    skel = R.pn.NifFile(os.path.join(D, 'skeleton_female.nif' if sex == 'female' and os.path.exists(os.path.join(D, 'skeleton_female.nif')) else 'skeleton.nif')).nodes
    body = max(R.pn.NifFile(os.path.join(D, f'{sex}body_1.nif')).shapes, key=lambda s: len(s.verts))

    def pos(n):
        """the bone where the body was built around it (its skin's bind), as in the game; else the skeleton's"""
        if n in body.bone_names:
            t = body.get_shape_skin_to_bone(n)
            if t is not None:
                r, s = t.rotation, t.scale or 1.0
                return np.array([-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / s for i in range(3)])
        return np.array(skel[n].global_transform.translation, float)
    verts, nrms = [], []
    for nif in (f'{sex}body_1.nif', f'{sex}hands_1.nif', f'{sex}feet_1.nif', f'{sex}head.nif'):
        for s in R.pn.NifFile(os.path.join(D, nif)).shapes:
            v = np.array(s.verts, float) + np.array(s.transform.translation, float)  # the head is kept around its own bone
            n = np.zeros_like(v)
            for a, b, c in s.tris:
                f = np.cross(v[b] - v[a], v[c] - v[a])
                n[a] += f
                n[b] += f
                n[c] += f
            n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
            verts.append(v)
            nrms.append(n)
    V, N = np.vstack(verts), np.vstack(nrms)
    from scipy.spatial import cKDTree
    tree = cKDTree(V)
    rng = np.random.default_rng(7)
    ok = True
    report, dots = [], []
    for p in parts:
        ds = []
        for side in (0, 1):
            a = pos(p['a'][side])
            if p['b'][side]:
                b = pos(p['b'][side])
            else:
                before = pos(p['before'][side])
                b = a + (a - before) * p['extend']
            for _ in range(300):
                ang = rng.uniform(0, 2 * math.pi)
                toward = np.array([math.cos(ang), math.sin(ang), rng.uniform(-0.2, 0.2)])
                toward /= np.linalg.norm(toward)
                q = place(p, a, b, toward, np.array([0, 1.0, 0]), rng.uniform(0, 1), rng.uniform(-1, 1))
                d, i = tree.query(q)
                ds.append(d * (1 if (q - V[i]).dot(N[i]) >= 0 else -1))  # signed: inside the body < 0
                dots.append((q, p['name']))
        ds = np.array(ds)
        good = np.mean((ds >= -9.0) & (ds <= 12.0))  # the blow starts 14 u back along its way (LocalCore.h Land): a place a little in the skin still meets the armour first
        ok &= good >= 0.95
        report.append(f'{p["name"]:10s} {p["weight"]:4.0f} %  out of the skin: median {np.median(ds):5.2f} u, 5 % {np.percentile(ds, 5):5.2f}, 95 % {np.percentile(ds, 95):5.2f}; '
                      f'-9 to 12 u: {100 * good:5.1f} %')
    print(f'{sex}: places on the naked body (signed distance to the skin, 600 per part)')
    print('\n'.join(report))
    print('ALL OK' if ok else 'NOT OK')
    png = next((x[6:] for x in sys.argv if x.startswith('--png=')), None)
    if png:
        from PIL import Image, ImageDraw
        cols = {'trunk': (70, 120, 220), 'thigh': (240, 140, 40), 'calf': (60, 170, 70), 'upper arm': (220, 50, 50), 'head': (150, 90, 200),
                'foot': (140, 90, 50), 'forearm': (230, 110, 190), 'hand': (170, 170, 40)}
        W, H, S = 1000, 800, 5.0
        im = Image.new('RGB', (W, H), (40, 40, 44))
        d = ImageDraw.Draw(im)
        for k, (i, j) in enumerate(((0, 2), (1, 2))):  # front, side
            ox = 250 + 500 * k
            for q in V[::3]:
                d.point((ox + q[i] * S, H - 40 - q[j] * S), fill=(120, 120, 125))
            for q, n in dots:
                x, y = ox + q[i] * S, H - 40 - q[j] * S
                d.ellipse((x - 1.5, y - 1.5, x + 1.5, y + 1.5), fill=cols[n])
            d.text((ox - 60, 10), ('face' if k == 0 else 'profil') + ' - ' + sex, fill='white')
        im.save(png)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
