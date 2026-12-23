r"""0.35.4: the real shields and weapons of the game, as plain triangles, for tools\kit_test (how they lie on the anvil).
  blender -b --factory-startup --python lay_export.py -- <folder of meshes> <out.bin>
SPDX-License-Identifier: GPL-3.0-or-later"""
import glob, os, struct, sys
import bpy, numpy as np
bpy.ops.preferences.addon_enable(module='io_scene_nifly')
from io_scene_nifly.pyn.pynifly import NifFile
SRC, OUT = sys.argv[-2:]; n = 0; skipped = []
with open(OUT, 'wb') as h:
    for p in sorted(glob.glob(SRC + '/**/*.nif', recursive=True)):
        b = os.path.basename(p).lower(); q = os.path.relpath(p, SRC).replace('\\', '/').lower()
        shield = 'shield' in b and not b.endswith(('_0.nif', '_1.nif')) and 'gnd' not in b
        weapon = '/weapons/' in '/' + q and any(k in b for k in ('sword', 'dagger', 'axe', 'waraxe', 'greatsword')) and not any(k in b for k in ('scabbard', '1stperson', 'firstperson', 'sheath', 'pickaxe', 'blood'))
        if not (shield or weapon): continue
        V, F = [], []
        try:
            for s in NifFile(p).shapes:
                if any(k in s.name.lower() for k in ('scb', 'scab', 'blood', 'sheath', 'edge')) or 'Skin' in type(s).__name__ or getattr(s, 'has_skin_instance', False): continue
                M = np.eye(4); node = s
                while node is not None:
                    t = node.transform; L = np.eye(4); L[:3, :3] = np.array([list(r) for r in t.rotation]) * t.scale; L[:3, 3] = list(t.translation); M = L @ M; node = node.parent
                v = np.array(s.verts); base = len(V); V += (v @ M[:3, :3].T + M[:3, 3]).tolist(); F += [[i + base for i in t] for t in s.tris]
        except Exception as e: skipped.append((q, repr(e)[:80])); continue
        if len(F) < 12: skipped.append((q, 'few')); continue
        name = q.encode(); h.write(struct.pack('<4i', 0 if shield else 1, len(name), len(V), len(F)) + name + np.array(V, np.float32).tobytes() + np.array(F, np.int32).tobytes()); n += 1
        a = np.array(V); print('LAY', 'S' if shield else 'W', q.split('/')[-1], a.min(0).round(1), a.max(0).round(1))
print('LAY done', n, 'skipped', skipped)
