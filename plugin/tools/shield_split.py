r"""Procedural Armor Destruction (plan 2, point 23) - a rigid shield split in two by the plugin's rule (src\Split.h, written again
here): pictures of 12 of his shields (whole, then the two halves apart), and a dump for tools\split_test (the C++ rule must
answer the same for every triangle). Only reads.
  blender -b --factory-startup --python shield_split.py -- <out.png> [seed]
  py shield_split.py --dump=<file> [seed]"""
import glob
import math
import os
import random
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402

M = os.path.expandvars(r'%APPDATA%\Vortex\skyrimse\mods')


def halves(pos, tris, seed):
    """same as Split.h Halves: per shape, per triangle, 0 or 1"""
    allp = [p for s in pos for p in s]
    lo = [min(p[k] for p in allp) for k in range(3)]
    hi = [max(p[k] for p in allp) for k in range(3)]
    order = sorted(range(3), key=lambda k: -(hi[k] - lo[k]))  # stable like the C++ swaps? see below
    # the C++ sorts by swapping a < b when b is bigger: the same as a stable sort, biggest first
    along, across = order[0], order[1]
    mid = (lo[across] + hi[across]) * 0.5
    length = max(1.0, hi[along] - lo[along])
    width = hi[across] - lo[across]
    out = []
    for s, ts in zip(pos, tris):
        o = []
        for t in ts:
            c = [sum(s[v][k] for v in t) / 3.0 for k in range(3)]
            u = (c[along] - lo[along]) / length
            wave = width * (0.06 * math.sin(u * 9.0 + seed) + 0.035 * math.sin(u * 23.0 + 2.0 * seed))
            o.append(1 if c[across] - mid > wave else 0)
        out.append(o)
    return out, across


def shields(n, seed):
    R.load()
    ps = [p for p in glob.iglob(M + r'\*\meshes\**\*shield*.nif', recursive=True) if not re.search(r'1st|_go|gnd|ground', p, re.I)]
    random.seed(seed)
    random.shuffle(ps)
    got = []
    for p in ps:
        try:
            shapes = [s for s in R.pn.NifFile(p).shapes if s.tris and not s.bone_names and not R.is_collision(s.name)]
        except Exception:
            continue
        if not shapes or any('blood' in s.name.lower() for s in shapes[:1]):
            continue
        got.append((p, shapes))
        if len(got) == n:
            break
    return got


def dump(path, seed):
    with open(path, 'wb') as fo:
        for p, shapes in shields(30, seed):
            pos = [[tuple(v) for v in s.verts] for s in shapes]
            tris = [[tuple(t) for t in s.tris] for s in shapes]
            res, _ = halves(pos, tris, 1.7)
            fo.write(struct.pack('<I', len(shapes)))
            for s, ts, r in zip(pos, tris, res):
                fo.write(struct.pack('<II', len(s), len(ts)))
                fo.write(struct.pack(f'<{3 * len(s)}f', *[c for v in s for c in v]))
                fo.write(struct.pack(f'<{3 * len(ts)}H', *[i for t in ts for i in t]))
                fo.write(bytes(r))
    print('dumped')


def pictures(out, seed):
    import bpy
    from mathutils import Vector
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = []
    for rgb in ((0.62, 0.62, 0.65), (0.9, 0.35, 0.25), (0.3, 0.55, 0.9)):
        m = bpy.data.materials.new('m')
        m.diffuse_color = (*rgb, 1)
        mats.append(m)
    for n, (p, shapes) in enumerate(shields(12, seed)):
        pos = [[Vector(v) for v in s.verts] for s in shapes]
        res, across = halves([[tuple(v) for v in s] for s in pos], [s.tris for s in shapes], 1.7)
        allp = [v for s in pos for v in s]
        lo = Vector([min(v[k] for v in allp) for k in range(3)])
        hi = Vector([max(v[k] for v in allp) for k in range(3)])
        c = (lo + hi) / 2
        size = max(hi - lo)
        base = Vector(((n % 4) * 330.0, -(n // 4) * 150.0, 0))
        push = Vector((0, 0, 0))
        push[across] = 0.18 * size
        for s, sh, r in zip(pos, shapes, res):
            for half, mat, off in ((None, 0, Vector((-80, 0, 0))), (0, 1, Vector((60, 0, 0)) - push), (1, 2, Vector((60, 0, 0)) + push)):
                ts = [t for t, h in zip(sh.tris, r) if half is None or h == half]
                if not ts:
                    continue
                me = bpy.data.meshes.new('m')
                me.from_pydata([tuple((v - c) * (100.0 / size) + base + off) for v in s], [], [tuple(t) for t in ts])
                ob = bpy.data.objects.new('m', me)
                sc.collection.objects.link(ob)
                me.materials.append(mats[mat])
        print(n, os.path.basename(p))
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = 1400
    sc.collection.objects.link(cam)
    t = Vector((490, -150, 0))
    cam.location = t + Vector((0, 0, 800))
    cam.rotation_euler = (t - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.color_type = 'MATERIAL'
    sc.render.resolution_x, sc.render.resolution_y = 1800, 760
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    a = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    d = next((x[7:] for x in a if x.startswith('--dump=')), None)
    rest = [x for x in a if not x.startswith('--dump=')]
    seed = int(rest[-1]) if rest and rest[-1].isdigit() else 2
    if d:
        dump(d, seed)
    else:
        pictures(rest[0], seed)
