r"""0.35.0: the kit's models for the game, from kit_baked.blend and its pictures (recipes of another mod, seen working in game):
  blender -b kit_baked.blend --python export.py -- <folder of the pictures> <data folder>
On the ground: kit (0.36.0: a collision round its block and anvil, or the game could not see it to activate it); plate, shield, blade, hide (none:
nothing to trip on). Inventory: roll, with
the collision of a small thing. In the right hand (AnimObjectR): hammer, awl, whetstone. SPDX-License-Identifier: GPL-3.0-or-later"""
import bpy, bmesh, os, re, subprocess, sys
from ctypes import byref
import numpy as np
from mathutils import Matrix, Vector as V
A = sys.argv[sys.argv.index('--') + 1:]; SRC, DATA = os.path.abspath(A[0]), os.path.abspath(A[1]); LD = r'C:\skyrim-dev\blender'; K = 70.0
TEX, NIF = (os.path.join(DATA, x, 'ProceduralArmorDestruction') for x in ('textures', 'meshes')); os.makedirs(TEX, exist_ok=True); os.makedirs(NIF, exist_ok=True)
TEXCONV = r'C:\skyrim-dev\chaine\tools\bin\texconv.exe'
s_ = open(os.path.join(LD, 'modele', 'convert.py'), encoding='utf-8').read(); exec(s_[s_.index('def save_rgba'):s_.index('def water')])
bpy.ops.preferences.addon_enable(module='io_scene_nifly')
import io_scene_nifly.pyn.pynifly as pn
from io_scene_nifly.pyn.pynifly import NifFile
from io_scene_nifly.pyn.nifconstants import ShaderFlags2
c, r, n, m = (pixels(bpy.data.images.load(os.path.join(SRC, f'kit_{x}.png')), 2048) for x in 'crnm')
c[..., 3] = 1; save_rgba(c, os.path.join(TEX, 'repairkit.tga')); dds(os.path.join(TEX, 'repairkit.tga'), False)
n[..., 3] = np.clip((1 - r[..., 1]) * (.25 + .75 * m[..., 0]), .02, .8); save_rgba(n, os.path.join(TEX, 'repairkit_n.tga')); dds(os.path.join(TEX, 'repairkit_n.tga'), True)
D, Nm = 'textures\\ProceduralArmorDestruction\\repairkit.dds', 'textures\\ProceduralArmorDestruction\\repairkit_n.dds'
mt = bpy.data.materials.new('PAD_kit'); mt['BSShaderTextureSet_Diffuse'] = D; mt['BSShaderTextureSet_Normal'] = Nm
PART = {'Kit': ('kit', 3), 'Plate': ('plate', 0), 'Shield': ('shield', 0), 'Blade': ('blade', 0), 'Hide': ('hide', 0), 'Roll': ('roll', 1), 'Hammer': ('hammer', 2), 'Awl': ('awl', 2), 'Whetstone': ('whetstone', 2)}
mesh = {}
for k in PART:
    o = bpy.data.objects[k]; me = o.data; me.transform(Matrix.Scale(K, 4)); me.materials.clear(); me.materials.append(mt); me.polygons.foreach_set('material_index', [0] * len(me.polygons)); me.name = 'PAD_' + k; mesh[k] = me; me.use_fake_user = True
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
ONLY = A[2].split(',') if len(A) > 2 else list(PART)
for k, (name, how) in [x for x in PART.items() if x[0] in ONLY]:
    for o in list(bpy.data.objects): bpy.data.objects.remove(o)
    base = os.path.join(LD, 'work', 'animobjectbarrag.nif' if how == 2 else 'cauldronempty02.nif'); bpy.ops.import_scene.pynifly(filepath=base, rename_bones=False, rename_bones_niftools=False)
    for x in [x for x in bpy.data.objects if x.type == 'MESH' and not x.name.startswith('bhk')]: bpy.data.objects.remove(x)
    root = next(x for x in bpy.data.objects if x.get('pynRoot')); root['pynNodeName'] = 'PAD_' + k; root.name = 'PAD_' + k + ':ROOT'; me = mesh[k]
    if how == 0:
        for x in [x for x in bpy.data.objects if x.name.startswith(('bhk', 'BSX'))]: bpy.data.objects.remove(x)
    if how == 1:
        co = next(x for x in bpy.data.objects if x.name.startswith('bhkConvex')); P = np.array([v.co for v in me.vertices]); lo, hi = P.min(0), P.max(0); b = bmesh.new(); inv = co.matrix_world.inverted()
        for x in (lo[0], hi[0]):
            for y in (lo[1], hi[1]):
                for z in (lo[2], hi[2]): b.verts.new(inv @ V((x, y, z)))
        bmesh.ops.convex_hull(b, input=b.verts[:]); bmesh.ops.triangulate(b, faces=b.faces[:]); b.to_mesh(co.data); b.free()
    if how == 3:
        co = next(x for x in bpy.data.objects if x.name.startswith('bhkConvex')); P = np.array([v.co for v in me.vertices]); P = P[(P[:, 2] > 3) & (np.hypot(P[:, 0], P[:, 1]) < 20)]; b = bmesh.new(); inv = co.matrix_world.inverted()
        R = max(np.hypot(P[:, 0], P[:, 1]).max() - 2, 10); print('KIT hull', R, P[:, 2].max())
        for i in range(8):
            for z in (0.5, P[:, 2].max()): b.verts.new(inv @ V((R * np.cos(i * np.pi / 4 + np.pi / 8), R * np.sin(i * np.pi / 4 + np.pi / 8), z)))
        bmesh.ops.convex_hull(b, input=b.verts[:]); bmesh.ops.triangulate(b, faces=b.faces[:]); b.to_mesh(co.data); b.free()
    o = bpy.data.objects.new('PAD_' + k, me); bpy.context.scene.collection.objects.link(o); o.parent = root
    for x in bpy.data.objects: x.select_set(True)
    bpy.context.view_layer.objects.active = root; p = os.path.join(NIF, name + '.nif')
    if os.path.exists(p): os.remove(p)
    bpy.ops.export_scene.pynifly(filepath=p, target_game='SKYRIMSE', rename_bones=False, rename_bones_niftools=False, preserve_hierarchy=True, export_modifiers=False, export_animations=False, export_pose=False, intuit_defaults=False)
    F = NifFile(p)
    for s in F.shapes:
        s.set_texture('Diffuse', D); s.set_texture('Normal', Nm); q = s.shader.properties; q.shaderflags2_set(ShaderFlags2.DOUBLE_SIDED); q.Glossiness, q.Spec_Str = 45.0, .9; q.Spec_Color.x = q.Spec_Color.y = q.Spec_Color.z = 1.0; pn.check_return(pn.nifly.setBlock, F._handle, s.shader.id, byref(q))
    F.save(); d = open(p, 'rb').read()
    if how == 1: sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); from falls import falls; falls(p); d = open(p, 'rb').read()  # 0.36.2
    if how == 2: assert d.count(b'AnimObjectL') == 1; d = d.replace(b'AnimObjectL', b'AnimObjectR'); open(p, 'wb').write(d)
    F = NifFile(p); vs = np.array([v for s in F.shapes for v in s.verts]); co = F.rootNode.collision_object
    print('NIF', name, F.rootNode.blockname, [(s.name, len(s.verts), len(s.tris), dict(s.textures).get('Diffuse')) for s in F.shapes], 'box', vs.min(0).round(1), vs.max(0).round(1), 'collision', (co.body.shape.blockname, co.body.properties.collisionFilter_layer, co.body.properties.motionSystem, co.body.properties.mass) if co else None, set(re.findall(rb'AnimObject[A-Z]', d)), os.path.getsize(p), flush=True)
