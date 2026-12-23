r"""Procedural Armor Destruction - before / after picture of the dents (same formula as src\Cut.cpp PressDents).
Run: blender -b --factory-startup --python preview_dents.py -- <out.png> <nif> [dents] [depth] [radius] [shade]
Dents land on random points of the upper body (fixed seed), as blows would. Left: whole. Right: dented (the camera looks from the front), with the
vertices pushed in along their normal and the normals tilted towards each hollow. The nif is only read."""
import math
import os
import random
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule  # noqa: E402


def dented(verts, normals, centres, depth, radius, shade):
    push = [0.0] * len(verts)
    tilt = [Vector((0, 0, 0)) for _ in verts]
    for v, p in enumerate(verts):
        n = Vector(normals[v]).normalized()
        for c in centres:
            off = Vector(p) - c
            d = off.length
            if d >= radius:
                continue
            q = 1.0 - d * d / (radius * radius)
            push[v] += depth * q * q
            u = off - n * off.dot(n)
            if u.length > 1e-4:
                tilt[v] += u.normalized() * (depth * 4.0 * q * d / (radius * radius)) * shade
    nv, nn = [], []
    for v, p in enumerate(verts):
        n = Vector(normals[v]).normalized()
        nv.append(tuple(Vector(p) - n * min(push[v], depth * 1.6)))
        nn.append(tuple((n - tilt[v]).normalized()) if push[v] > 0 else tuple(n))
    return nv, nn


def add(name, verts, tris, normals, offset, mat):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(Vector(v) + offset) for v in verts], [], [tuple(t) for t in tris])
    me.update()
    for poly in me.polygons:
        poly.use_smooth = True
    loops = [normals[me.loops[i].vertex_index] for i in range(len(me.loops))]
    me.normals_split_custom_set(loops)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    me.materials.append(mat)
    return ob


def main():
    a = sys.argv[sys.argv.index('--') + 1:]
    out, path = a[0], a[1]
    count = int(a[2]) if len(a) > 2 else 20
    depth = float(a[3]) if len(a) > 3 else 0.8
    radius = float(a[4]) if len(a) > 4 else 6.0
    shade = float(a[5]) if len(a) > 5 else 1.5
    bpy.ops.wm.read_factory_settings(use_empty=True)
    pad_rule.load()
    f = pad_rule.pn.NifFile(path)
    mat = bpy.data.materials.new('metal')
    mat.diffuse_color = (0.6, 0.6, 0.63, 1)
    mat.metallic = 0.8
    mat.roughness = 0.35
    shapes = [s for s in f.shapes if s.bone_names and not pad_rule.is_skin(s) and s.normals]
    allv = [Vector(v) for s in shapes for v in s.verts]
    lo = Vector((min(v.x for v in allv), min(v.y for v in allv), min(v.z for v in allv)))
    hi = Vector((max(v.x for v in allv), max(v.y for v in allv), max(v.z for v in allv)))
    size = hi - lo
    # dents: random points of the front of the upper body (as blows from in front would land)
    rng = random.Random(7)
    top = [v for v in allv if v.z > lo.z + size.z * 0.55 and v.y > (lo.y + hi.y) / 2]
    centres = [rng.choice(top) for _ in range(count)]
    gap = Vector((size.x * 1.15 + 10.0, 0, 0))
    for s in shapes:
        add(s.name + ' whole', s.verts, s.tris, [tuple(Vector(n).normalized()) for n in s.normals], gap / 2, mat)
        nv, nn = dented(s.verts, s.normals, centres, depth, radius, shade)
        add(s.name + ' dented', nv, s.tris, nn, -gap / 2, mat)
    sc = bpy.context.scene
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = size.x * 2.3 + 10
    cam = bpy.data.objects.new('cam', cam_data)
    sc.collection.objects.link(cam)
    target = Vector(((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z + size.z * 0.72))
    cam.location = target + Vector((0.25, 3.0, 0.35)).normalized() * (size.length * 3 + 100)
    cam.rotation_euler = (target - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'STUDIO'
    sc.display.shading.show_specular_highlight = True
    sc.display.shading.color_type = 'MATERIAL'
    sc.display.shading.show_cavity = False
    sc.render.resolution_x, sc.render.resolution_y = 1500, 800
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)
    print(f'{count} dents, depth {depth}, radius {radius}, shade {shade}')


main()

