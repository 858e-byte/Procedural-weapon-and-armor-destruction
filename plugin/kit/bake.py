r"""0.35.0: one set of pictures for the whole kit: blender -b kit.blend --python bake.py -- <out folder> [size]
SPDX-License-Identifier: GPL-3.0-or-later"""
import bpy, os, sys
import numpy as np
a = sys.argv[sys.argv.index('--') + 1:]; OUT = os.path.abspath(a[0]); SIZE = int(a[1]) if len(a) > 1 else 2048
N = ['Kit', 'Hammer', 'Plate', 'Shield', 'Blade', 'Roll', 'Hide', 'Awl', 'Whetstone']; O = [bpy.data.objects[n] for n in N]; S = bpy.context.scene
bpy.data.objects['floor'].hide_render = True
for i, o in enumerate(O): o.location = (i * 3.0, 0, 0); o.hide_render = False  # apart: no shadow of one on another
bpy.ops.object.select_all(action='DESELECT')
for o in O:
    o.select_set(True)
    if not o.data.uv_layers: o.data.uv_layers.new(name='UVMap')
bpy.context.view_layer.objects.active = O[0]; bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
bpy.ops.uv.smart_project(angle_limit=1.05, island_margin=0.0, area_weight=0.3, correct_aspect=True, scale_to_bounds=False)
bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.average_islands_scale(); bpy.ops.uv.pack_islands(margin=.0016, rotate=True); bpy.ops.object.mode_set(mode='OBJECT')
S.render.engine = 'CYCLES'; S.cycles.device = 'CPU'; S.cycles.samples = 12; S.cycles.use_denoising = False; S.render.threads_mode = 'FIXED'; S.render.threads = 14
used = 0.0
for o in O:
    uv = np.empty(len(o.data.loops) * 2, np.float32); o.data.uv_layers.active.data.foreach_get('uv', uv); u = uv.reshape(-1, 3, 2); p, q = u[:, 1] - u[:, 0], u[:, 2] - u[:, 0]
    used += float(np.abs(p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]).sum()) / 2
print('BAKE part of the picture used', round(used, 2), flush=True)
mats = {m for o in O for m in o.data.materials}
for q, kind, space in (('c', 'DIFFUSE', 'sRGB'), ('r', 'ROUGHNESS', 'Non-Color'), ('n', 'NORMAL', 'Non-Color')):
    im = bpy.data.images.new('kit_' + q, SIZE, SIZE, alpha=False, float_buffer=False); im.colorspace_settings.name = space
    for m in mats:
        t = m.node_tree; x = t.nodes.get('BAKE') or t.nodes.new('ShaderNodeTexImage'); x.name = 'BAKE'; x.image = im; t.nodes.active = x
    kw = dict(pass_filter={'COLOR'}) if kind == 'DIFFUSE' else dict(normal_space='TANGENT', normal_g='NEG_Y') if kind == 'NORMAL' else {}
    bpy.ops.object.bake(type=kind, use_clear=True, margin=4, **kw); im.filepath_raw = os.path.join(OUT, f'kit_{q}.png'); im.file_format = 'PNG'; im.save(); print('BAKE', q, flush=True)
# how much each place shines: painted from the materials
im = bpy.data.images.new('kit_m', SIZE, SIZE, alpha=False); im.colorspace_settings.name = 'Non-Color'
for m in mats:
    t = m.node_tree; t.nodes['BAKE'].image = im; e = t.nodes.new('ShaderNodeEmission'); v = {'Raw': 1, 'Steel': .85, 'Iron': .5}.get(m.name, .06); e.inputs[0].default_value = (v, v, v, 1); out = next(n for n in t.nodes if n.type == 'OUTPUT_MATERIAL'); t.links.new(e.outputs[0], out.inputs[0])
S.cycles.samples = 1; bpy.ops.object.bake(type='EMIT', use_clear=True, margin=4); im.filepath_raw = os.path.join(OUT, 'kit_m.png'); im.file_format = 'PNG'; im.save()
for o in O: o.location = (0, 0, 0)
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'kit_baked.blend')); print('BAKE done', flush=True)
