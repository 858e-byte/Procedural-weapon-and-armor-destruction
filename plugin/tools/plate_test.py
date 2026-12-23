r"""Procedural Armor Destruction - desk test of the pauldron rule (same rule as src\Cut.cpp SelectPlates), on a nif.
Usage: py plate_test.py <nif> [<nif> ...]     (files are only read)
For each skinned shape: the pieces that touch, which are taken as left / right pauldron plates, and a summary."""
import os
import sys

ADD = r'C:\skyrim-dev\other-project\studio\_profile\scripts\addons\io_scene_nifly'
sys.path.insert(0, ADD)
from pyn import pynifly as pn  # noqa: E402

WEIGHT_SHARE, OTHER_MAX, BELOW_JOINT, MAX_SHARE = 0.35, 0.10, 10.0, 0.35
DEDICATED = ('pauldron', 'shoulder', 'spaulder')
SKIN = ('cbbe', '3ba', 'body', 'ube', 'himbo', 'sos', 'bhunp')
CHAIN = ('Clavicle', 'UpperArm', 'Upperarm', 'Pauldron', 'Shoulder')


def zone_of(name):
    left = ' L ' in name or '[L' in name
    right = ' R ' in name or '[R' in name
    if left == right or not any(w in name for w in CHAIN):
        return -1
    return 0 if left else 1


def side_joint(shape, side):
    L = 'L' if side == 0 else 'R'
    for b in (f'NPC {L} UpperArm [{L}Uar]', f'NPC {L} UpperarmTwist1 [{L}Ut1]', f'NPC {L} UpperarmTwist2 [{L}Ut2]', f'NPC {L} Clavicle [{L}Clv]'):
        j = joint(shape, b)
        if j is not None:
            return j, b
    return None, None


def joint(shape, bone):
    t = shape.get_shape_skin_to_bone(bone)
    if t is None:
        return None
    r, s = t.rotation, t.scale or 1.0
    # inverse: -R^T t / s
    return [-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / s for i in range(3)]


def find(p, x):
    while p[x] != x:
        p[x] = p[p[x]]
        x = p[x]
    return x


def test_shape(shape):
    verts, tris = shape.verts, shape.tris
    nv = len(verts)
    zw = [[0.0] * nv, [0.0] * nv]
    for bone, lst in shape.bone_weights.items():
        z = zone_of(bone)
        if z >= 0:
            for v, w in lst:
                zw[z][v] += w
    p = list(range(nv))
    for a, b, c in tris:
        p[find(p, a)] = find(p, b)
        p[find(p, b)] = find(p, c)
    seen = {}
    for v in range(nv):
        key = tuple(round(x * 50) for x in verts[v])
        if key in seen:
            p[find(p, v)] = find(p, seen[key])
        else:
            seen[key] = v
    print(f'  shape {shape.name!r}: {nv} vertices, {len(tris)} triangles')
    if any(k in shape.name.lower() for k in SKIN):
        print('    skin (body): never cut')
        return
    dedicated = any(k in shape.name.lower() for k in DEDICATED)
    for side in (0, 1):
        j, jb = side_joint(shape, side)
        if j is None:
            print(f'    {"left " if side == 0 else "right"}: no shoulder bone')
            continue
        pieces = {}
        for v in range(nv):
            r = find(p, v)
            d = pieces.setdefault(r, [0.0, [0.0, 0.0, 0.0], 0, 0, 0.0])
            d[0] += zw[side][v]
            d[4] += zw[1 - side][v]
            d[1] = [d[1][i] + verts[v][i] for i in range(3)]
            d[2] += 1
        for a, b, c in tris:
            pieces[find(p, a)][3] += 1
        taken, n = 0, 0
        for r, (w, sm, cnt, nt, wo) in pieces.items():
            if nt == 0:
                continue
            share, other, cz = w / cnt, wo / cnt, sm[2] / cnt
            plate = share >= WEIGHT_SHARE and other <= OTHER_MAX and cz >= j[2] - BELOW_JOINT and (dedicated or nt <= len(tris) * MAX_SHARE)
            if share >= 0.3:
                print(f'    {"left " if side == 0 else "right"} piece: {nt:5d} tris, shoulder share {share:.2f}, centre z {cz:6.1f} '
                      f'(joint {j[2]:6.1f}) -> {"PLATE" if plate else "-"}')
            if plate:
                taken += nt
                n += 1
        if taken:
            print(f'    => {"left " if side == 0 else "right"}: {n} piece(s), {taken} triangles taken off')
        else:
            print(f'    => {"left " if side == 0 else "right"}: no plate (joint from {jb})')


def main():
    pn.NifFile.Load(os.path.join(ADD, 'NiflyDLL.dll'))
    for path in sys.argv[1:]:
        print(path)
        f = pn.NifFile(path)
        for s in f.shapes:
            if s.bone_names:
                test_shape(s)


if __name__ == '__main__':
    main()
