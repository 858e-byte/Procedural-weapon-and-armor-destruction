r"""0.35.0: kneeling at the repair kit, our own clips (22/12), with the solver of another project (read only):
  blender -b --factory-startup --python gestures.py -- <hammer|awl|stone> <out folder> <pictures prefix> <kit.blend> [quick|probe]
The loop is 6 s; going down and up are the game's own kneel, blended into it. The kit's foot is at KIT in front of the one who kneels.
SPDX-License-Identifier: GPL-3.0-or-later"""
import os, sys
a_ = sys.argv[sys.argv.index('--') + 1:]; import bpy
from mathutils import Quaternion
HERE = r'C:\skyrim-dev\other-project\studio\tests'; sys.path.insert(0, HERE); __file__ = os.path.join(HERE, 'x.py')
exec(compile(open(os.path.join(HERE, 'make_garden2.py'), encoding='utf-8').read().split('# ---------------------------------------------------------------- watering')[0], 'g', 'exec'))
MODE, OUT_, PRE, BLEND = a_[0], os.path.abspath(a_[1]), os.path.abspath(a_[2]), os.path.abspath(a_[3]); QUICK_, PROBE = 'quick' in a_, 'probe' in a_
WK = os.path.join(os.path.dirname(PRE), 'work_' + MODE + '_' + os.path.basename(PRE)); os.makedirs(WK, exist_ok=True)  # each gesture its own work folder: they can run together
def work_at(*p): f = os.path.join(WK, *p); os.makedirs(os.path.dirname(f), exist_ok=True); return f
props._work = work_at; P = dict(studio.paths(), work=WK)
N = 181; K = 70.0; KIT = V((4.0, 46.0, 0.0)); TOP = KIT + V((0, 0, .30975 * K))
d = Duo(N, (0.0, 400.0), 180.0); m = d.m; k0 = pose.Pose(m, game_pose(m, 'idlekneelidle')); b0 = standing(m, 'male'); a0 = standing(m, 'male')
if PROBE:
    for n in ('NPC COM', 'NPC Head [', 'NPC R UpperArm', 'NPC L UpperArm', 'NPC R Hand [', 'NPC L Hand [', 'NPC R Calf', 'NPC L Calf', 'NPC R Foot', 'NPC L Foot', 'NPC R Toe0', 'NPC L Toe0'): print('PROBE', n, [round(x, 1) for x in k0.where(n)])
COLS = dict(Leather=(.16, .085, .045, 1), Strap=(.07, .04, .025, 1), Wood=(.28, .17, .09, 1), Ash=(.42, .29, .17, 1), Iron=(.13, .12, .12, 1), Steel=(.42, .42, .43, 1), Raw=(.6, .6, .6, 1), Grit=(.33, .32, .30, 1), Thread=(.6, .5, .35, 1))
def bring(name, M=None):
    """a model of the kit, in game units, in pieces of one colour"""
    with bpy.data.libraries.load(BLEND) as (src, dst): dst.objects = [name]
    o = dst.objects[0]; bpy.context.scene.collection.objects.link(o); o.matrix_world = Matrix(); o.data.transform(Matrix.Scale(K, 4)); bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
    if len(o.data.materials) > 1: bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.separate(type='MATERIAL'); bpy.ops.object.mode_set(mode='OBJECT')
    ms = [x for x in bpy.context.selected_objects if x.type == 'MESH']
    for x in ms:
        x.color = COLS.get(x.data.materials[x.data.polygons[0].material_index].name.split('.')[0], (.5, .5, .5, 1)); x.rotation_mode = 'QUATERNION'; x.hide_render = False
        if M is not None: x.location, x.rotation_quaternion = M.to_translation(), M.to_quaternion()
    return ms
E = lambda x: x * x * (3 - 2 * x)
def swing(f, blows, up=.62):
    """0 on the work, 1 at the top: a slower way up, a fast fall, a small rebound; blows: [(frame, height)] on the loop"""
    n = N - 1; g = (f - 1) % n; bs = sorted((b % n, h) for b, h in blows); prev = max([b for b in bs if b[0] <= g], default=(bs[-1][0] - n, bs[-1][1])); nxt = min([b for b in bs if b[0] > g], default=(bs[0][0] + n, bs[0][1]))
    L = nxt[0] - prev[0]; t = (g - prev[0]); h = nxt[1]; fall = 6.0; rise = min(L - fall - 1, 15.0); start = L - fall - rise
    if t >= L - fall: x = (t - (L - fall)) / fall; return h * (1 - x ** 2.1)
    if t >= start: return max(.06 * math.exp(-start / 4), 0) + (h - .0) * E((t - start) / rise) if t > start else .06
    return .10 * math.sin(math.pi * min(1, t / 5)) * h + .10 * E(min(1, t / max(start, 1)))
def tool_of(P, z, y):
    z = V(z).normalized(); y = V(y); y = (y - z * y.dot(z)).normalized(); x = y.cross(z); M = Matrix((x, y, z)).transposed().to_4x4(); M.translation = P; return M
def fist(M, tilt):
    """the right hand on a shaft along the tool's Z (the thumb's side), its fingers towards the tool's Y, the shaft across the palm by tilt degrees"""
    a = math.radians(tilt); z, y = M.col[2].to_3d(), M.col[1].to_3d(); f = y * math.cos(a) + z * math.sin(a); t = z * math.cos(a) - y * math.sin(a); return f, t.cross(f)

if MODE == 'hammer':
    BL = [(12, .8), (34, 1.0), (56, 1.0), (78, .95), (90, .28), (128, .8), (150, 1.0), (172, 1.0)]; HIT = TOP + V((2.2, 0, 1.9)); TILT = 34.0
    def tool(f):
        s = swing(f, BL); shift = .5 * math.sin(TWO * (f - 1) / (N - 1) * 2); az = V((-.42, .90, 0)).normalized(); ph = math.radians(-4 + 82 * s); side = V((0, 0, 1)); z = az * math.cos(ph) + side * math.sin(ph); y = -side * math.cos(ph) + az * math.sin(ph)
        g = HIT + V((shift * .6, shift, 0)) - az * 12.25 + V((0, 0, 5.4)) + V((10.0, .5, 12.0)) * s; return tool_of(g, z, y)
    push = lambda f: W(92, 100, 112, 122, f)
    def left(f):  # the hand holds the plate by its near edge on the left; between two series it turns it
        u = push(f); return d.hand('A', 'L', TOP + V((-7.6 - 1.2 * u, -5.0 + 1.5 * u, 2.4 + .8 * u)), V((.55, .74, -.40)), V((.12, -.25, -1)), depth=DP)
    def work(f): u = push(f); return Matrix.Translation(TOP + V((-.4 * u, 0, .5 * u))) @ Rz(-90 + 7 * math.sin(math.pi * u) * 1.0)
    THING, WORK, FING = 'Hammer', 'Plate', dict(joints=(50, 58, 36), thumb=(14, 24, 20))
elif MODE == 'awl':
    P1, P2 = V((-1.4, .1, 1.1)), V((.8, .1, 1.1)); TILT = 0.0
    # the point goes in, turns, comes out; then the thread is drawn far out to the right, twice
    KEY = [(1, V((3.5, -3.0, 7.0))), (16, P1 + V((.6, -.4, 5.0))), (24, P1 + V((0, 0, .2))), (34, P1 + V((0, 0, -.8))), (42, P1 + V((.4, -.4, 4.0))), (54, V((4.0, -2.0, 6.0))), (72, V((17.0, -8.0, 14.5))), (80, V((17.6, -8.4, 14.8))), (92, V((3.5, -2.5, 6.5))),
           (104, P2 + V((.6, -.4, 5.0))), (112, P2 + V((0, 0, .2))), (122, P2 + V((0, 0, -.8))), (130, P2 + V((.4, -.4, 4.0))), (142, V((4.4, -2.0, 6.0))), (160, V((18.0, -8.5, 15.5))), (167, V((18.4, -8.8, 15.7))), (181, V((3.5, -3.0, 7.0)))]
    def way(f):
        i = max(k for k in range(len(KEY) - 1) if KEY[k][0] <= f) if f < N else len(KEY) - 2; (f0, p), (f1, q) = KEY[i], KEY[i + 1]; return p.lerp(q, E((f - f0) / (f1 - f0)))
    def grip(f):
        tip_ = TOP + way(f); far = max(0, min(1, (way(f).x - 4) / 14)); tw = 22 * math.sin(TWO * (f - 24) / 10) * W(24, 27, 31, 34, f) + 22 * math.sin(TWO * (f - 112) / 10) * W(112, 115, 119, 122, f)
        up = (V((.18, -.30, 1)).normalized().lerp(V((.55, -.55, .55)).normalized(), far)).normalized(); fw = Quaternion(up, math.radians(tw)) @ V((-.55, .84, 0)); return tool_of(tip_ + up * .094 * K, up, fw)
    tool = lambda f: grip(f) @ Rx(90)  # its model points along -Y
    def left(f):
        u = .5 * (W(56, 70, 82, 92, f) + W(144, 158, 168, 180, f)); return d.hand('A', 'L', TOP + V((-7.0 - 1.0 * u, -4.2, .5 + 1.0 * u)), V((.62, .70, -.42)), V((.05, -.28, -1)), depth=DP)
    def work(f): return Matrix.Translation(TOP)
    THING, WORK, FING = 'Awl', 'Hide', dict(joints=(48, 56, 34), thumb=(10, 20, 16))
else:
    TILT = 0.0; ST = 4  # long even strokes along the edge, away then back, the blade held still
    def slide(f):
        g = (f - 1) / (N - 1) * ST; k = g % 1; go = E(min(1, k / .46)); back = E(max(0, (k - .54) / .46)); return go - back, (max(0, math.sin(math.pi * max(0, (k - .5) / .5))))
    def tool(f):
        s, up = slide(f); p = TOP + V((-2.0 + 17.0 * s, -1.1 + 1.2 * s, .95 + 1.5 * up)); q = Matrix.Translation(p) @ Rz(-14) @ Rx(18 - 6 * up); return q
    def left(f): return d.hand('A', 'L', TOP + V((-13.0, -.4, 1.0)), V((.45, .88, -.22)), V((.02, -.16, -1)), depth=DP)
    def work(f): return Matrix.Translation(TOP + V((-1.4, 0, .3)))
    THING, WORK, FING = 'Whetstone', 'Blade', dict(joints=(12, 16, 12), thumb=(4, 8, 8))

# 0.35.2: the same gesture with another thing on the anvil, to look at it (Kit.cpp LayOut puts them there): show=Shield, show=Blade
SHOW = next((x[5:] for x in a_ if x.startswith('show=')), '')
if SHOW: WORK = SHOW; at_ = {'Shield': Matrix.Translation(TOP + V((2.2, 7.0, .2))) @ Rz(-94), 'Blade': Matrix.Translation(TOP + V((-6.3, 0, .3)))}[SHOW]; work = lambda f: at_

# 0.35.4: real=<part of a name>,<lay.bin>,<lay.tsv>: a shield or blade of the game, laid as src\\KitLay.h says (tools\\kit_test writes the tsv)
REAL = next((x[5:].split(',') for x in a_ if x.startswith('real=')), None)
def real_():
    import struct, numpy as np
    pose_ = {l.split('\t')[0]: [float(x) for x in l.split('\t')[2:]] for l in open(REAL[2])}; h = open(REAL[1], 'rb')
    while b := h.read(16):
        _, n, v, f = struct.unpack('<4i', b); name = h.read(n).decode(); P_ = np.frombuffer(h.read(12 * v), np.float32).reshape(-1, 3); F_ = np.frombuffer(h.read(12 * f), np.int32).reshape(-1, 3)
        if REAL[0] in name:
            q = pose_[name]; M = Matrix([q[0:3] + [q[9]], q[3:6] + [q[10]], q[6:9] + [q[11]], [0, 0, 0, 1]]); me = bpy.data.meshes.new('real'); me.from_pydata(P_.tolist(), [], F_.tolist()); o = bpy.data.objects.new('real', me)
            bpy.context.scene.collection.objects.link(o); o.color = (.33, .36, .42, 1); o.rotation_mode = 'QUATERNION'; o.hide_render = False; return [o], Matrix.Translation(TOP) @ M
    raise SystemExit('no ' + REAL[0])

def base(f):
    u = (f - 1) / float(N - 1); p = k0.copy(); M = tool(f); g = M.to_translation() - TOP
    if MODE == 'hammer': s = swing(f, BL); le, tw = 13.0 - 4.0 * s, -7.0 * s + 3
    elif MODE == 'awl': far = max(0, min(1, (g.x - 5) / 14)); le, tw = 17.0 - 7.0 * far, -10.0 * far + 3
    else: s = slide(f)[0]; le, tw = 15.0 + 2.5 * s, 3.0 - 6.0 * s
    tip(m, p, 5.5); lean(p, le); p.turn('NPC Spine2', (0, 0, 1), tw); d.live('A', p, u, 61, .45, seated=True)
    p.look2(TOP + V((0, 14, 4)), TOP + V((0, 14, 4)), 0.0, yaw_max=25, pitch_max=40); d.head(p, u, 61, .5); return p, b0.copy()
ba = lambda f: base(f)[0]
def right(f):
    M = tool(f)
    if MODE == 'stone': s = slide(f)[0]; return d.hand('A', 'R', M @ V((0, -.6, .021 * K)), V((-.55 + .30 * s, .82, -.26)), V((0, -.30, -1)), depth=DP)
    fg, pn = fist(grip(f) if MODE == 'awl' else M, TILT); return d.hand('A', 'R', M.to_translation() + pn * .55, fg, pn, depth=DP)
STEP = 2 if MODE == 'hammer' else 3; fs = sorted(set(list(range(1, N, STEP)) + ([b + 1 for b, _ in BL] if MODE == 'hammer' else [])))
r0, l0 = right(1), left(1); KR = d.keys('A', 'R', ba, [(f, r0 if f == 1 else right(f)) for f in fs] + [(N, r0)], V((.85, -.45, -.10)))
KL = d.keys('A', 'L', ba, [(f, l0 if f == 1 else left(f)) for f in range(1, N, 6)] + [(N, l0)], V((-.85, -.40, -.05)))
def frame(f):
    p, q = base(f); d.arm(KL, p, f); d.arm(KR, p, f); p.fingers('R', **FING); p.fingers('L', joints=(10, 14, 10), thumb=(4, 6, 6)); put(p, 'AnimObjectR', tool(f)); return p, q
d.run(frame); props.remove(d.A)
if not (QUICK_ or PROBE):
    os.makedirs(OUT_, exist_ok=True); B = rig.havok_frames(m, d.A, 1, N); n_ = len(m.names)
    def between(x, y, t):
        o = []
        for (ta, qa), (tb, qb) in zip(x, y):
            A, Q = Quaternion((qa[3], qa[0], qa[1], qa[2])), Quaternion((qb[3], qb[0], qb[1], qb[2]))
            if A.dot(Q) < 0: Q.negate()
            s = A.slerp(Q, t); o.append((tuple(V(ta).lerp(V(tb), t)), (s.x, s.y, s.z, s.w)))
        return o
    def game(nom):
        game_pose(m, nom); r = hkxio.local_frames(hkxio.read_hkx(P['hkxc'], props._work('vanilla', nom + '.hkx'), props._work('vanilla')), m.sk); out = []
        for f in range(len(r)):
            q = list(props.vanilla_frame(studio.GAME_DATA, m, nom, f))
            for n in ('NPC Root', 'NPC COM', 'NPC Pelvis'): i = m.names.index(rig.find_name(m.names, n)); q[i] = r[f][i]
            out.append(q[:n_])
        return out
    en, ex = game('idlekneelenter'), game('idlekneelexit'); L, X = len(en), len(ex)
    ent = [between(between(a0.local[:n_], en[f], pose.smooth(0, .2, f / (L - 1))), B[0][:n_], pose.smooth(.35, 1, f / (L - 1))) for f in range(L)]
    out = [between(B[-1][:n_], between(ex[f], a0.local[:n_], pose.smooth(.75, 1, f / (X - 1))), pose.smooth(0, .55, f / (X - 1))) for f in range(X)] + [list(a0.local[:n_])] * 20
    es = {'hammer': 'PAD_KitHammer', 'awl': 'PAD_KitAwl', 'stone': 'PAD_KitStone'}[MODE]; t_ = (L - 1) / 30.0
    for nom, seq, no in (('IdleKneelEnter', ent, [(max(.1, t_ * .45), 'AnimObjLoad.' + es), (max(.2, t_ * .62), 'AnimObjDraw.' + es)]), ('IdleKneelIdle', B, []), ('IdleKneelExit', out, [(.15, 'AnimObjectUnequip')])):
        print('CLIP', nom, len(seq), hkxio.write_hkx(P['hkxc'], seq, os.path.join(OUT_, nom + '.hkx'), P['work'], notes=no), flush=True)
tr = V(TOP); kit = bring('Kit', Matrix.Translation(KIT)); held = bring(THING)
if REAL: wk, at_ = real_(); work = lambda f: at_
else: wk = bring(WORK)
for f in range(1, N + 1):
    for ms, M in ((held, tool(f)), (wk, work(f))):
        for o in ms: o.location, o.rotation_quaternion = M.to_translation(), M.to_quaternion(); o.keyframe_insert('location', frame=f); o.keyframe_insert('rotation_quaternion', frame=f)
d.s.display.shading.color_type = 'OBJECT'; FR = {'hammer': [1, 13, 29, 35, 50, 57, 106, 143], 'awl': [1, 16, 30, 54, 76, 104], 'stone': [1, 12, 21, 36, 60, 110]}[MODE]
d.stills(PRE, FR, (2, 26, 32), dict(face=(95, 135, 45), cote=(170, 30, 30)), size=380, lens=68)
d.stills(PRE + '_z', FR[1:5], tuple(TOP + V((1, -2, 6))), dict(face=(50, 62, 26), cote=(78, -8, 16)), size=380, lens=60)
paths_ = studio.paths; studio.paths = lambda: dict(paths_(), work=PRE + '_images')  # each film its own pictures: made together, they were mixed
if not (QUICK_ or PROBE) or 'film' in a_: print('CLIP video', d.video(PRE + '.mp4', (0, 22, 26), (125, 120, 50)))
