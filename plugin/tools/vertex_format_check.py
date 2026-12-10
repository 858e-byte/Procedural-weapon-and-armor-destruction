r"""Procedural Armor Destruction - how skinned vertices are really stored on disk (the engine loads these bytes as they are).
Reads every NiSkinPartition of the given .nif files (only read): is VF_FULLPREC set, and are the positions floats or halves?
The truth is checked against the size of one vertex: 16 bytes of position (3 floats + bitangent x) or 8.
Usage: py vertex_format_check.py <file.nif | survey.jsonl> [every Nth]"""
import json, struct, sys


def partitions(data):
    """yields (shape-less) (vertex size, desc, raw vertices) of each NiSkinPartition of an SSE nif"""
    p = data.index(b'\n') + 1
    ver, endian, user, nblocks, bsver = struct.unpack_from('<IBIII', data, p)
    p += 17
    if bsver != 100:
        return
    for _ in range(3):  # author, process script, export script
        p += 1 + data[p]
    ntypes, = struct.unpack_from('<H', data, p); p += 2
    types = []
    for _ in range(ntypes):
        n, = struct.unpack_from('<I', data, p); p += 4
        types.append(data[p:p + n].decode('latin1')); p += n
    idx = struct.unpack_from(f'<{nblocks}H', data, p); p += 2 * nblocks
    sizes = struct.unpack_from(f'<{nblocks}I', data, p); p += 4 * nblocks
    nstr, _ = struct.unpack_from('<II', data, p); p += 8
    for _ in range(nstr):
        n, = struct.unpack_from('<I', data, p); p += 4 + n
    ngroups, = struct.unpack_from('<I', data, p); p += 4 + 4 * ngroups
    for i in range(nblocks):
        if types[idx[i] & 0x7FFF] == 'NiSkinPartition':
            nparts, dsize, vsize = struct.unpack_from('<III', data, p)
            desc, = struct.unpack_from('<Q', data, p + 12)
            yield vsize, desc, data[p + 20:p + 20 + dsize]
        p += sizes[i]


def main():
    src, step = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 1
    paths = [src] if src.lower().endswith('.nif') else [json.loads(l)['path'] for l in open(src, encoding='utf-8-sig') if l.strip()][::step]
    n = full = size_ok = float_ok = half_ok = bad = 0
    for path in paths:
        try:
            for vsize, desc, raw in partitions(open(path, 'rb').read()):
                if not raw or not vsize:
                    continue
                n += 1
                flags = desc >> 44
                full += bool(flags & 0x400)
                uv_at = (desc >> 6) & 0x3C   # where the UVs start = the size of a position
                size_ok += uv_at == 16 and (desc & 0xF) * 4 == vsize
                cnt = len(raw) // vsize
                fl = [struct.unpack_from('<3f', raw, v * vsize) for v in range(cnt)]
                ha = [struct.unpack_from('<3e', raw, v * vsize) for v in range(cnt)]
                sane = lambda ps: all(all(abs(c) < 1000 for c in q) for q in ps)  # false for NaN too
                float_ok += sane(fl)
                half_ok += sane(ha)
                if len(paths) == 1:
                    print(f'  flags 0x{flags:03x} size {vsize} uv at {uv_at} vertices {cnt}: first as floats {tuple(round(c, 2) for c in fl[cnt//2])}, as halves {ha[cnt//2]}')
        except Exception as e:  # an old or broken file
            bad += 1
    print(f'{len(paths)} file(s), {bad} unreadable, {n} skin partitions: VF_FULLPREC set {full}; 16-byte position {size_ok}; sane as floats {float_ok}; sane as halves {half_ok}')


if __name__ == '__main__':
    main()
