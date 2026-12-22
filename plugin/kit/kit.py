r"""Procedural Armor Destruction 0.35.0 - the field repair kit, our own models (22/12): modelled here in metres, baked into one set of pictures.
  blender -b --factory-startup --python kit.py -- <out folder> [quick]   -> kit.blend, kit_c.png, kit_n.png, kit_s.png, views
X to the right of the one who kneels, Y away from them, Z up; the origin is the foot of the anvil's block.
SPDX-License-Identifier: GPL-3.0-or-later"""
import bpy, bmesh, math, os, random, sys
from mathutils import Vector as V, Matrix, noise
OUT = os.path.abspath(sys.argv[sys.argv.index('--') + 1]); QUICK = 'quick' in sys.argv; os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True); random.seed(11); C = bpy.context.scene.collection; TAU = 2 * math.pi
Rx, Ry, Rz = (lambda a, x=x: Matrix.Rotation(math.radians(a), 4, x) for x in 'XYZ'); T = lambda *p: Matrix.Translation(p)


# ---------------------------------------------------------------- materials
def mat(name, dark, mid, light, metal, rough, scale, fibre=(1, 1, 1), bump=.5, worn=None, dirt=.6):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; t.nodes.clear(); n = t.nodes.new; l = t.links.new
    o, b = n('ShaderNodeOutputMaterial'), n('ShaderNodeBsdfPrincipled'); l(b.outputs[0], o.inputs[0]); co = n('ShaderNodeTexCoord')
    mp = n('ShaderNodeMapping'); mp.inputs['Scale'].default_value = fibre; l(co.outputs['Object'], mp.inputs[0])
    def nz(s, d, r=.6):
        q = n('ShaderNodeTexNoise'); l(mp.outputs[0], q.inputs['Vector']); q.inputs['Scale'].default_value = s; q.inputs['Detail'].default_value = d; q.inputs['Roughness'].default_value = r; return q.outputs[0]
    def ramp(src, pts):
        r = n('ShaderNodeValToRGB'); e = r.color_ramp.elements; e[0].position, e[0].color = pts[0][0], (*pts[0][1], 1); e[1].position, e[1].color = pts[-1][0], (*pts[-1][1], 1)
        for p, c in pts[1:-1]: x = e.new(p); x.color = (*c, 1)
        l(src, r.inputs[0]); return r.outputs[0]
    def mix(kind, f, a, c):
        x = n('ShaderNodeMix'); x.data_type = 'RGBA'; x.blend_type = kind
        if isinstance(f, float): x.inputs[0].default_value = f
        else: l(f, x.inputs[0])
        for i, k in ((6, a), (7, c)):
            if isinstance(k, tuple): x.inputs[i].default_value = (*k, 1)
            else: l(k, x.inputs[i])
        return x.outputs[2]
    a, c, big = nz(scale, 8, .68), nz(scale * 5, 4, .7), nz(scale * .22, 3)
    col = ramp(a, [(.3, dark), (.5, mid), (.72, light)])
    col = mix('MULTIPLY', 1.0, col, ramp(big, [(.3, (.62, .6, .58)), (.65, (1.12, 1.1, 1.08))]))
    if worn:  # rubbed edges: the bent normal of a bevel against the true one
        bv = n('ShaderNodeBevel'); bv.samples = 8; bv.inputs['Radius'].default_value = .0035; ge = n('ShaderNodeNewGeometry'); d = n('ShaderNodeVectorMath'); d.operation = 'DOT_PRODUCT'
        l(bv.outputs[0], d.inputs[0]); l(ge.outputs['Normal'], d.inputs[1]); e = ramp(d.outputs['Value'], [(.90, (1, 1, 1)), (.995, (0, 0, 0))])
        k = n('ShaderNodeMath'); k.operation = 'MULTIPLY'; l(e, k.inputs[0]); l(ramp(c, [(.35, (.25,) * 3), (.6, (1, 1, 1))]), k.inputs[1]); col = mix('MIX', k.outputs[0], col, worn)
    ao = n('ShaderNodeAmbientOcclusion'); ao.samples = 12; ao.inputs['Distance'].default_value = .03
    col = mix('MULTIPLY', 1.0, col, ramp(ao.outputs['AO'], [(.2, (1 - dirt,) * 3), (.85, (1, 1, 1))])); l(col, b.inputs['Base Color'])
    b.inputs['Metallic'].default_value = 0.0; r = n('ShaderNodeMapRange'); l(c, r.inputs[0]); r.inputs[3].default_value = rough - .12; r.inputs[4].default_value = rough + .12; l(r.outputs[0], b.inputs['Roughness'])
    h = n('ShaderNodeMath'); h.operation = 'MULTIPLY_ADD'; l(a, h.inputs[0]); h.inputs[1].default_value = 1.4; l(c, h.inputs[2])
    bu = n('ShaderNodeBump'); bu.inputs['Strength'].default_value = bump; bu.inputs['Distance'].default_value = .004; l(h.outputs[0], bu.inputs['Height']); l(bu.outputs[0], b.inputs['Normal']); return m
LEATHER = mat('Leather', (.060, .030, .015), (.150, .080, .040), (.235, .135, .072), 0, .72, 26, bump=.55, worn=(.36, .23, .13))
STRAP = mat('Strap', (.030, .016, .010), (.070, .038, .022), (.120, .068, .040), 0, .62, 34, bump=.4, worn=(.25, .15, .09))
WOOD = mat('Wood', (.075, .042, .022), (.205, .125, .068), (.33, .22, .13), 0, .80, 34, fibre=(1, 1, .10), bump=.6)
ASH = mat('Ash', (.13, .080, .045), (.30, .20, .115), (.44, .32, .20), 0, .70, 40, fibre=(1, 1, .08), bump=.35)
IRON = mat('Iron', (.030, .027, .027), (.075, .068, .066), (.135, .118, .108), 1, .52, 30, bump=.45, worn=(.42, .41, .40))
STEEL = mat('Steel', (.150, .148, .150), (.270, .268, .272), (.385, .385, .392), 1, .36, 22, bump=.22, worn=(.62, .62, .63))
RAW = mat('Raw', (.40, .39, .38), (.55, .54, .53), (.68, .67, .66), 1, .30, 60, bump=.5)   # metal freshly torn
GRIT = mat('Grit', (.17, .165, .155), (.25, .245, .235), (.33, .325, .31), 0, .88, 70, bump=.4, worn=(.42, .41, .39))
THREAD = mat('Thread', (.35, .28, .17), (.47, .39, .25), (.58, .49, .33), 0, .85, 60, bump=.2)


# ---------------------------------------------------------------- shapes
def obj(name, v, f, m, bevel=0.0, seg=2, M=None, sharp=38, smooth=True):
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f); me.validate(); ms = m if isinstance(m, list) else [m]
    for x in ms: me.materials.append(x)
    b = bmesh.new(); b.from_mesh(me); bmesh.ops.recalc_face_normals(b, faces=b.faces); b.to_mesh(me); b.free()
    o = bpy.data.objects.new(name, me); C.objects.link(o)
    if M: o.matrix_world = M
    if bevel: k = o.modifiers.new('b', 'BEVEL'); k.width = bevel; k.segments = seg; k.limit_method = 'ANGLE'; k.angle_limit = math.radians(35)
    if smooth: me.shade_smooth(); me.set_sharp_from_angle(angle=math.radians(sharp))
    return o
def loft(rings, close=True, caps=True):
    n = len(rings[0]); v = [p for r in rings for p in r]; f = []
    for a in range(len(rings) - 1):
        for k in range(n if close else n - 1): f.append((a * n + k, a * n + (k + 1) % n, (a + 1) * n + (k + 1) % n, (a + 1) * n + k))
    if caps: f += [tuple(range(n))[::-1], tuple((len(rings) - 1) * n + k for k in range(n))]
    return v, f
rect = lambda a, b, z, cx=0, cy=0: [(cx - a, cy - b, z), (cx + a, cy - b, z), (cx + a, cy + b, z), (cx - a, cy + b, z)]
def tube(name, pts, r, m, s=8, bevel=0.0, flat=1.0, M=None):
    """a bar along points; r: one radius, or one for each point"""
    pts = [V(p) for p in pts]; rs = r if isinstance(r, (list, tuple)) else [r] * len(pts); rings = []; up = V((0, 0, 1))
    for i, p in enumerate(pts):
        d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized(); u = d.cross(up if abs(d.z) < .95 else V((1, 0, 0))).normalized(); w = u.cross(d).normalized()
        rings.append([tuple(p + u * rs[i] * math.cos(TAU * k / s) + w * rs[i] * flat * math.sin(TAU * k / s)) for k in range(s)])
    return obj(name, *loft(rings), m, bevel, 1, M)
def rivet(p, r=.0045, M=None, m=IRON):
    s = 8; v, f = loft([[(r * a * math.cos(TAU * k / s), r * a * math.sin(TAU * k / s), r * h) for k in range(s)] for a, h in ((1, 0), (.9, .45), (.5, .75))]); return obj('rivet', v, f, m, M=(M or Matrix()) @ T(*p))
def join(name, objs):
    bpy.ops.object.select_all(action='DESELECT'); dg = bpy.context.evaluated_depsgraph_get(); new = []
    for o in objs:
        me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); me.transform(o.matrix_world); q = bpy.data.objects.new('p', me); C.objects.link(q); new.append(q)
    for o in objs: bpy.data.objects.remove(o)
    for q in new: q.select_set(True)
    bpy.context.view_layer.objects.active = new[0]; bpy.ops.object.join(); o = bpy.context.object; o.name = o.data.name = name; return o


def anvil():
    parts = []; s = 14  # the block: a piece of trunk with an iron band
    rr = [1 + .05 * math.sin(3 * TAU * k / s + 1) + random.uniform(-.02, .02) for k in range(s)]
    parts.append(obj('block', *loft([[(r * q * math.cos(TAU * k / s), r * q * math.sin(TAU * k / s), z) for k, q in enumerate(rr)] for r, z in ((.092, 0), (.090, .05), (.087, .10))]), WOOD, .004))
    parts.append(obj('band', *loft([[(r * q * math.cos(TAU * k / s), r * q * math.sin(TAU * k / s), z) for k, q in enumerate(rr)] for r, z in ((.0885, .062), (.0935, .062), (.0925, .082), (.0875, .082))], caps=False), IRON, .001, 1))
    z0 = .10; rings = [rect(a, b, z0 + z) for a, b, z in ((.062, .044, 0), (.062, .044, .016), (.036, .024, .032), (.034, .022, .050), (.060, .029, .072), (.066, .030, .080), (.066, .030, .106))]
    parts.append(obj('body', *loft(rings), IRON, .0035, 2))
    horn = []; s = 10
    for i in range(7):
        t = i / 6; x = .064 + .088 * t; r = .026 * (1 - t) ** .62 + .002; zc = z0 + .101 - r * .95 + .012 * t * t; horn.append([(x, r * math.cos(TAU * k / s), zc + r * .92 * math.sin(TAU * k / s)) for k in range(s)])
    parts.append(obj('horn', *loft(horn), IRON, 0, sharp=50))
    parts.append(obj('heel', *loft([rect(.030, .022, z0 + .082, -.080), rect(.032, .026, z0 + .1045, -.082)]), IRON, .003))
    parts += [rivet((x, y, z0 + .015), .006) for x in (-.05, .05) for y in (-.034, .034)]; return parts


def sheet():
    """the leather roll spread out, with its stitched border and its loops"""
    parts = []; A, B, X, Y = 30, 20, .40, .27; cy = .055; z = lambda x, y: .0025 + .006 * max(0, noise.noise(V((x * 5, y * 5, 3)))) + .010 * max(0, (abs(x) / X) ** 8) + .008 * max(0, ((y - cy) / Y)) ** 10
    fr = lambda i, j: ((i / A * 2 - 1) * X * (1 + .012 * math.sin(j * 1.3)), cy + (j / B * 2 - 1) * Y * (1 + .015 * math.sin(i * .9)))
    top = [(*p, z(*p) + .0045) for p in (fr(i, j) for j in range(B + 1) for i in range(A + 1))]; low = [(x, y, q - .0045) for x, y, q in top]; N = len(top); k = lambda i, j: j * (A + 1) + i; f = []
    for j in range(B):
        for i in range(A): f += [(k(i, j), k(i + 1, j), k(i + 1, j + 1), k(i, j + 1)), tuple(N + q for q in (k(i, j), k(i, j + 1), k(i + 1, j + 1), k(i + 1, j)))]
    edge = [k(i, 0) for i in range(A)] + [k(A, j) for j in range(B)] + [k(i, B) for i in range(A, 0, -1)] + [k(0, j) for j in range(B, 0, -1)]
    f += [(edge[i], edge[(i + 1) % len(edge)], N + edge[(i + 1) % len(edge)], N + edge[i]) for i in range(len(edge))]; parts.append(obj('sheet', top + low, f, LEATHER, sharp=60))
    def dash(x, y, a): return obj('thread', *loft([rect(.0065, .0011, -.001), rect(.0055, .0008, .0016)]), THREAD, M=T(x, y, z(x, y) + .005) @ Rz(a))
    for i in range(30):
        x = (i + .5) / 30 * 2 * X - X
        for y in (cy - Y + .014, cy + Y - .014): parts.append(dash(x * .955, y, 0))
    for i in range(20):
        y = cy + ((i + .5) / 20 * 2 - 1) * Y * .93
        for x in (-X + .014, X - .014): parts.append(dash(x, y, 90))
    # a strap across, that holds the tools
    P = [(.115, .0), (.150, .012), (.170, .017), (.190, .012), (.215, .002), (.240, .012), (.258, .016), (.276, .012), (.300, .002), (.322, .010), (.335, .012), (.348, .010), (.372, 0)]
    for y in (.17,): parts.append(obj('strap', *loft([[(x, y - .014, h + .012), (x, y + .014, h + .012), (x, y + .014, h + .009), (x, y - .014, h + .009)] for x, h in P]), STRAP, .0008, 1))
    parts += [rivet((x, .17, .013), .004) for x in (.119, .215, .300, .368)]
    for y in (-.10, .13):  # the two straps that close the roll
        parts.append(obj('tie', *loft([[(x, y - .009, h), (x, y + .009, h), (x, y + .009, h - .003), (x, y - .009, h - .003)] for x, h in ((-.36, .016), (-.40, .020), (-.44, .010), (-.485, .004), (-.52, .004))]), STRAP, .0008, 1)); parts.append(rivet((-.37, y, .017), .0045))
    return parts


def tools():
    parts = []; h = .018
    for s in (1, -1):  # tongs: two bars that cross
        parts.append(tube('tongs', [(.17 + s * .020, .035, h), (.17 + s * .017, .10, h), (.17 + s * .011, .17, h), (.17 + s * .003, .215, h + s * .002), (.17 - s * .010, .235, h + s * .002), (.17 - s * .014, .255, h), (.17 - s * .006, .285, h), (.17 - s * .003, .30, h)],
                          [.0045, .005, .0055, .008, .0075, .006, .0055, .004], IRON, 8, flat=.75))
    parts.append(rivet((.17, .222, h + .006), .006))
    parts.append(obj('file', *loft([[(.258 + a, y, h + b) for a, b in ((-w, -.0025), (w, -.0025), (w, .0025), (-w, .0025))] for y, w in ((.12, .0085), (.25, .0085), (.285, .0055), (.292, .002))]), STEEL, .0006, 1))
    parts.append(tube('handle', [(.258, .015, h), (.258, .03, h), (.258, .07, h), (.258, .11, h), (.258, .125, h)], [.007, .0115, .0095, .010, .007], ASH, 10))
    for x, w in ((.322, .0065), (.347, .005)):
        parts.append(tube('punch', [(x, .09, h), (x, .096, h), (x, .20, h), (x, .235, h)], [w, w * 1.15, w, w * .35], STEEL if w > .006 else IRON, 8))
    s, v = 14, []  # a purse of rivets
    for r, zz in ((.030, .006), (.040, .014), (.041, .028), (.030, .044), (.013, .054), (.011, .058), (.019, .068)): v.append([(-.27 + r * (1 + .07 * math.sin(5 * TAU * k / s)) * math.cos(TAU * k / s), .20 + r * (1 + .07 * math.sin(5 * TAU * k / s)) * math.sin(TAU * k / s), zz) for k in range(s)])
    parts.append(obj('purse', *loft(v), LEATHER, sharp=70)); parts.append(tube('cord', [(-.27 + .0135 * math.cos(TAU * k / 12), .20 + .0135 * math.sin(TAU * k / 12), .056) for k in range(13)], .0022, THREAD, 6))
    for i in range(11):
        a, d = random.uniform(0, TAU), random.uniform(.055, .095); parts.append(rivet((-.27 + d * math.cos(a), .20 + d * math.sin(a) * .8 - .02, .010), .0052, m=random.choice((IRON, STEEL))))
    for x, y, a in ((-.20, -.09, 20), (-.17, -.12, 75), (-.255, -.10, -35)):  # shards already beaten off
        parts.append(torn(.045, .032, 3, T(x, y, .011) @ Rz(a), .8, seed=x))
    return parts


def torn(w, d, n, M, curve, seed=0.0, dents=0.0, m=STEEL):
    """a bent plate, w x d, its far side torn; the tear shows raw metal"""
    A, B = 6 * n, 4 * n; t = .0032; top = []; R = w / max(curve, .05)
    for j in range(B + 1):
        for i in range(A + 1):
            x = (i / A - .5) * w; far = d * (.5 - .34 * abs(noise.noise(V((x * 38 / (n ** .5), seed * 9, 1)))) - .12 * abs(noise.noise(V((x * 150 / n ** .5, seed, 5))))); y = -d / 2 + (far + d / 2) * j / B
            a = x / R; z = R * math.cos(a) - R + dents * -abs(noise.noise(V((x * 14, y * 14, seed)))) * .02 + (.012 * dents * max(0, j / B - .8) * math.sin(x * 90)); top.append((R * math.sin(a), y, z))
    N = len(top); k = lambda i, j: j * (A + 1) + i; v = top + [(x, y, z - t) for x, y, z in top]; f = []
    for j in range(B):
        for i in range(A): f += [(k(i, j), k(i + 1, j), k(i + 1, j + 1), k(i, j + 1)), tuple(N + q for q in (k(i, j), k(i, j + 1), k(i + 1, j + 1), k(i + 1, j)))]
    raw = len(f); f += [(k(i, B), k(i + 1, B), N + k(i + 1, B), N + k(i, B)) for i in range(A)]; end = len(f)
    f += [(k(i, 0), N + k(i, 0), N + k(i + 1, 0), k(i + 1, 0)) for i in range(A)] + [q for j in range(B) for q in ((k(0, j), k(0, j + 1), N + k(0, j + 1), N + k(0, j)), (k(A, j), N + k(A, j), N + k(A, j + 1), k(A, j + 1)))]
    o = obj('plate', v, f, [m, RAW], M=M, sharp=50)
    for p in o.data.polygons:
        c = p.center
        if abs(p.normal.z) < .6 and c.y > -d * .3 and abs(c.x) < R * math.sin(w / 2 / R) * .97: p.material_index = 1
    return o


def hammer():
    """the hand holds it at the origin; Z towards the head, Y the way it strikes"""
    parts = [obj('shaft', *loft([[(a * math.cos(TAU * k / 10), b * math.sin(TAU * k / 10), z) for k in range(10)] for a, b, z in ((.009, .012, -.070), (.0115, .0155, -.064), (.0100, .0140, -.02), (.0095, .0130, .03), (.0080, .0110, .10), (.0085, .0115, .155), (.0085, .0115, .196), (.0080, .0105, .199))]), ASH, 0, sharp=50)]
    oct_ = lambda r, y, q=1: [(r * math.cos(TAU * (k + .5) / 8), y, .175 + r * q * math.sin(TAU * (k + .5) / 8)) for k in range(8)]
    parts.append(obj('head', *loft([oct_(.0165, .060), oct_(.0185, .056), oct_(.0180, .040), oct_(.0135, .032), oct_(.0170, .016), oct_(.0175, -.014), oct_(.0140, -.026), oct_(.0145, -.034, .8), oct_(.0135, -.052, .35), oct_(.0130, -.058, .16)]), IRON, .0012, 1))
    parts += [obj('grip', *loft([[(1.13 * a * math.cos(TAU * k / 10), 1.13 * b * math.sin(TAU * k / 10), z) for k in range(10)] for a, b, z in ((.0108, .0148, -.045), (.0102, .0142, -.012), (.0100, .0138, .022))]), STRAP, 0, sharp=60)]; return parts


def shield():
    """a round shield of planks, a quarter of it broken away; its middle on the anvil, face up"""
    parts = []; R = .25; gap = lambda x: .5 + .5 * math.sin(x * 71) * .6 + .25 * math.sin(x * 190); t = .012
    for i in range(7):
        x0, x1 = -R + i * 2 * R / 7 + .0012, -R + (i + 1) * 2 * R / 7 - .0012; S = 5; up, dn = [], []
        for k in range(S + 1):
            x = x0 + (x1 - x0) * k / S; e = math.sqrt(max(R * R - x * x, 1e-5)); far = e if x < -.02 else min(e, .02 + .055 * gap(x) + (x < .05) * .03); up.append((x, far)); dn.append((x, -e))
        c = dn + up[::-1]; n = len(c); dz = random.uniform(-.001, .001); v = [(x, y, dz) for x, y in c] + [(x, y, dz + t) for x, y in c]; f = [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(k, (k + 1) % n, n + (k + 1) % n, n + k) for k in range(n)]
        o = obj('plank', v, f, WOOD, .0015, 1); o.data.transform(Rx(90)); o.data.transform(Matrix()); o.matrix_world = Rx(-90); parts.append(o)  # the grain runs along Z of the object
    def arc(a0, a1, r0, r1, z0, z1, n, m=IRON): return obj('rim', *loft([[(r * math.cos(a), r * math.sin(a), z) for r, z in ((r0, z0), (r1, z0), (r1, z1), (r0, z1))] for a in (a0 + (a1 - a0) * i / n for i in range(n + 1))]), m, .001, 1)
    parts.append(arc(math.radians(97), math.radians(357), R - .014, R + .004, -.003, t + .003, 30))
    s = 14; parts.append(obj('boss', *loft([[(r * math.cos(TAU * k / s) - .02, r * math.sin(TAU * k / s) - .03, z) for k in range(s)] for r, z in ((.070, t), (.070, t + .003), (.050, t + .005), (.046, t + .018), (.030, t + .030), (.010, t + .035))]), STEEL, .0008, 1))
    parts += [rivet((-.02 + .061 * math.cos(TAU * k / 6), -.03 + .061 * math.sin(TAU * k / 6), t + .003), .005) for k in range(6)]
    parts += [rivet(((R - .005) * math.cos(a), (R - .005) * math.sin(a), t + .003), .005) for a in (math.radians(100 + 32 * k) for k in range(8))]
    for y in (-.135,): parts.append(obj('bar', *loft([rect(.0, .0, 0)] if 0 else [[(x, y - .013, z) for z in (t, t + .003)] + [(x, y + .013, z) for z in (t + .003, t)] for x in (-.205, -.07, .07, .205)]), IRON, .0008, 1))
    return parts


def blade():
    """a sword, its middle on the anvil, along X; the point has snapped off and lies against the break"""
    parts = []; L = .60; W = .024; H = .0042
    def part(x0, x1, n, cut0, cut1):
        rings = []
        for i in range(n + 1):
            x = x0 + (x1 - x0) * i / n; w = W * (1 - .28 * (x + .20) / L) * (1 if x < .36 else max(.03, 1 - ((x - .36) / .075) ** 1.7)); q = [(-1, 0), (-.42, 1), (.42, 1), (1, 0), (.42, -1), (-.42, -1)]
            nick = lambda s: 1 - (.34 * max(0, noise.noise(V((x * 60, s * 5, 2))) - .16))
            c = cut0 if i == 0 else cut1 if i == n else 0; rings.append([(x + c * .010 * (.5 + noise.noise(V((a * 3, b, 4)))) * (1 + a), a * w * (nick(a) if abs(a) == 1 else 1), b * H) for a, b in q])
        return obj('blade', *loft(rings), STEEL, 0, sharp=12)
    parts.append(part(-.20, .13, 44, 0, 1)); q = part(.137, .435, 40, 1, 0); q.matrix_world = T(.002, .004, -.0005) @ Rz(2.2); parts.append(q)
    parts.append(obj('guard', *loft([[(-.206 + a, y, b) for a, b in ((-w, -w), (w, -w), (w, w), (-w, w))] for y, w in ((-.085, .0065), (-.078, .0085), (-.02, .0075), (0, .0095), (.02, .0075), (.078, .0085), (.085, .0065))]), IRON, .0015, 1))
    parts.append(tube('grip', [(-.21, 0, 0), (-.25, 0, 0), (-.29, 0, 0), (-.315, 0, 0)], [.0125, .0140, .0130, .0115], STRAP, 10, flat=.8)); s = 12
    parts.append(obj('pommel', *loft([[(-.332 + x, r * math.cos(TAU * k / s), r * .8 * math.sin(TAU * k / s)) for k in range(s)] for x, r in ((.018, .011), (.012, .019), (-.004, .022), (-.016, .016), (-.020, .007))]), IRON, 0, sharp=60)); return parts


def hide():
    """a torn piece of leather, half of the tear already laced; it hangs over the anvil"""
    parts = []; A, B = 22, 16; w, d = .30, .22
    def z(x, y): return -.9 * max(0, abs(x) - .055) ** 1.35 - 1.1 * max(0, abs(y) - .024) ** 1.25 + .004 * noise.noise(V((x * 22, y * 22, 7)))
    for side in (-1, 1):  # two flaps: the tear runs along X, shut on the left, open on the right
        top = []
        for j in range(B // 2 + 1):
            for i in range(A + 1):
                x = (i / A - .5) * w * (1 + .05 * noise.noise(V((j * .5, side, 0)))); gap = .0015 + .020 * max(0, (x + .01) / (w / 2)) ** .8 + .004 * noise.noise(V((x * 60, side * 3, 2))) * (x > 0); y = side * (gap + (d / 2 * (1 + .10 * noise.noise(V((x * 12, side * 5, 1)))) - gap) * j / (B // 2)); top.append((x, y, z(x, y) + .006))
        N = len(top); k = lambda i, j: j * (A + 1) + i; f = []
        for j in range(B // 2):
            for i in range(A): f.append((k(i, j), k(i + 1, j), k(i + 1, j + 1), k(i, j + 1)))
        o = obj('flap', top, f, LEATHER, sharp=70); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .004; m.offset = 0; parts.append(o)
    for i in range(7):  # the lacing
        x = -.125 + i * .020; q = lambda y, h=0: (x + (.006 if y > 0 else -.006), y, z(x, y) + .009 + h); parts.append(tube('lace', [q(-.013, -.003), q(-.011, .001), q(-.004, .0022), q(.004, .0022), q(.011, .001), q(.013, -.003)], .0021, THREAD, 6))
    parts.append(tube('end', [(.001, .013, z(0, .013) + .008), (.012, .020, z(0, .02) + .013), (.030, .030, z(.03, .03) + .010), (.038, .050, z(.04, .05) + .010), (.034, .075, z(.03, .075) + .010)], .0021, THREAD, 6)); return parts


def awl():
    """in the hand: the grip at the origin, its point along -Y (it goes down when the fist does)"""
    s = 10; a = obj('wood', *loft([[(r * math.cos(TAU * k / s), y, r * math.sin(TAU * k / s)) for k in range(s)] for y, r in ((.040, .006), (.036, .012), (.020, .0145), (-.005, .0115), (-.028, .0095), (-.034, .0075))]), ASH, 0, sharp=50)
    b = obj('iron', *loft([[(r * math.cos(TAU * k / 8), y, r * math.sin(TAU * k / 8)) for k in range(8)] for y, r in ((-.030, .0080), (-.040, .0065), (-.043, .0026), (-.075, .0021), (-.094, .0005))]), STEEL, 0, sharp=40); return [a, b]


def stone():
    """in the hand: a whetstone, its rubbing face at Z = 0, downwards; long along X, hollowed by use"""
    rings = []
    for i in range(9):
        x = -.075 + .15 * i / 8; h = .003 * (1 - (x / .075) ** 2); e = .7 + .3 * min(1, (.075 - abs(x)) / .012); rings.append([(x, a * .021 * e, b) for a, b in ((-1, .004), (-.85, h), (.85, h), (1, .004), (1, .018), (.8, .023 * e), (-.8, .023 * e), (-1, .018))])
    return [obj('stone', *loft(rings), GRIT, .0012, 1, sharp=40)]


def roll():
    """the kit closed: what one carries"""
    parts = []; s = 40; r0, r1, Lx = .035, .092, .19; ring = lambda x, k: (x + .004 * math.sin(k * .7), (r0 + (r1 - r0) * k / (3 * s)) * math.cos(TAU * k / s), (r0 + (r1 - r0) * k / (3 * s)) * math.sin(TAU * k / s) * .86)
    n = 3 * s + 1; th = .006; v = []; f = []
    for x in (-Lx, -Lx * .33, Lx * .33, Lx): v += [ring(x, k) for k in range(n)]
    for a in range(3):
        for k in range(n - 1): f.append((a * n + k, a * n + k + 1, (a + 1) * n + k + 1, (a + 1) * n + k))
    o = obj('roll', v, f, LEATHER, sharp=70); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .008; m.offset = -1; parts.append(o)
    for x in (-.10, .10):
        parts.append(obj('belt', *loft([[(x + a, (b * .0965) * math.cos(TAU * k / 28), (b * .0965) * .87 * math.sin(TAU * k / 28)) for a, b in ((-.012, 1), (.012, 1), (.012, .955), (-.012, .955))] for k in range(29)]), STRAP, .0008, 1))
        parts.append(obj('buckle', *loft([[(x + a * u, .097 * math.cos(q) , .097 * .87 * math.sin(q)) for a, u in ((-1, .017), (1, .017))] for q in (1.15, 1.45)], close=False, caps=False), IRON)); parts[-1].modifiers.new('s', 'SOLIDIFY').thickness = .006
    h = join('h', smith()); h.matrix_world = T(.115, 0, .004) @ Ry(90) @ Rz(90); parts.append(h)   # the head sticks out
    parts.append(tube('tong', [(-.16, .018, .012), (-.235, .022, .014), (-.25, .023, .014)], [.005, .005, .004], IRON)); parts.append(tube('tong2', [(-.16, -.012, .010), (-.225, -.018, .012), (-.24, -.019, .012)], [.005, .005, .004], IRON)); return parts


def big(parts, s, at=(0, 0, 0)):
    """0.35.1: first made for a pocket: the anvil 21 cm high with its block, a toy before the one who kneels"""
    M = T(*at) @ Matrix.Scale(s, 4) @ T(*(-x for x in at))
    for o in parts: o.matrix_world = M @ o.matrix_world
    bpy.context.view_layer.update(); return parts
def smith(): h = hammer(); big([o for o in h if o.name.startswith('head')], 1.3, (0, 0, .175)); return h
KIT = join('Kit', big(anvil(), 1.5) + big(sheet() + tools(), 1.25)); HAM = join('Hammer', smith()); PLA = join('Plate', big([torn(.24, .17, 3, T(0, .0, .015), 1.15, .4, .8)] + [rivet((x, -.072, math.cos(x * 4.8) * .208 - .208 + .012), .005) for x in (-.09, -.045, 0, .045, .09)], 1.35))
SHI, BLA, ROL = join('Shield', big(shield(), 1.2)), join('Blade', blade()), join('Roll', big(roll(), 1.2)); HID, AWL, STO = join('Hide', big(hide(), 1.3)), join('Awl', awl()), join('Whetstone', stone()); ALL = [KIT, HAM, PLA, SHI, BLA, ROL, HID, AWL, STO]
for o in ALL:
    b = bmesh.new(); b.from_mesh(o.data); bmesh.ops.triangulate(b, faces=b.faces); bmesh.ops.dissolve_degenerate(b, dist=1e-5, edges=b.edges); b.to_mesh(b and o.data); b.free()
    P = [v.co for v in o.data.vertices]; print('PIECE', o.name, len(o.data.polygons), 'triangles', [round(min(p[i] for p in P), 3) for i in range(3)], [round(max(p[i] for p in P), 3) for i in range(3)])

# ---------------------------------------------------------------- views: laid out as in game
S = bpy.context.scene; S.render.engine = 'CYCLES'; S.cycles.device = 'CPU'; S.cycles.samples = 24 if QUICK else 48; S.cycles.use_denoising = True; S.render.threads_mode = 'FIXED'; S.render.threads = 12
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.32, .36, .42, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .8
su = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); C.objects.link(su); su.data.energy = 3.2; su.data.angle = .08; su.rotation_euler = (.75, .25, .6)
g = obj('floor', [(-3, -3, -.001), (3, -3, -.001), (3, 3, -.001), (-3, 3, -.001)], [(0, 1, 2, 3)], mat('Floor', (.09, .08, .065), (.14, .125, .10), (.19, .17, .14), 0, .9, 9))
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); C.objects.link(cam); S.camera = cam; cam.data.lens = 50
def shot(name, at, d, dist, size=(760, 520)):
    at = V(at); cam.location = at + V(d).normalized() * dist; cam.rotation_euler = (at - cam.location).to_track_quat('-Z', 'Y').to_euler(); S.render.resolution_x, S.render.resolution_y = size; S.render.filepath = os.path.join(OUT, name + '.png'); bpy.ops.render.render(write_still=True)
def show(on, place={}):
    for o in ALL: o.hide_render = o not in on; o.matrix_world = place.get(o, Matrix())
TOP = .30975; VIEWS = {
    'v_kit': ([KIT, PLA, HAM], {PLA: T(0, 0, TOP) @ Rz(-90), HAM: T(.22, -.10, .024) @ Rx(-90) @ Rz(90)}, (0, .04, .08), (-.45, -1, .85), 1.35, (760, 520)),
    'v_shield': ([KIT, SHI, HAM], {SHI: T(-.04, 0, TOP + .003), HAM: T(.22, -.10, .024) @ Rx(-90) @ Rz(90)}, (0, .04, .12), (.6, -1, .8), 1.45, (760, 520)),
    'v_hide': ([KIT, HID, AWL], {HID: T(0, 0, TOP), AWL: T(-.02, .0, TOP + .10) @ Rx(65)}, (0, .02, .14), (.35, -1, .9), .95, (760, 520)),
    'v_hand': ([HAM, AWL, STO], {HAM: T(-.12, 0, .08), AWL: T(.03, 0, .12) @ Rx(90), STO: T(.17, 0, .03) @ Rx(20)}, (.02, 0, .11), (.4, -1, .5), .85, (760, 520))}
if QUICK:
    for n, (on, at, look, d, dist, size) in VIEWS.items(): show(on, at); shot(n, look, d, dist, size)
show(ALL); bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'kit.blend'))
