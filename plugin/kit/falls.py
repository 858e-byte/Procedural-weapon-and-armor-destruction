r"""0.36.2: the rolled kit falls when dropped. Its collision came from a cauldron that never moves (no mass, fixed): it hung in the air.
Set as Campfire's rolled things and the game's buckets are: a small thing (layer 4), a mass, moved by the physics.
  blender -b --factory-startup --python falls.py -- <roll.nif>     (export.py calls falls() on it as well). SPDX-License-Identifier: GPL-3.0-or-later"""
import sys
from ctypes import byref


def falls(path, mass=8.0):
    import numpy as np
    import io_scene_nifly.pyn.pynifly as pn
    F = pn.NifFile(path); b = F.rootNode.collision_object.body; q = b.properties
    P = np.array([v for s in F.shapes for v in s.verts], float) / 69.99; lo, hi = P.min(0), P.max(0); d = (hi - lo) ** 2; c = (lo + hi) / 2
    q.collisionFilter_layer = q.collisionFilterCopy_layer = 4
    q.mass, q.motionSystem, q.solverDeactivation, q.qualityType = mass, 3, 2, 4  # a box, seen moving, simplified at rest
    for i in range(12): q.inertiaMatrix[i] = 0.0
    for i, v in ((0, d[1] + d[2]), (5, d[0] + d[2]), (10, d[0] + d[1])): q.inertiaMatrix[i] = mass / 12 * v
    for i in range(3): q.center[i] = c[i]
    pn.check_return(pn.nifly.setBlock, F._handle, b.id, byref(q)); F.save()
    # BSXFlags: has a collision (130), and moves (194). pynifly cannot write that block: its four bytes are found and changed
    flag = lambda: [e.properties.integerData for e in pn.NifFile(path).rootNode.extra_data() if type(e).__name__ == 'BSXFlags']
    r = open(path, 'rb').read(); good = []; assert flag() == [130], flag()
    for i in range(len(r) - 8):
        if r[i + 4:i + 8] == b'\x82\0\0\0' and r[i + 1:i + 4] == b'\0\0\0' and r[i] < 64:
            t = r[:i + 4] + b'\xc2\0\0\0' + r[i + 8:]; open(path, 'wb').write(t)
            try: ok = flag() == [194]
            except Exception: ok = False
            if ok: good.append(t)
    open(path, 'wb').write(good[0] if len(good) == 1 else r); assert len(good) == 1, len(good)
    F = pn.NifFile(path); q = F.rootNode.collision_object.body.properties
    print('FALLS', path[-20:], 'layer', q.collisionFilter_layer, 'mass', q.mass, 'motion', q.motionSystem, 'inertia', [round(q.inertiaMatrix[i], 3) for i in (0, 5, 10)], 'centre', [round(v, 3) for v in list(q.center)], [e.properties.integerData for e in F.rootNode.extra_data() if type(e).__name__ == 'BSXFlags'], [(s.name, len(s.verts), len(s.tris)) for s in F.shapes], 'box', (lo * 69.99).round(1), (hi * 69.99).round(1), flush=True)


if '--' in sys.argv and sys.argv[sys.argv.index('--') - 1].endswith('falls.py'):
    import bpy
    bpy.ops.preferences.addon_enable(module='io_scene_nifly'); falls(sys.argv[sys.argv.index('--') + 1])
