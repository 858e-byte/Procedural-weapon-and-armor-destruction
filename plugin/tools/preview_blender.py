r"""Procedural Armor Destruction - before / after picture of the part rule, rendered by Blender (no game needed).
Run: blender -b --factory-startup --python preview_blender.py -- <out.png> <nif> [<nif> ...]
Left: the piece whole. Middle: what stays once every zone that has parts has broken. Right: the parts that come off,
each in its zone's colour, where they were. The nifs are only read."""
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule  # noqa: E402

WELDED = False

COLOURS = [(0.9, 0.2, 0.15), (0.95, 0.55, 0.1), (0.2, 0.5, 0.95), (0.1, 0.8, 0.85), (0.6, 0.3, 0.9), (0.85, 0.3, 0.7),
           (0.3, 0.8, 0.3), (0.75, 0.8, 0.2)]
GREY = (0.62, 0.62, 0.64)


def material(name, rgb):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.diffuse_color = (*rgb, 1.0)
    return m


def add_mesh(name, verts, tris, mat, offset):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(Vector(v) + offset) for v in verts], [], [tuple(t) for t in tris])
    me.update()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    me.materials.append(mat)
    for poly in me.polygons:
        poly.use_smooth = True
    return ob


def main():
    global WELDED
    argv = sys.argv[sys.argv.index('--') + 1:]
    WELDED = True if '--welded' in argv else {0} if '--welded-shoulders' in argv else False
    body, shown = None, set()
    for x in [x for x in argv if x.startswith('--body=')]:  # 0.9.4: the actor's own body shown where the armour has none
        argv.remove(x)
        pad_rule.load()
        body = max(pad_rule.pn.NifFile(x[7:]).shapes, key=lambda s: len(s.verts))
    use_plates = '--plates' in argv  # 0.9.2: welded plates cut where skin is under them  # 0.9.0: pauldrons only
    argv = [x for x in argv if x not in ('--welded', '--welded-shoulders', '--plates')]
    out, nifs = argv[0], argv[1:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    pad_rule.load()
    sc = bpy.context.scene
    grey = material('grey', GREY)
    flesh = material('flesh', (0.80, 0.52, 0.40))
    zmats = [material(f'z{z}', COLOURS[z]) for z in range(8)]
    lo, hi = Vector((1e9, 1e9, 1e9)), Vector((-1e9, -1e9, -1e9))
    report = []
    shapes = []
    for path in nifs:
        f = pad_rule.pn.NifFile(path)
        kind = pad_rule.piece_kind_of_path(path)
        for s in f.shapes:
            if not s.bone_names or pad_rule.is_collision(s.name):
                continue
            shapes.append((s, kind, s.verts, s.tris, path))
            if pad_rule.is_skin(s):
                continue
            for v in s.verts:
                lo = Vector(map(min, lo, v))
                hi = Vector(map(max, hi, v))
    size = hi - lo
    gap = Vector((size.x * 1.15 + 15.0, 0.0, 0.0))
    centre = (lo + hi) / 2
    # every nif on its own: what is under a part is looked for in its own nif
    decided = {}
    for path in nifs:
        mine = [x for x in shapes if x[4] == path]
        raw = {x[0].name: pad_rule.parts(x[0], x[1], WELDED) for x in mine if not pad_rule.is_skin(x[0])}
        kept, cov = pad_rule.covered(raw, [x[0] for x in mine])
        for (n, z), c in cov.items():
            report.append(f'{os.path.basename(path)} {n}: {pad_rule.ZONE_NAMES[z]} covered {c:.2f}' + ('' if c >= pad_rule.COVER_MIN else ' -> KEPT (nothing under it)'))
        for x in mine:
            decided[id(x[0])] = kept.get(x[0].name, {})
        if use_plates:
            piece = pad_rule.Piece([x[0] for x in mine], mine[0][1])
            for x in mine:
                decided[id(x[0])] = {}
            for z in range(8):
                got, show, what = piece.decide(z, body)
                shown |= show
                if what != 'none':
                    report.append(f'{pad_rule.ZONE_NAMES[z]}: {what} PLATES')
                for x, q in zip(mine, got):
                    if q:
                        decided[id(x[0])][z] = q
    for s, kind, verts, tris, path in shapes:
        base = flesh if pad_rule.is_skin(s) else grey
        add_mesh(s.name + ' whole', verts, tris, base, gap)
        zones = decided.get(id(s), {})
        taken = set()
        for z, sel in zones.items():
            taken |= sel
            report.append(f'{s.name}: {pad_rule.ZONE_NAMES[z]} {len(sel)} tris taken off')
            idx = sorted(sel)
            add_mesh(f'{s.name} {pad_rule.ZONE_NAMES[z]}', verts, [tris[t] for t in idx], zmats[z], -gap)
        rest = [tris[t] for t in range(len(tris)) if t not in taken]
        if rest:
            add_mesh(s.name + ' rest', verts, rest, base, Vector((0, 0, 0)))
        if not zones and not pad_rule.is_skin(s):
            report.append(f'{s.name}: nothing taken off')
    if shown:
        add_mesh('own body', body.verts, [body.tris[k] for k in sorted(shown)], material('own', (0.95, 0.62, 0.35)), Vector((0, 0, 0)))
    # camera: from the front (+Y in Skyrim's nifs), a little from above and the side
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = max(size.x * 3.6 + 50.0, size.z * 1.9)
    cam = bpy.data.objects.new('cam', cam_data)
    sc.collection.objects.link(cam)
    target = centre + Vector((0, 0, 0))
    cam.location = target + Vector((0.3, 3.0, 0.5)).normalized() * (size.length * 3 + 100)
    cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'STUDIO'
    sc.display.shading.color_type = 'MATERIAL'
    sc.display.shading.show_cavity = True
    sc.display.shading.show_backface_culling = True  # as the game
    sc.display.shading.show_shadows = False
    sc.render.resolution_x, sc.render.resolution_y = 1500, 760
    sc.render.film_transparent = False
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)
    with open(os.path.splitext(out)[0] + '.txt', 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(nifs + [''] + report) + '\n')
    print('\n'.join(report))


main()
