r"""Procedural Armor Destruction - tears (cloth, leather) and chips (small pieces) before / after, as Cut.cpp does them.
Run: blender -b --factory-startup --python preview_marks.py -- <out.png> <nif> <tear|chip> [count] [radius]
Marks land on random points of the front (fixed seed), as blows would. Left (camera from the front): whole; right: after.
The nif is only read."""
import os
import random
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule  # noqa: E402


def add(name, verts, tris, offset, rgb):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(Vector(v) + offset) for v in verts], [], [tuple(t) for t in tris])
    me.update()
    for poly in me.polygons:
        poly.use_smooth = True
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    m = bpy.data.materials.new(name)
    m.diffuse_color = (*rgb, 1)
    me.materials.append(m)


def main():
    a = sys.argv[sys.argv.index('--') + 1:]
    out, path, mode = a[0], a[1], a[2]
    count = int(a[3]) if len(a) > 3 else 8
    radius = float(a[4]) if len(a) > 4 else 4.0
    bpy.ops.wm.read_factory_settings(use_empty=True)
    pad_rule.load()
    f = pad_rule.pn.NifFile(path)
    shapes = [s for s in f.shapes if s.bone_names and not pad_rule.is_collision(s.name)]
    arm = [s for s in shapes if not pad_rule.is_skin(s)]
    allv = [Vector(v) for s in arm for v in s.verts]
    lo = Vector((min(v.x for v in allv), min(v.y for v in allv), min(v.z for v in allv)))
    hi = Vector((max(v.x for v in allv), max(v.y for v in allv), max(v.z for v in allv)))
    size = hi - lo
    rng = random.Random(11)
    front = [v for v in allv if v.y > (lo.y + hi.y) / 2]
    pts = [tuple(rng.choice(front)) for _ in range(count)]
    sel = pad_rule.tears(shapes, pts, radius) if mode == 'tear' else pad_rule.chips(shapes, pts)
    gap = Vector((size.x * 1.15 + 10.0, 0, 0))
    for s in shapes:
        skin = pad_rule.is_skin(s)
        col = (0.80, 0.52, 0.40) if skin else (0.62, 0.62, 0.66)
        add(s.name + ' whole', s.verts, s.tris, gap / 2, col)
        gone = sel.get(s.name, set())
        add(s.name + ' after', s.verts, [t for i, t in enumerate(s.tris) if i not in gone], -gap / 2, col)
        print(f'{s.name}: {len(gone)} triangles taken')
    sc = bpy.context.scene
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = max(size.x * 2.4 + 10, size.z * 1.15)
    cam = bpy.data.objects.new('cam', cam_data)
    sc.collection.objects.link(cam)
    target = (lo + hi) / 2
    cam.location = target + Vector((0.25, 3.0, 0.3)).normalized() * (size.length * 3 + 100)
    cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'STUDIO'
    sc.display.shading.color_type = 'MATERIAL'
    sc.display.shading.show_cavity = True
    sc.display.shading.show_backface_culling = True  # as the game
    sc.render.resolution_x, sc.render.resolution_y = 1400, 800
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)


main()
