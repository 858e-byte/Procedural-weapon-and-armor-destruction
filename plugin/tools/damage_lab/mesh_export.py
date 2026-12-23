r"""Procedural Armor Destruction - whole pieces for damage_lab.exe: the raw bytes of every skinned (or rigid) 3D part, as the
engine holds them, with its names and the real files of its textures. Files only read; textures that are only in the game's own
archives are unpacked once under work\matiere.
Usage: py mesh_export.py <out.padm> <kind>=<file.nif> [...]   (a kind ending in +m or +f: the naked body of the game goes with it)      kind: heavy, light, cloth, or a material word (iron, hide, wood...)"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import bsa_read  # noqa: E402
import pad_rule as R  # noqa: E402
from vertex_format_check import partitions  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
DATA = 'C:/Program Files (x86)/Steam/steamapps/common/Skyrim Special Edition/Data/'
OUT = os.path.join(ROOT, 'work', 'matiere')
_index = None


def texture(path, nif):
    """the file of a texture, or ''"""
    global _index
    p = (path or '').replace('\\', '/').lower().lstrip('/')
    if not p:
        return ''
    if 'textures/' in p:
        p = p[p.index('textures/'):]
    else:
        p = 'textures/' + p
    n = nif.replace('\\', '/')
    low = n.lower()
    for root in ([n[:low.index('/meshes/') + 1]] if '/meshes/' in low else []) + [DATA, OUT + '/']:
        if os.path.exists(root + p):
            return os.path.abspath(root + p)
    if _index is None:
        _index = {}
        for k in range(9):
            b = DATA + f'Skyrim - Textures{k}.bsa'
            if os.path.exists(b):
                with open(b, 'rb') as f:
                    for name, _, _ in bsa_read.listing(f)[2]:
                        _index[name.lower().replace('\\', '/')] = b
    if p in _index:
        bsa_read.extract(_index[p], OUT, [p.replace('/', '\\')])
        for c in (OUT + '/' + p, os.path.join(OUT, p.replace('/', '\\'))):
            if os.path.exists(c):
                return os.path.abspath(c)
    return ''


def s_bytes(t):
    b = t.encode('utf-8', 'replace')
    return struct.pack('<I', len(b)) + b


def drawn_scale(s):
    """0.30.3: the size its nodes give a rigid shape in the game (as Rigid.cpp: State::scale)"""
    k, p = s.transform.scale, s.parent
    while p is not None and hasattr(p, 'transform'):
        k *= p.transform.scale
        p = getattr(p, 'parent', None)
    return k if k > 1e-4 and not 0.8 <= k <= 1.25 else 1.0


def pack_rigid(s, scale=1.0):
    """a rigid shape's vertices in the engine's layout (position, bitangent x, uv, normal, bitangent y, tangent, bitangent z)"""
    import numpy as np
    n = len(s.verts)
    v, uv, nr = np.ascontiguousarray((np.array(s.verts, float).reshape(-1, 3) * scale).astype('<f4')), np.array(s.uvs, '<f2').reshape(-1, 2), np.array(s.normals, float).reshape(-1, 3)
    if os.environ.get('PAD_STAND'):  # 0.29.0: a shield lying flat, its face down (-z), stood up facing the eye (+y) for armour_view
        v = np.ascontiguousarray(np.stack([v[:, 0], -v[:, 2], v[:, 1]], 1).astype('<f4'))
        nr = np.stack([nr[:, 0], -nr[:, 2], nr[:, 1]], 1)
    raw = np.zeros((n, 28), np.uint8)
    raw[:, 0:12] = v.view(np.uint8).reshape(n, 12)
    raw[:, 16:20] = uv.view(np.uint8).reshape(n, 4)
    raw[:, 20:23] = np.clip(np.round((nr + 1) * 127.5), 0, 255).astype(np.uint8)
    desc = 7 | (4 << 8) | (5 << 16) | (6 << 20) | (0x1B << 44)
    return 28, desc, raw.tobytes()


def export(out, items, drop=()):  # drop: the skin partitions the game switches off there (34 the forearms under gauntlets, 38 the calves under boots)
    R.load()
    with open(out, 'wb') as fo:
        fo.write(b'PADM')
        for kind, path in items:
            path = os.path.normpath(path)
            parts = [p for p in partitions(open(path, 'rb').read()) if p[2] and (p[1] >> 44) & 0x41 == 0x41]
            shapes = []
            for s in R.pn.NifFile(path).shapes:
                if R.is_collision(s.name) or len(s.tris) < 8 or not (s.textures or {}).get('Diffuse'):  # no texture: never drawn
                    continue
                if s.bone_names:
                    same = [p for p in parts if len(p[2]) // p[0] == len(s.verts)]
                    if not same:
                        print('no raw vertices:', path, s.name)
                        continue
                    gap = lambda p: max(abs(a - b) for i in range(0, len(s.verts), max(1, len(s.verts) // 50)) for a, b in zip(struct.unpack_from('<3f', p[2], i * p[0]), s.verts[i]))
                    vsize, desc, raw = min(same, key=gap)
                else:
                    if any(k in s.name.lower() for k in ('blood', 'lighting', 'scb', 'scabbard', 'sheath')):
                        continue
                    vsize, desc, raw = pack_rigid(s, 1.0 if os.environ.get('PAD_RAWSIZE') else drawn_scale(s))
                t = s.textures or {}
                try:
                    st = int(s.shader.properties.Shader_Type)
                except Exception:  # noqa: BLE001
                    st = 0
                b = s_bytes(s.name) + s_bytes(t.get('Diffuse') or '') + struct.pack('<BB', 1 if R.is_skin(s) else 0, st & 255)
                b += b''.join(s_bytes(texture(t.get(k), path)) for k in ('Diffuse', 'Normal', 'EnvMask'))
                b += struct.pack('<IQI', vsize, desc, len(s.verts)) + raw[:vsize * len(s.verts)]
                tris = s.tris
                if drop and s.partitions and len(s.partition_tris) == len(tris):
                    off = {k for k, q in enumerate(s.partitions) if q.id in drop}
                    tris = [x for x, q in zip(tris, s.partition_tris) if q not in off]
                b += struct.pack('<I', len(tris)) + struct.pack(f'<{3 * len(tris)}H', *[i for x in tris for i in x])
                shapes.append(b)
            body = {'+m': 'male', '+f': 'female'}.get(kind[-2:])
            if body:
                nif = DATA + f'meshes/actors/character/character assets/{body}body_1.nif'
                s = max(R.pn.NifFile(nif).shapes, key=lambda x: len(x.verts))
                vsize, desc, raw = max((p for p in partitions(open(nif, 'rb').read()) if p[2] and (p[1] >> 44) & 1), key=lambda p: len(p[2]))
                shapes.append(s_bytes('NAKED BODY') + s_bytes('') + struct.pack('<BB', 1, 5) + s_bytes(texture((s.textures or {}).get('Diffuse'), nif)) + s_bytes('') * 2 + struct.pack('<IQI', vsize, desc, len(s.verts)) + raw[:vsize * len(s.verts)] +
                              struct.pack('<I', len(s.tris)) + struct.pack(f'<{3 * len(s.tris)}H', *[i for x in s.tris for i in x]))
                kind = kind[:-2]
            fo.write(s_bytes(kind) + s_bytes(path) + struct.pack('<I', len(shapes)) + b''.join(shapes))


if __name__ == '__main__':
    export(sys.argv[1], [a.split('=', 1) for a in sys.argv[2:]])
