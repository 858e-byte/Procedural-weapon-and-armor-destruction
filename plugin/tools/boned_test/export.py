r"""Procedural Armor Destruction - the weapons hung on bones (claws, flails, whips) for boned_test.exe: their parts, and for each bone how many of the
weapon's bones are above it. Files only read.  py export.py <out.padm> <out.txt> <dagger|mace|...>=<file.nif> [...]
SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import sys

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'damage_lab'), os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')]
import mesh_export as E  # noqa: E402

KIND = {'sword': 0, 'dagger': 0, 'axe': 1, 'mace': 2, 'hammer': 2}


def origin(s, bone):
    t = s.get_shape_skin_to_bone(bone)
    r, k = t.rotation, t.scale or 1.0
    return [-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / k for i in range(3)]


def main():
    E.R.load()
    blobs, text, n = [], [], 0
    for arg in sys.argv[3:]:
        kind, path = arg.split('=', 1)
        E.export(sys.argv[1] + '.t', [(kind, path)])
        nif = E.R.pn.NifFile(path)
        shapes = [s for s in nif.shapes if s.bone_names and not E.R.is_collision(s.name) and len(s.tris) >= 8 and (s.textures or {}).get('Diffuse')]
        if not shapes:
            continue
        mine = set(b for s in shapes for b in s.bone_names)
        rank = {}
        for b in mine:
            p, k = nif.nodes[b].parent, 0
            while p is not None and hasattr(p, 'name'):
                k += p.name in mine
                p = getattr(p, 'parent', None)
            rank[b] = k
        most = max(rank.values())
        low = [b.lower() for b in mine]
        what = 2 if any(b.startswith('whip') for b in low) else 1 if any(b.startswith('flail') for b in low) else 0
        above = [(s, b) for s in shapes for b in s.bone_names if rank[b] == max(0, most - 1)]
        neck = origin(*above[0]) if above else [0, 0, 0]
        root = next((s, b) for s in shapes for b in s.bone_names if rank[b] == min(rank.values()))
        grip = origin(*root)
        blobs.append(open(sys.argv[1] + '.t', 'rb').read()[4:])
        text.append(f"{what} {KIND.get(kind, 0)} {most} {' '.join(f'{x:.4f}' for x in neck + grip)} {len(shapes)} {os.path.basename(path)}")
        for s in shapes:
            text.append(f"{0 if 'blood' in s.textures['Diffuse'].lower() else 1} " + ' '.join(str(rank[b]) for b in s.bone_names))
        n += 1
    with open(sys.argv[1], 'wb') as f:
        f.write(b'PADM' + b''.join(blobs))
    with open(sys.argv[2], 'w', encoding='utf-8') as f:
        f.write('\n'.join(text) + '\n')
    os.remove(sys.argv[1] + '.t')
    print(n, 'weapons')


main()
