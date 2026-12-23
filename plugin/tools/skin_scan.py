r"""Procedural Armor Destruction - which shapes of armour meshes are skin (0.30.0, TAWOBA: dents seen on the skin)
Reads SSE .nif files (only read): for each BSTriShape its name, the shader type of its BSLightingShaderProperty and its diffuse
texture, then says what the mod's test (Cut.cpp IsSkin) decides and what the texture says. A shape whose texture is a body's
skin while the test says "armour" gets dented and marked like the armour.
Usage: py skin_scan.py <folder or .nif> [...] [--json out.jsonl]
SPDX-License-Identifier: GPL-3.0-or-later"""
import json
import os
import struct
import sys

SKIN_TYPES = {4: 'FaceGen', 5: 'SkinTint'}
BARE = ('naked', 'femur', 'tibia', 'fibula', 'patella', 'ribcage', 'skeleton')
BODY_NAMES = ('cbbe', '3ba', 'ube_body', 'himbo', 'bhunp', 'malebody', 'baseshape')


def skin_texture(tex):
    """the texture of a body's skin (the game's or a body mod's): actors\\character\\... body, hands, feet, head"""
    t = tex.lower().replace('/', '\\')
    if '\\actors\\character\\' not in '\\' + t and not t.startswith('actors\\character\\'):
        return False
    name = t.rsplit('\\', 1)[-1]
    return any(k in name for k in ('body', 'hands', 'feet', 'head', 'torso', 'skin')) and '\\eyes\\' not in t and '\\hair' not in t


def read_nif(path):
    data = open(path, 'rb').read()
    p = data.index(b'\n') + 1
    ver, endian, user, nblocks, bsver = struct.unpack_from('<IBIII', data, p)
    p += 17
    if bsver != 100:
        return None
    for _ in range(3):
        p += 1 + data[p]
    ntypes = struct.unpack_from('<H', data, p)[0]
    p += 2
    types = []
    for _ in range(ntypes):
        n = struct.unpack_from('<I', data, p)[0]
        types.append(data[p + 4:p + 4 + n].decode('ascii', 'replace'))
        p += 4 + n
    idx = struct.unpack_from(f'<{nblocks}H', data, p)
    p += 2 * nblocks
    sizes = struct.unpack_from(f'<{nblocks}I', data, p)
    p += 4 * nblocks
    nstr, _maxlen = struct.unpack_from('<II', data, p)
    p += 8
    strings = []
    for _ in range(nstr):
        n = struct.unpack_from('<I', data, p)[0]
        strings.append(data[p + 4:p + 4 + n].decode('cp1252', 'replace'))
        p += 4 + n
    ngroups = struct.unpack_from('<I', data, p)[0]
    p += 4 + 4 * ngroups
    starts = []
    for s in sizes:
        starts.append(p)
        p += s
    st = lambda i: strings[i] if 0 <= i < len(strings) else ''
    kind = lambda b: types[idx[b]] if 0 <= b < nblocks else ''

    def texture_set(b):
        if kind(b) != 'BSShaderTextureSet':
            return []
        q = starts[b]
        n = struct.unpack_from('<I', data, q)[0]
        q += 4
        out = []
        for _ in range(n):
            ln = struct.unpack_from('<I', data, q)[0]
            out.append(data[q + 4:q + 4 + ln].decode('cp1252', 'replace'))
            q += 4 + ln
        return out

    def shader(b):
        if kind(b) != 'BSLightingShaderProperty':
            return None, ''
        q = starts[b]
        stype = struct.unpack_from('<I', data, q)[0]
        q += 4 + 4  # name
        nextra = struct.unpack_from('<I', data, q)[0]
        q += 4 + 4 * nextra + 4  # extra data, controller
        q += 4 + 4 + 8 + 8  # flags 1 and 2, uv offset, uv scale
        tset = struct.unpack_from('<i', data, q)[0]
        tex = texture_set(tset)
        return stype, tex[0] if tex else ''

    shapes = []
    for b in range(nblocks):
        if kind(b) not in ('BSTriShape', 'BSDynamicTriShape', 'BSSubIndexTriShape'):
            continue
        q = starts[b]
        name = st(struct.unpack_from('<i', data, q)[0])
        q += 4
        nextra = struct.unpack_from('<I', data, q)[0]
        q += 4 + 4 * nextra + 4  # extra data, controller
        q += 4 + 12 + 36 + 4 + 4  # flags, translation, rotation, scale, collision
        q += 16  # bounding sphere
        skin, shad = struct.unpack_from('<ii', data, q)
        stype, tex = shader(shad)
        shapes.append({'name': name, 'skinned': skin >= 0, 'shader': stype, 'diffuse': tex})
    return shapes


def verdict(s):
    lower = s['name'].lower()
    if any(k in lower for k in BARE):
        return 'skin (name)'
    if s['shader'] is not None:  # a game material: the shader type decides (Cut.cpp IsSkin), and since 0.30.0 the texture
        if s['shader'] in SKIN_TYPES:
            return 'skin (shader)'
        return 'skin (texture)' if skin_texture(s['diffuse']) else 'armour'
    return 'skin (name)' if any(k in lower for k in BODY_NAMES) else 'armour'


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    out = sys.argv[sys.argv.index('--json') + 1] if '--json' in sys.argv else None
    if out:
        args.remove(out)
    files = []
    for a in args:
        if os.path.isdir(a):
            for d, _, names in os.walk(a):
                files += [os.path.join(d, n) for n in names if n.lower().endswith('.nif')]
        else:
            files.append(a)
    rows, bad, skin_ok, failed, by_texture = [], 0, 0, 0, []
    for f in sorted(files):
        try:
            shapes = read_nif(f)
        except Exception as e:  # noqa: BLE001
            failed += 1
            continue
        for s in shapes or []:
            v = verdict(s)
            tex_skin = skin_texture(s['diffuse'])
            s.update(file=f, verdict=v, texture_skin=tex_skin)
            rows.append(s)
            if tex_skin and v == 'armour':
                bad += 1
            if v == 'skin (texture)':
                by_texture.append(s)
            elif tex_skin:
                skin_ok += 1
    if out:
        with open(out, 'w', encoding='utf-8') as fo:
            for r in rows:
                fo.write(json.dumps(r) + '\n')
    print(f'{len(files)} nif, {len(rows)} shapes, {failed} unread; skin textures: {skin_ok} seen as skin, {bad} TAKEN FOR ARMOUR')
    print(f'  {len(by_texture)} shape(s) seen as skin by their texture only:')
    for r in by_texture[:25]:
        print(f"    {os.path.basename(r['file'])}: '{r['name']}' shader {r['shader']} {r['diffuse']}")
    shown = 0
    for r in rows:
        if r['texture_skin'] and r['verdict'] == 'armour' and shown < 25:
            print(f"  {os.path.basename(r['file'])}: '{r['name']}' shader {r['shader']} {r['diffuse']}")
            shown += 1


if __name__ == '__main__':
    main()
