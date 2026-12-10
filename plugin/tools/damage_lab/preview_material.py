r"""Procedural Armor Destruction - pictures of the material map. Run: blender -b --factory-startup --python preview_material.py --
<in.padv> <out folder> <name> [<name> ...]     left: the armour with its own texture is not drawn; colours = materials
metal blue, leather brown, cloth red, fur yellow, mail cyan, wood green, skin pink"""
import struct
import sys

import bpy
from mathutils import Vector

COL = [(0.25, 0.45, 0.95), (0.45, 0.22, 0.08), (0.85, 0.15, 0.15), (0.95, 0.80, 0.15), (0.1, 0.85, 0.85), (0.2, 0.65, 0.2)]
a = sys.argv[sys.argv.index('--') + 1:]
f = open(a[0], 'rb')
for name in a[2:]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = []
    for i, c in enumerate(COL + [(0.9, 0.65, 0.55)]):
        m = bpy.data.materials.new(str(i))
        m.diffuse_color = (*c, 1)
        mats.append(m)
    lo, hi = Vector((1e9,) * 3), Vector((-1e9,) * 3)
    data = []
    for _ in range(struct.unpack('<I', f.read(4))[0]):
        n, = struct.unpack('<I', f.read(4))
        v = list(struct.iter_unpack('<3f', f.read(12 * n)))
        k, = struct.unpack('<I', f.read(4))
        t = list(struct.iter_unpack('<3H', f.read(6 * k)))
        data.append((v, t, f.read(k)))
    for v, t, m in data:
        for p in v:
            lo, hi = Vector(map(min, lo, p)), Vector(map(max, hi, p))
    size = hi - lo
    for side in (0, 1):
        for v, t, m in data:
            me = bpy.data.meshes.new('x')
            c = (lo + hi) / 2
            s = 1 if side == 0 else -1
            me.from_pydata([((p[0] - c.x) * s + (size.x * 0.55 if side == 0 else -size.x * 0.55), (p[1] - c.y) * s, p[2]) for p in v], [], t)
            for x in mats:
                me.materials.append(x)
            me.polygons.foreach_set('material_index', [6 if x == 255 else x for x in m])
            me.polygons.foreach_set('use_smooth', [True] * len(t))
            sc.collection.objects.link(bpy.data.objects.new('x', me))
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = max(size.x * 2.25, size.z * 1.05)
    cam.location = (0, size.length * 3 + 100, (lo.z + hi.z) / 2)
    cam.rotation_euler = (1.5708, 0, 3.14159)
    sc.collection.objects.link(cam)
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'STUDIO'
    sc.display.shading.color_type = 'MATERIAL'
    sc.display.shading.show_backface_culling = True
    sc.render.resolution_x = sc.render.resolution_y = 700
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = f'{a[1]}/{name}.png'
    bpy.ops.render.render(write_still=True)
