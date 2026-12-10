r"""Procedural Armor Destruction - for vertex_test: the raw skinned vertices of real .nif files (the bytes the engine loads)
next to the positions pynifly (an independent reader) gives for the same shape.
Usage: py export.py <survey.jsonl> <out.bin> [every Nth file]"""
import json, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import pad_rule as R  # noqa: E402
from vertex_format_check import partitions  # noqa: E402

R.load()
paths = [json.loads(l)['path'] for l in open(sys.argv[1], encoding='utf-8-sig') if l.strip()][::int(sys.argv[3]) if len(sys.argv) > 3 else 1]
n = unmatched = 0
with open(sys.argv[2], 'wb') as out:
    out.write(b'PADV')
    for path in paths:
        try:
            parts = [p for p in partitions(open(path, 'rb').read()) if p[2] and (p[1] >> 44) & 0x41 == 0x41]
            lists = [s.verts for s in R.pn.NifFile(os.path.normpath(path)).shapes if s.bone_names]
        except Exception as e:
            print('unreadable:', path, e)
            continue
        for vsize, desc, raw in parts:
            # the blocks are not always in the order of the shapes, and twins share a vertex count: the nearest over all vertices
            same = [v for v in lists if len(v) == len(raw) // vsize]
            if not same:
                unmatched += 1
                continue
            got = [struct.unpack_from('<3f', raw, i * vsize) for i in range(len(raw) // vsize)]
            gap = lambda v: max(max(abs(a - b) for a, b in zip(g, q)) for g, q in zip(got, v))
            ref = min(same, key=gap) if len(same) > 1 else same[0]
            out.write(struct.pack('<IQI', vsize, desc, len(ref)) + raw[:vsize * len(ref)])
            out.write(struct.pack(f'<{3 * len(ref)}f', *[c for v in ref for c in v]))
            n += 1
print(f'{n} skinned parts of {len(paths)} files written, {unmatched} without a match')
