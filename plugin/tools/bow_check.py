r"""Procedural Armor Destruction 0.16.3 - a bow's string, by the same rule as the plugin (Cut.cpp BowString): the triangles whose
three corners weigh at least STRING_MIN on the bones named "Bow_StringBone...". Read only.
  py bow_check.py <arcs.tsv | nif ...> [--dump=<file>]   counts for each bow: string triangles and how far the string reaches;
                                                          --dump: the shapes and answers for tools\bow_test (same rule in C++)
  blender -b --factory-startup --python bow_check.py -- <out.png> <nif> [<nif> ...]   pictures: whole, without the string"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402

STRING_MIN = 0.5


STRING_THIN = 3.0  # a string's separate piece: at most this thick across (units)


def string_tris(s):
    """the set of triangles of shape s that are its string (empty: none). The string's middle is on the string bones; its ends
    are often on the limbs' bones. So: every separate piece (corners shared, or at the same place) that holds a triangle on the
    string bones, when it is thin (STRING_THIN across, its length at least 4 times that); else the triangles on the string bones"""
    w = [0.0] * len(s.verts)
    for bone, lst in (s.bone_weights or {}).items():
        if 'bow_stringbone' in bone.lower():  # not StringL / StringR (crossbows): their prods hang on them too
            for v, x in lst:
                w[v] += x
    core = {t for t, tri in enumerate(s.tris) if all(w[v] >= STRING_MIN for v in tri)}
    if not core:
        return core
    place = R._weld(s.verts)
    par = list(range(len(s.verts)))

    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    for tri in s.tris:
        a, b, c = (place[v] for v in tri)
        par[find(a)] = find(b)
        par[find(b)] = find(c)
    pieces = {}
    for t, tri in enumerate(s.tris):
        pieces.setdefault(find(place[tri[0]]), []).append(t)
    out = set()
    for ts in pieces.values():
        mine = core.intersection(ts)
        if not mine:
            continue
        vs = [s.verts[v] for t in ts for v in s.tris[t]]
        ext = sorted(max(v[k] for v in vs) - min(v[k] for v in vs) for k in range(3))
        out |= set(ts) if ext[1] <= STRING_THIN and ext[2] >= 4 * max(ext[1], 0.5) else mine
    return out


def report(paths, dump=None):
    """dump: a file for tools\bow_test (each shape: its vertices, triangles, weights on the string bones, and the answer here)"""
    import struct
    R.load()
    fo = open(dump, 'wb') if dump else None
    bows = cut = 0
    for p in paths:
        try:
            f = R.pn.NifFile(p)
        except Exception:  # noqa: BLE001
            continue
        if not any('bow_stringbone' in b.lower() for s in f.shapes for b in (s.bone_names or [])):
            continue
        bows += 1
        line = []
        for s in f.shapes:
            k = string_tris(s)
            if fo and s.tris and s.bone_names:
                w = [0.0] * len(s.verts)
                for bone, lst in (s.bone_weights or {}).items():
                    if 'bow_stringbone' in bone.lower():
                        for v, x in lst:
                            w[v] += x
                fo.write(struct.pack('<II', len(s.verts), len(s.tris)))
                fo.write(struct.pack(f'<{3 * len(s.verts)}f', *[c for v in s.verts for c in v]))
                fo.write(struct.pack(f'<{3 * len(s.tris)}H', *[i for tri in s.tris for i in tri]))
                fo.write(struct.pack(f'<{len(s.verts)}f', *w))
                fo.write(bytes(1 if x in k else 0 for x in range(len(s.tris))))
            if k:
                zs = [s.verts[v][2] for t in k for v in s.tris[t]]
                ys = [s.verts[v][1] for t in k for v in s.tris[t]]
                line.append(f'{s.name}: {len(k)} of {len(s.tris)} (string {max(zs) - min(zs):.0f} u long, {max(ys) - min(ys):.1f} u deep)')
        cut += bool(line)
        print(os.path.basename(p), '|', '; '.join(line) or 'NO STRING FOUND')
    print(f'{bows} bows with string bones, string found on {cut}')
    if fo:
        fo.close()


def pictures(out, nifs):
    import bpy
    from mathutils import Vector
    bpy.ops.wm.read_factory_settings(use_empty=True)
    R.load()
    sc = bpy.context.scene
    grey = bpy.data.materials.new('g')
    grey.diffuse_color = (0.62, 0.62, 0.64, 1)
    red = bpy.data.materials.new('r')
    red.diffuse_color = (0.9, 0.2, 0.15, 1)

    def add(name, verts, tris, mat, off):
        me = bpy.data.meshes.new(name)
        me.from_pydata([tuple(Vector(v) + off) for v in verts], [], [tuple(t) for t in tris])
        ob = bpy.data.objects.new(name, me)
        sc.collection.objects.link(ob)
        me.materials.append(mat)
    x = 0.0
    lo, hi = Vector((1e9,) * 3), Vector((-1e9,) * 3)
    for p in nifs:
        shapes = [s for s in R.pn.NifFile(p).shapes if s.tris]
        size = max((max(v[k] for s in shapes for v in s.verts) - min(v[k] for s in shapes for v in s.verts)) for k in range(3))
        for s in shapes:
            k = string_tris(s)
            a, b = Vector((-x, 0, 0)), Vector((-x, size * 1.15, 0))  # whole (string in red) | without the string; bows one under another
            add(s.name, s.verts, s.tris, grey, a)
            add(s.name + ' string', s.verts, [s.tris[t] for t in sorted(k)], red, a + Vector((0, 0, 0.3)))
            add(s.name + ' rest', s.verts, [s.tris[t] for t in range(len(s.tris)) if t not in k], grey, b)
            for v in s.verts:
                for o in (Vector(v) + a, Vector(v) + b):
                    lo = Vector(map(min, lo, o))
                    hi = Vector(map(max, hi, o))
        x += max(size * 0.45, 30.0)
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    c = (lo + hi) / 2
    cam.data.ortho_scale = max(hi.y - lo.y, (hi.x - lo.x) * 1600 / 700) * 1.05
    sc.collection.objects.link(cam)
    # bows lie along Z or X in their nif: look from the side where they are widest
    cam.location = c + Vector((0, 0, 500))  # from above: the string along Y, the bow bent in X
    cam.rotation_euler = (c - cam.location).to_track_quat('-Z', 'X').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.color_type = 'MATERIAL'
    sc.render.resolution_x, sc.render.resolution_y = 1600, 700
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    a = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    if a and a[0].endswith('.png'):
        pictures(a[0], a[1:])
    else:
        paths = a
        if a and a[0].endswith('.tsv'):
            M = os.path.expandvars(r'%APPDATA%\Vortex\skyrimse\mods') + '\\'
            paths = [M + line.split('\t')[0] for line in open(a[0], encoding='utf-8').read().splitlines()[1:]] + a[1:]
        dump = next((x[7:] for x in sys.argv if x.startswith('--dump=')), None)
        report([x for x in paths if not x.startswith('--dump=')], dump)
