r"""Procedural Armor Destruction (plan 2, point 46) - a helmet split in two, by the rule the plugin would use: the plane through
the head's bone, square to the side the blow came from (left or right), with a ragged edge; the struck half goes, the other
stays. Pictures of 10 of his helmets with the game's head under them. Only reads.
  blender -b --factory-startup --python helmet_split.py -- <out.png> [seed] [--hair=<hair nif>]
--hair (0.17.6, bHelmetHair): the hair under each helmet, as the 0.17.6 showed it: only where the half is gone.
Since the 0.22.0 all of it shows, tucked under the rest: tools\hair_test\preview.py."""
import glob
import math
import os
import random
import re
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pad_rule as R  # noqa: E402

D = r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets'
M = os.path.expandvars(r'%APPDATA%\Vortex\skyrimse\mods')
HEAD = Vector((0.0, -1.55, 120.34))  # NPC Head [Head], rest pose (skeleton.nif)


def split(shape, side, seed):
    """triangles of the struck half: their middle past the plane x = HEAD.x (side -1 left, +1 right), the edge a little ragged"""
    out = set()
    for t, (a, b, c) in enumerate(shape.tris):
        m = (Vector(shape.verts[a]) + Vector(shape.verts[b]) + Vector(shape.verts[c])) / 3
        wave = 0.9 * math.sin(m.z * 0.9 + seed) + 0.5 * math.sin(m.y * 1.7 + 2 * seed)
        if (m.x - HEAD.x) * side > wave:
            out.add(t)
    return out


def main():
    argv = sys.argv[sys.argv.index('--') + 1:]
    hairPath = next((x[7:] for x in argv if x.startswith('--hair=')), None)
    argv = [x for x in argv if not x.startswith('--hair=')]
    out = argv[0]
    seed = int(argv[1]) if len(argv) > 1 else 3
    random.seed(seed)
    R.load()
    paths = [p for p in glob.iglob(M + r'\*\meshes\**\*_1.nif', recursive=True) if re.search(r'helm|helmet', os.path.basename(p), re.I) and '1st' not in p.lower()]
    random.shuffle(paths)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = {}
    for name, rgb in (('grey', (0.6, 0.6, 0.63)), ('red', (0.9, 0.25, 0.2)), ('skin', (0.82, 0.6, 0.48))):
        m = bpy.data.materials.new(name)
        m.diffuse_color = (*rgb, 1)
        mats[name] = m
    head = R.pn.NifFile(os.path.join(D, 'malehead.nif')).shapes[0]
    hv = [Vector(v) + Vector(head.transform.translation) for v in head.verts]
    hair = []  # (verts, tris) of the hair, as placed on the head
    if hairPath:
        for s in R.pn.NifFile(hairPath).shapes:
            if s.tris:
                hair.append(([Vector(v) + Vector(s.transform.translation) for v in s.verts], s.tris))
        m = bpy.data.materials.new('hair')
        m.diffuse_color = (0.35, 0.22, 0.12, 1)
        mats['hair'] = m

    def add(verts, tris, mat, off):
        me = bpy.data.meshes.new('m')
        me.from_pydata([tuple(v + off) for v in verts], [], [tuple(t) for t in tris])
        for p in me.polygons:
            p.use_smooth = True
        ob = bpy.data.objects.new('m', me)
        sc.collection.objects.link(ob)
        me.materials.append(mats[mat])
    n = 0
    for p in paths:
        try:
            shapes = [s for s in R.pn.NifFile(p).shapes if s.bone_names and s.tris and not R.is_collision(s.name) and not R.is_skin(s)]
        except Exception:
            continue
        if not shapes:
            continue
        vs = [Vector(v) for s in shapes for v in s.verts]
        if not vs or abs(sum(v.z for v in vs) / len(vs) - HEAD.z) > 15:
            continue  # not around the head (a hood worn on the back, a crown far up)
        col, row = n % 5, n // 5
        off = Vector((col * 70.0, 0.0, -row * 50.0)) - HEAD
        side = 1 if n % 2 else -1
        add(hv, head.tris, 'skin', off + Vector((0, 0, 0)))
        for hverts, htris in hair:  # 0.17.6: hidden where the helmet's half stays
            keep = [t for t in htris if (sum(hverts[v].x for v in t) / 3 - HEAD.x) * side > 0]
            if keep:
                add(hverts, keep, 'hair', off)
        for s in shapes:
            gone = split(s, side, seed + n)
            add([Vector(v) for v in s.verts], [s.tris[t] for t in range(len(s.tris)) if t not in gone], 'grey', off)
            add([Vector(v) + Vector((side * 14.0, 0, -6.0)) for v in s.verts], [s.tris[t] for t in sorted(gone)], 'red', off)
        print(n, os.path.basename(p), p.split('mods\\')[1].split('\\')[0][:40])
        n += 1
        if n == 10:
            break
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = 360
    sc.collection.objects.link(cam)
    c = Vector((140, 0, -25))
    cam.location = c + Vector((0.15, 1, 0.12)).normalized() * 400
    cam.rotation_euler = (c - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.color_type = 'MATERIAL'
    sc.display.shading.show_backface_culling = True
    sc.render.resolution_x, sc.render.resolution_y = 1600, 700
    sc.world = bpy.data.worlds.new('w')
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)


main()
