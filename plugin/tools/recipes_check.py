r"""Procedural Armor Destruction - which material the repair would ask for, read from plugins' recipes (files only read).
Same choice as Wear.cpp MaterialFor: the temper recipe (armour table) first, else the forge recipe's most used component.
Usage: py recipes_check.py <out.md> <plugin.esp|esm> [<plugin> ...]   (the later plugins win, as in a load order)"""
import struct
import sys
import zlib

TABLE, FORGE = 0x000ADB78, 0x00088105  # CraftingSmithingArmorTable, CraftingSmithingForge (Skyrim.esm)


def records(data, want):
    """(formid, subrecords) of every record of type want, groups walked"""
    out = []
    pos = 0
    n = len(data)
    while pos + 24 <= n:
        typ = data[pos:pos + 4]
        size = struct.unpack_from('<I', data, pos + 4)[0]
        if typ == b'GRUP':
            out += records(data[pos + 24:pos + size], want)
            pos += size
            continue
        flags, fid = struct.unpack_from('<II', data, pos + 8)
        body = data[pos + 24:pos + 24 + size]
        pos += 24 + size
        if typ != want:
            continue
        if flags & 0x00040000:
            body = zlib.decompress(body[4:])
        subs = []
        p = 0
        big = None
        while p + 6 <= len(body):
            st = body[p:p + 4]
            ss = struct.unpack_from('<H', body, p + 4)[0]
            if st == b'XXXX':
                big = struct.unpack_from('<I', body, p + 6)[0]
                p += 6 + ss
                continue
            if big is not None:
                ss, big = big, None
            subs.append((st, body[p + 6:p + 6 + ss]))
            p += 6 + ss
        out.append((fid, subs))
    return out


def masters(data):
    size = struct.unpack_from('<I', data, 4)[0]
    body = data[24:24 + size]
    p, out = 0, []
    while p + 6 <= len(body):
        st = body[p:p + 4]
        ss = struct.unpack_from('<H', body, p + 4)[0]
        if st == b'MAST':
            out.append(body[p + 6:p + 6 + ss].rstrip(b'\0').decode('latin-1'))
        p += 6 + ss
    return out


def main():
    out_path, plugins = sys.argv[1], sys.argv[2:]
    names = {}   # formid (Skyrim.esm space) -> editor id, for ARMO and MISC/ingots
    recipes = {}  # created armour -> {'table': (plugin, comps), 'forge': ...}
    for path in plugins:
        data = open(path, 'rb').read()
        mast = masters(data)
        own = len(mast)

        def norm(fid):
            # keep only forms of Skyrim.esm (index 0 in every plugin that has it first); others: tagged by plugin
            idx = fid >> 24
            if idx < own and mast[idx].lower() == 'skyrim.esm':
                return fid & 0xFFFFFF
            if idx == own and path.lower().endswith('skyrim.esm'):
                return fid & 0xFFFFFF
            return (path.split('\\')[-1], fid)
        for typ in (b'ARMO', b'MISC', b'INGR', b'ALCH', b'KEYM'):
            for fid, subs in records(data, typ):
                for st, d in subs:
                    if st == b'EDID':
                        names[norm(fid)] = d.rstrip(b'\0').decode('latin-1')
        for fid, subs in records(data, b'COBJ'):
            cnam = bnam = None
            comps = []
            for st, d in subs:
                if st == b'CNAM' and len(d) >= 4:
                    cnam = norm(struct.unpack_from('<I', d)[0])
                elif st == b'BNAM' and len(d) >= 4:
                    bnam = norm(struct.unpack_from('<I', d)[0])
                elif st == b'CNTO' and len(d) >= 8:
                    f, c = struct.unpack_from('<Ii', d)
                    comps.append((norm(f), c))
            if cnam is None or bnam not in (TABLE, FORGE):
                continue
            kind = 'table' if bnam == TABLE else 'forge'
            recipes.setdefault(cnam, {})[kind] = (path.split('\\')[-1], comps)
    lines = ['# Réparation : matériau demandé par armure (relevé hors du jeu)', '',
             'Plugins lus, dans cet ordre (le dernier gagne) : ' + ', '.join(p.split('\\')[-1] for p in plugins), '',
             '| Armure | Matériau (réparation) | D\'après |', '|---|---|---|']
    for armo, r in sorted(recipes.items(), key=lambda x: str(names.get(x[0], x[0]))):
        n = names.get(armo)
        if not n or not isinstance(armo, int):
            continue
        src, comps = r.get('table') or r.get('forge')
        comps = [c for c in comps if c[0] != armo]
        if not comps:
            continue
        mat = max(comps, key=lambda c: c[1])
        lines.append(f'| {n} | {names.get(mat[0], mat[0])} | {src} ({"amélioration" if "table" in r else "forge"}) |')
    open(out_path, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print(len(lines) - 6, 'armours')


main()
