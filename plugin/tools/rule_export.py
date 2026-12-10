r"""Procedural Armor Destruction - study "C++ vs Python": exports meshes for tools\rule_check (the C++ rule, Rule.h)
and writes the Python rule's results (pad_rule.py) for the same meshes, to compare. Files are only read.

Usage: py rule_export.py <survey.jsonl> <out_dir> [limit]
  out_dir\meshes.bin   the meshes: positions, triangles, bones (name, shoulder joint), weights
  out_dir\python.tsv   path, shape index, shape, zone, triangles, index sum, coverage, kept (one line per part found)
  out_dir\errors.tsv   files pynifly could not read

The game only looks at skinned 3D parts; so do both sides here (a shape without bones is left out)."""
import json
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402


def joint_of(shape, bone):
    t = shape.get_shape_skin_to_bone(bone)
    if t is None:
        return (math.nan, math.nan, math.nan)
    r, s = t.rotation, t.scale or 1.0
    return tuple(-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / s for i in range(3))


def s_bytes(text):
    b = text.encode('utf-8', 'replace')
    return struct.pack('<I', len(b)) + b


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--body=')]
    survey, out = args[0], args[1]
    limit = int(args[2]) if len(args) > 2 else 0
    R.load()
    body = next((max(R.pn.NifFile(a[7:]).shapes, key=lambda s: len(s.verts)) for a in sys.argv if a.startswith('--body=')), None)
    os.makedirs(out, exist_ok=True)
    if body:  # 0.9.4: the naked body for Piece.body / Rule::BodyUnder
        with open(os.path.join(out, 'body.bin'), 'wb') as fo:
            fo.write(struct.pack('<I', len(body.verts)) + struct.pack(f'<{3 * len(body.verts)}f', *[c for v in body.verts for c in v]))
            fo.write(struct.pack('<I', len(body.tris)) + struct.pack(f'<{3 * len(body.tris)}H', *[i for t in body.tris for i in t]))
    os.makedirs(out, exist_ok=True)
    R.load()
    paths = [json.loads(line)['path'] for line in open(survey, encoding='utf-8-sig') if line.strip()]
    if limit:
        paths = paths[:limit]
    started = time.time()
    with open(os.path.join(out, 'meshes.bin'), 'wb') as fb, open(os.path.join(out, 'python.tsv'), 'w', encoding='utf-8') as ft, \
            open(os.path.join(out, 'errors.tsv'), 'w', encoding='utf-8') as fe:
        fb.write(b'PADX')
        done = 0
        for path in paths:
            path = os.path.normpath(path)
            try:
                f = R.pn.NifFile(path)
                shapes = [s for s in f.shapes if s.bone_names and not R.is_collision(s.name)]
                kind = R.piece_kind_of_path(path)
                rec = [s_bytes(path), struct.pack('<BI', {'': 0, 'hands': 1, 'feet': 2}[kind], len(shapes))]
                for s in shapes:
                    verts, tris = s.verts, s.tris
                    rec.append(s_bytes(s.name))
                    rec.append(struct.pack('<BI', 1 if R.is_skin(s) else 0, len(verts)))
                    rec.append(struct.pack(f'<{3 * len(verts)}f', *[c for v in verts for c in v]))
                    rec.append(struct.pack('<I', len(tris)))
                    rec.append(struct.pack(f'<{3 * len(tris)}H', *[i for t in tris for i in t]))
                    bw = s.bone_weights
                    rec.append(struct.pack('<I', len(bw)))
                    for bone, lst in bw.items():
                        rec.append(s_bytes(bone))
                        rec.append(struct.pack('<3f', *joint_of(s, bone)))
                        rec.append(struct.pack('<I', len(lst)))
                        rec.append(b''.join(struct.pack('<If', v, w) for v, w in lst))
                # the Python rule, zone by zone (0.9.2: pad_rule.Piece)
                piece = R.Piece(shapes, kind)
                for z in range(8):
                    light = sum(len(s.tris) for s in shapes) <= 12000  # with the body: light pieces only (Python's rays are slow)
                    sel, show, what = piece.decide(z, body if body and not kind and light else None)
                    if show:
                        ft.write(f'{path}\t999\tbody\t{z}\t{len(show)}\t{sum(show)}\t0\t1\n')
                    for i, s in enumerate(shapes):
                        if sel[i]:
                            ft.write(f'{path}\t{i}\t{s.name}\t{z}\t{len(sel[i])}\t{sum(sel[i])}\t{1 if what == "plate" else 0}\t1\n')
                # tears (zone 8): six fixed points of the largest armour shape, 5.25 units (0.9.3)
                arm = [s for s in shapes if not R.is_skin(s) and s.tris]
                # light pieces only: Python's rays are slow, the rule is the same for all
                if arm and sum(len(s.tris) for s in shapes) <= 12000 and len({s.name for s in shapes}) == len(shapes):
                    big = max(arm, key=lambda s: len(s.verts))
                    torn = R.tears(shapes, [big.verts[len(big.verts) * (k + 1) // 7] for k in range(6)], 5.25)
                    for i, s in enumerate(shapes):
                        if torn.get(s.name):
                            ft.write(f'{path}\t{i}\t{s.name}\t8\t{len(torn[s.name])}\t{sum(torn[s.name])}\t0\t1\n')
                fb.write(b''.join(rec))
            except Exception as e:  # noqa: BLE001
                fe.write(f'{path}\t{type(e).__name__}: {e}\n')
            done += 1
            if done % 250 == 0:
                print(f'{done}/{len(paths)}  {time.time() - started:.0f} s', flush=True)
    print(f'done: {done} files in {time.time() - started:.0f} s')


if __name__ == '__main__':
    main()
