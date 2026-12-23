# the body and real torso armours for bounce_test (reads only). blender -b --factory-startup --python export.py -- out.bin [how many]
import bpy, sys, os, struct, numpy as np
bpy.ops.preferences.addon_enable(module='io_scene_nifly')
from io_scene_nifly.pyn.pynifly import NifFile
out, most = sys.argv[sys.argv.index('--')+1], int((sys.argv[sys.argv.index('--')+2:] or [60])[0])
D = r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes'
SOFT = ("breast","butt","belly","pussy","vagina","clit","anus","labia","frontthigh","rearthigh","rearcalf")
soft = lambda n: any(s in n.lower() for s in SOFT)
def rest(s):  # vertices where the game puts them, from the bones' own rest (as the plugin does)
    return np.array(s.verts, float)
def arr(a, t): return np.asarray(a, t).tobytes()
def name(f, s): b = s.encode('utf-8', 'replace'); f.write(struct.pack('<I', len(b)) + b)
def shift(body, s):  # the plugin's BodyToArmour: a bone that both have
    for b in s.bone_weights:
        if b.startswith('NPC ') and b in body.bone_weights:
            a, c = s.get_shape_skin_to_bone(b), body.get_shape_skin_to_bone(b)
            return np.array(c.translation[:]) - np.array(a.translation[:]), a
    return None
body = max(NifFile(D+r'\actors\character\character assets\femalebody_1.nif').shapes, key=lambda s: len(s.verts))
n = len(body.verts); names = list(body.bone_weights); W = np.zeros((n, len(names)))
for j, b in enumerate(names):
    for i, x in body.bone_weights[b]: W[i, j] = x
top = np.argsort(-W, 1)[:, :4]; w = np.take_along_axis(W, top, 1); w /= w.sum(1)[:, None] + 1e-9
with open(out, 'wb') as f:
    f.write(struct.pack('<II', n, len(body.tris))); f.write(arr(body.verts, '<f4') + arr(body.tris, '<u2') + arr(w, '<f4') + arr(top, 'u1'))
    f.write(struct.pack('<I', len(names))); [name(f, b) for b in names]
    bz = np.array(body.verts)[:, 2].mean(); done = 0
    for r, _, fs in os.walk(D+r'\armor'):
        for x in sorted(fs):
            l = x.lower(); p = os.path.join(r, x)
            if done >= most or not l.endswith('_1.nif') or not any(k in l for k in ('cuirass','body','torso','armor')) or '1stperson' in p.lower() or l.startswith('male') or os.path.basename(r).lower() == 'm' or '_m_1' in l or 'm_1' in l[-6:]: continue
            try: S = [s for s in NifFile(p).shapes if len(s.verts) and len(s.verts) < 65000 and s.bone_weights and not any(k in s.name.lower() for k in ('body','cbbe','3ba','skin','baseshape','himbo','col'))]
            except Exception: continue
            if not S: continue
            f.write(b'ARMR'); name(f, os.path.relpath(p, D)); f.write(struct.pack('<I', len(S))); done += 1
            for s in S:
                v = np.array(s.verts, float); so = np.zeros(len(v)); lo = np.zeros(len(v))
                for b, q in s.bone_weights.items():
                    for i, k in q:
                        if soft(b): so[i] += k
                        elif not b.startswith('NPC ') and b not in names: lo[i] += k
                if v[:, 2].max() < 10: v[:, 2] += 120.0
                f.write(struct.pack('<II', len(v), len(s.tris))); f.write(arr(v, '<f4') + arr(s.tris, '<u2') + arr(so, '<f4') + arr(lo, '<f4'))
print('armures', done)
