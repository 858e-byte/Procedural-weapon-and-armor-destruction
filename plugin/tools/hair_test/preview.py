r"""Procedural Armor Destruction - pictures of tools\hair_test: the hair as made (top) and tucked (bottom) under helmets split in two.
  blender -b --factory-startup --python preview.py -- <export.bin> <fitted.bin> <out.png> <hair number> [view: front, back, left, right]"""
import struct
import sys

import bpy
from mathutils import Vector

ex, fi, out, which = sys.argv[sys.argv.index('--') + 1:][:4]
view = (sys.argv[sys.argv.index('--') + 5:] or ['front'])[0]
f, g = open(ex, 'rb'), open(fi, 'rb')


def get(h, fmt):
    return struct.unpack('<' + fmt, h.read(struct.calcsize('<' + fmt)))


def mesh():
    n = f.read(get(f, 'I')[0]).decode()
    v, t = get(f, 'II')
    a, b = get(f, f'{v * 3}f'), get(f, f'{t * 3}H')
    return n, [a[i:i + 3] for i in range(0, v * 3, 3)], [b[i:i + 3] for i in range(0, t * 3, 3)]


head = mesh()
hairs = [mesh() for _ in range(get(f, 'I')[0])]
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
mats = {}
for name, rgb in (('metal', (0.55, 0.57, 0.62)), ('skin', (0.82, 0.6, 0.48)), ('hair', (0.45, 0.22, 0.08))):
    mats[name] = bpy.data.materials.new(name)
    mats[name].diffuse_color = (*rgb, 1)


def add(v, t, m, off):
    me = bpy.data.meshes.new('m')
    me.from_pydata([tuple(Vector(x) + off) for x in v], [], t)
    me.materials.append(mats[m])
    sc.collection.objects.link(bpy.data.objects.new('m', me))


look = {'front': Vector((0.25, 1, 0.1)), 'back': Vector((0.2, -1, 0.15)), 'left': Vector((-1, 0.3, 0.1)), 'right': Vector((1, 0.3, 0.1))}[view].normalized()
across = Vector((0, 0, 1)).cross(look).normalized()
n = get(f, 'I')[0]
for k in range(n):
    f.read(4)
    helm = mesh()
    bald = g.read(len(head[2]))
    for i, h in enumerate(hairs):
        a = get(g, 'I')[0]
        p = get(g, f'{a * 3}f')
        hide = g.read(get(g, 'I')[0])
        if i != int(which) or k >= 6:
            continue
        for row, (v, t) in enumerate(((h[1], h[2]), ([p[j:j + 3] for j in range(0, a * 3, 3)], [x for x, q in zip(h[2], hide) if not q]))):
            off = across * (k * 34.0) + Vector((0, 0, -row * 42.0))
            add(head[1], [x for x, q in zip(head[2], bald) if not (row and q)], 'skin', off)
            add(helm[1], helm[2], 'metal', off)
            add(v, t, 'hair', off)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
cam.data.type, cam.data.ortho_scale = 'ORTHO', 210
sc.collection.objects.link(cam)
c = across * (min(n, 6) - 1) * 17.0 + Vector((0, 0, -22))
cam.location = c + look * 300
cam.rotation_euler = look.to_track_quat('Z', 'Y').to_euler()
sc.camera = cam
sc.render.engine = 'BLENDER_WORKBENCH'
sc.display.shading.color_type = 'MATERIAL'
sc.display.shading.show_cavity = True
sc.render.resolution_x, sc.render.resolution_y = 1800, 780
sc.world = bpy.data.worlds.new('w')
sc.render.filepath = out
bpy.ops.render.render(write_still=True)
