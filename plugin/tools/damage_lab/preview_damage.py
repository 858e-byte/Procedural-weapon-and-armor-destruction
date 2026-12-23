r"""Procedural Armor Destruction - pictures of the local damage, with the armour's own texture, lit from the side.
Run: blender -b --factory-startup --python preview_damage.py -- <in.padv> <out.png> <view> [zoom x z]   (every piece of the file)
view: f front, b back, l, r. Every piece of the file is drawn (11/12). What was cut away is not drawn; the skin (and the body under, if any) is."""
import math
import struct
import sys

import bpy
from mathutils import Vector

a = sys.argv[sys.argv.index('--') + 1:]
src, out, view = a[0], a[1], a[2]
zoom = [float(x) for x in a[3:6]] if len(a) > 5 else None
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
f = open(src, 'rb')
lo, hi = Vector((1e9,) * 3), Vector((-1e9,) * 3)


def rd(fmt):
    return struct.unpack(fmt, f.read(struct.calcsize(fmt)))


# 11/12 (plan 2): every piece of the file (it used to draw the first one only: an outfit of cuirass, gauntlets and boots)
while True:
    hdr = f.read(4)
    if len(hdr) < 4:
        break
    made = []
    for k in range(struct.unpack('<I', hdr)[0]):
        made.append(None)
        skin, = rd('<B')
        n, = rd('<I')
        v = list(struct.iter_unpack('<3f', f.read(12 * n)))
        nr = list(struct.iter_unpack('<3f', f.read(12 * n)))
        uv = list(struct.iter_unpack('<2f', f.read(8 * n)))
        t = list(struct.iter_unpack('<3I', f.read(12 * rd('<I')[0])))
        f.read(12 * rd('<I')[0])
        tex = f.read(rd('<I')[0]).decode('utf-8')
        if not t:
            continue
        for p in v:
            lo, hi = Vector(map(min, lo, p)), Vector(map(max, hi, p))
        me = bpy.data.meshes.new('m')
        me.from_pydata(v, [], t)
        ul = me.uv_layers.new()
        ul.data.foreach_set('uv', [c for q in me.loops for c in (uv[q.vertex_index][0], 1 - uv[q.vertex_index][1])])
        me.polygons.foreach_set('use_smooth', [True] * len(me.polygons))
        me.normals_split_custom_set_from_vertices([Vector(q).normalized() if Vector(q).length > 0.1 else Vector((0, 0, 1)) for q in nr])
        m = bpy.data.materials.new('m')
        m.use_nodes = True
        m.use_backface_culling = True
        b = m.node_tree.nodes['Principled BSDF']
        b.inputs['Roughness'].default_value = 0.7 if skin else 0.36
        b.inputs['Metallic'].default_value = 0.0 if skin else 0.25
        if skin:
            b.inputs['Base Color'].default_value = (0.62, 0.36, 0.26, 1)
        else:
            try:
                im = m.node_tree.nodes.new('ShaderNodeTexImage')
                im.image = bpy.data.images.load(tex)
                g = m.node_tree.nodes.new('ShaderNodeGamma')
                g.inputs[1].default_value = 0.62
                m.node_tree.links.new(im.outputs[0], g.inputs[0])
                m.node_tree.links.new(g.outputs[0], b.inputs['Base Color'])
            except Exception as e:  # noqa: BLE001
                print('no texture', tex, e)
                b.inputs['Base Color'].default_value = (0.4, 0.4, 0.42, 1)
        me.materials.append(m)
        made[-1] = me
        sc.collection.objects.link(bpy.data.objects.new('m', me))
    for me in made:  # vertex colours (0.15.0): the marks of spells
        b = f.read(4)
        if len(b) < 4:
            break
        n, = struct.unpack('<I', b)
        col = f.read(4 * n)
        if not n or me is None:
            continue
        at = me.color_attributes.new('c', 'BYTE_COLOR', 'POINT')
        at.data.foreach_set('color_srgb', [x / 255 for x in col])
        nt = me.materials[0].node_tree
        b = nt.nodes['Principled BSDF'].inputs['Base Color']
        if b.links:
            v = nt.nodes.new('ShaderNodeVertexColor')
            v.layer_name = 'c'
            mx = nt.nodes.new('ShaderNodeVectorMath')
            mx.operation = 'MULTIPLY'
            src = b.links[0].from_socket
            nt.links.new(src, mx.inputs[0])
            nt.links.new(v.outputs[0], mx.inputs[1])
            nt.links.new(mx.outputs[0], b)
c = (lo + hi) / 2
size = hi - lo
d = {'f': Vector((0.12, 1, 0.08)), 'b': Vector((0.12, -1, 0.08)), 'l': Vector((-1, 0.15, 0.08)), 'r': Vector((1, 0.15, 0.08)), 'u': Vector((0.25, 0.2, -1)), 'w': Vector((0, 0, -1)) if size.x >= size.z else Vector((-1, 0, 0))}[view].normalized()
aim = Vector((zoom[1], zoom[2], c.z)) if zoom and view == 'u' else Vector((zoom[1], c.y, zoom[2])) if zoom and view in 'fb' else Vector((c.x, zoom[1], zoom[2])) if zoom else c
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
cam.data.type = 'ORTHO'
cam.data.ortho_scale = zoom[0] if zoom else max(size.x, size.z, size.y if view == 'w' else 0) * 1.05
cam.location = aim + d * 300
cam.data.clip_end = 1000
cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
sc.collection.objects.link(cam)
sc.camera = cam
side = d.cross(Vector((0, 0, 1))).normalized()
for w, e in ((d * 0.5 + side * 1.0 + Vector((0, 0, 0.7)), 3.2), (d * 0.8 - side * 0.9 + Vector((0, 0, 0.1)), 0.8)):
    s = bpy.data.objects.new('s', bpy.data.lights.new('s', 'SUN'))
    s.data.energy = e
    s.data.angle = 0.15
    s.rotation_euler = (-w).to_track_quat('-Z', 'Y').to_euler()
    sc.collection.objects.link(s)
sc.world = bpy.data.worlds.new('w')
sc.world.use_nodes = True
sc.world.node_tree.nodes['Background'].inputs[0].default_value = (0.16, 0.17, 0.2, 1)
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
sc.render.resolution_x = sc.render.resolution_y = 640
sc.view_settings.view_transform = 'Standard'
sc.render.filepath = out
bpy.ops.render.render(write_still=True)
