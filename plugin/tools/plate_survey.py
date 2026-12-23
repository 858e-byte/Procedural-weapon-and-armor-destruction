r"""Procedural Armor Destruction - survey of the pauldron rule over every armour mesh of a mods folder (files only read).
Same rule as src\Cut.cpp SelectPlates (and plate_test.py). Only cuirasses are judged: a skinned shape that is not a
body, weighted on the spine and on both upper arms.
Usage: py plate_survey.py <mods folder> <output folder>
Writes <output>\survey.jsonl (one line per nif, resumable: nifs already in it are skipped) and <output>\RAPPORT.md."""
import json
import os
import sys
import time

ADD = r'C:\skyrim-dev\other-project\studio\_profile\scripts\addons\io_scene_nifly'
sys.path.insert(0, ADD)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pyn import pynifly as pn  # noqa: E402

WEIGHT_SHARE, OTHER_MAX, BELOW_JOINT, MAX_SHARE = 0.35, 0.10, 10.0, 0.35
DEDICATED = ('pauldron', 'shoulder', 'spaulder')
SKIN = ('cbbe', '3ba', 'body', 'ube', 'himbo', 'bhunp')  # as Cut.cpp IsSkin (name part)
CHAIN = ('Clavicle', 'UpperArm', 'Upperarm', 'Pauldron', 'Shoulder')
SKIP_NAMES = ('helmet', 'hood', 'hat', 'boot', 'shoe', 'gauntlet', 'glove', 'bracer', 'shield', 'hair', 'circlet', 'mask',
              'ring', 'amulet', 'necklace', 'gnd', 'ground', '_go.', 'quiver', 'sheath', 'scabbard', 'skeleton', 'skirt')


def zone_of(name):
    left = ' L ' in name or '[L' in name
    right = ' R ' in name or '[R' in name
    if left == right or not any(w in name for w in CHAIN):
        return -1
    return 0 if left else 1


def joint(shape, bone):
    t = shape.get_shape_skin_to_bone(bone)
    if t is None:
        return None
    r, s = t.rotation, t.scale or 1.0
    return [-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / s for i in range(3)]


def side_joint(shape, side):
    L = 'L' if side == 0 else 'R'
    for b in (f'NPC {L} UpperArm [{L}Uar]', f'NPC {L} UpperarmTwist1 [{L}Ut1]', f'NPC {L} UpperarmTwist2 [{L}Ut2]', f'NPC {L} Clavicle [{L}Clv]'):
        if b in shape.bone_names:
            j = joint(shape, b)
            if j is not None:
                return j
    return None


def find(p, x):
    while p[x] != x:
        p[x] = p[p[x]]
        x = p[x]
    return x


def plates(shape):
    """triangles taken off on the left / right, as Cut.cpp would"""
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
    dedicated = any(k in shape.name.lower() for k in DEDICATED)
    out = [0, 0]
    for side in (0, 1):
        j = side_joint(shape, side)
        if j is None:
            continue
        pieces = {}
        for v in range(nv):
            d = pieces.setdefault(find(p, v), [0.0, 0.0, 0, 0, 0.0])
            d[0] += zw[side][v]
            d[4] += zw[1 - side][v]
            d[1] += verts[v][2]
            d[2] += 1
        for a, b, c in tris:
            pieces[find(p, a)][3] += 1
        for w, sz, cnt, nt, wo in pieces.values():
            if nt and w / cnt >= WEIGHT_SHARE and wo / cnt <= OTHER_MAX and sz / cnt >= j[2] - BELOW_JOINT and \
                    (dedicated or nt <= len(tris) * MAX_SHARE):
                out[side] += nt
    return out


def is_cuirass_shape(s):
    names = s.bone_names or []
    if not names or any(k in s.name.lower() for k in SKIN):
        return False
    has = lambda w: any(w in n for n in names)  # noqa: E731
    return has('Spine') and has('NPC L UpperArm') and has('NPC R UpperArm')


def survey_nif(path):
    """v0.6: every zone (pad_rule), after the check for something under each part"""
    import pad_rule
    f = pn.NifFile(path)
    res = {'cuirass': False, 'left': 0, 'right': 0, 'shapes': 0, 'zones': [0] * 8, 'kept': [0] * 8}
    shapes = [s for s in f.shapes if s.bone_names]
    raw = {}
    for s in shapes:
        if not is_cuirass_shape(s):
            continue
        res['cuirass'] = True
        res['shapes'] += 1
        raw[s.name] = pad_rule.parts(s, pad_rule.piece_kind_of_path(path))
    if raw:
        kept, cov = pad_rule.covered(raw, shapes)
        for n, zones in kept.items():
            for z, sel in zones.items():
                res['zones'][z] += len(sel)
        for (n, z), c in cov.items():
            if c < pad_rule.COVER_MIN:
                res['kept'][z] += 1
        res['left'], res['right'] = res['zones'][0], res['zones'][1]
    return res


def main():
    mods, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    jl = os.path.join(outdir, 'survey.jsonl')
    done = set()
    if os.path.exists(jl):
        with open(jl, encoding='utf-8') as fh:
            for line in fh:
                try:
                    done.add(json.loads(line)['path'])
                except Exception:
                    pass
    pn.NifFile.Load(os.path.join(ADD, 'NiflyDLL.dll'))
    todo = []
    for mod in sorted(os.listdir(mods)):
        mroot = os.path.join(mods, mod)
        if not os.path.isdir(mroot):
            continue
        for dp, dn, fn in os.walk(mroot):
            low = dp.lower()
            if 'meshes' not in low or not any(k in low for k in ('armor', 'armour', 'clothes')) or '1stperson' in low:
                continue
            for n in fn:
                nl = n.lower()
                if not nl.endswith('.nif') or nl.endswith('_0.nif') or '1stperson' in nl or any(k in nl for k in SKIP_NAMES):
                    continue
                todo.append((mod, os.path.join(dp, n)))
    todo = [t for t in todo if t[1] not in done]
    print(f'{len(todo)} nif(s) to read ({len(done)} already done)', flush=True)
    t0 = time.time()
    with open(jl, 'a', encoding='utf-8') as fh:
        for i, (mod, path) in enumerate(todo, 1):
            rec = {'mod': mod, 'path': path}
            try:
                rec.update(survey_nif(path))
            except Exception as e:  # noqa: BLE001
                rec['error'] = str(e)[:200]
            fh.write(json.dumps(rec, ensure_ascii=False) + '\n')
            if i % 200 == 0:
                fh.flush()
                print(f'{i}/{len(todo)}  {time.time() - t0:.0f} s', flush=True)
    report(jl, os.path.join(outdir, 'RAPPORT.md'))


def report(jl, out):
    recs = []
    with open(jl, encoding='utf-8') as fh:
        for line in fh:
            try:
                recs.append(json.loads(line))
            except Exception:
                pass
    cu = [r for r in recs if r.get('cuirass')]
    both = [r for r in cu if r['left'] and r['right']]
    one = [r for r in cu if bool(r['left']) != bool(r['right'])]
    none = [r for r in cu if not r['left'] and not r['right']]
    err = [r for r in recs if 'error' in r]
    lines = ['# Épaulières : relevé hors du jeu sur ses mods', '',
             f'Meshes lus : {len(recs)} ; cuirasses (épine + deux bras, pas un corps) : {len(cu)} ; illisibles : {len(err)}.', '',
             f'- **Les deux épaulières cassent seules** : {len(both)} ({100 * len(both) / max(1, len(cu)):.0f} %)',
             f'- **Une seule** : {len(one)}',
             f'- **Aucune** (pas d\'épaulière, ou soudée au reste) : {len(none)} ({100 * len(none) / max(1, len(cu)):.0f} %)', '',
             'Une cuirasse « aucune » s\'use et se détruit quand même ; seule la casse de l\'épaulière seule ne se fait pas.', '',
             '## Par mod (cuirasses : deux / une / aucune)', '', '| Mod | Deux | Une | Aucune |', '|---|---|---|---|']
    by = {}
    for r in cu:
        d = by.setdefault(r['mod'], [0, 0, 0])
        d[0 if r['left'] and r['right'] else 1 if (r['left'] or r['right']) else 2] += 1
    for mod in sorted(by, key=lambda m: -sum(by[m])):
        d = by[mod]
        lines.append(f'| {mod} | {d[0]} | {d[1]} | {d[2]} |')
    with open(out, 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(lines) + '\n')
    print('\n'.join(lines[:10]))


if __name__ == '__main__':
    if len(sys.argv) == 2 and sys.argv[1].endswith('.jsonl'):
        report(sys.argv[1], os.path.join(os.path.dirname(sys.argv[1]), 'RAPPORT.md'))
    else:
        main()
