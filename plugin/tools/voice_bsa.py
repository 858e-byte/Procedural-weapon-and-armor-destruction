r"""Procedural Armor Destruction - the voice pack as ONE archive (0.30.11), the way another project's "defaults" pack is made.
The game looks for a line in Sound\Voice\<plugin>\<the speaker's voice type>\<file>: copying four voices into every folder made the
pack eleven times too big. Here each sound is stored once in ProceduralArmorDestruction.bsa (the game loads it with the plugin of the
same name) and every voice type that borrows it points at the same bytes. Loose files win over an archive.
In:  <sounds>\<one of BASE>\<id>.fuz or <id>_<anything>.fuz (lips + sound), one for each line of ProceduralArmorDestruction_Lines.tsv
     and each answer of the blacksmiths. The people whose voice type nobody listed (Sound\PAD\Voice\Default\Male and Female, no
     lips) get the same bytes: the sound is the end of the .fuz
The voice types are read in the game's masters and in the active mods (never written). Usage:
  py -X utf8 voice_bsa.py <sounds folder>... [--public] [--partial]
     --public: the voice types of the game only, not those of the author's mods; --partial: lines without a sound are left out
  -> dist\Procedural Weapon and Armor Destruction - Voices <version>.zip
SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import re
import struct
import sys
import zipfile
import zlib
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.environ.get('SKYRIM_DATA') or r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data'
PLUGINS_TXT = os.path.join(os.environ.get('LOCALAPPDATA', ''), 'Skyrim Special Edition', 'Plugins.txt')
MASTERS = ['Skyrim.esm', 'Update.esm', 'Dawnguard.esm', 'HearthFires.esm', 'Dragonborn.esm']
PLUGIN = 'ProceduralArmorDestruction.esp'
BASE = ['FemaleEvenToned', 'FemaleCommoner', 'MaleEvenToned', 'MaleNord']
FOES = {'M': 'BanditMale', 'F': 'BanditFemale'}  # 0.34.0: what only an enemy says, in a voice of its own for every voice type of that sex (Combat Scars has the same two)
ROUGH = ('nord', 'orc', 'old', 'khajiit', 'argonian', 'brute', 'drunk', 'guard', 'soldier', 'bandit', 'shrill')  # the second voice of each sex


# ---------------------------------------------------------------- the voice types
def subs(body):
    q = 0
    while q + 6 <= len(body):
        n = struct.unpack_from('<H', body, q + 4)[0]
        yield body[q:q + 4], body[q + 6:q + 6 + n]
        q += 6 + n


def cstr(v):
    return v.rstrip(b'\0').decode('latin1')


def records(buf, p, end):
    while p < end:
        size = struct.unpack_from('<I', buf, p + 4)[0]
        if buf[p:p + 4] == b'GRUP':
            yield from records(buf, p + 24, p + size)
            p += size
            continue
        flags, fid = struct.unpack_from('<II', buf, p + 8)
        body = buf[p + 24:p + 24 + size]
        if flags & 0x00040000:
            try:
                body = zlib.decompress(body[4:])
            except zlib.error:
                body = b''
        yield buf[p:p + 4], fid, body
        p += 24 + size


def top_groups(path, wanted):
    """(signature, form id, fields, masters) of the records in the top groups wanted; only those are read"""
    with open(path, 'rb') as f:
        head = f.read(24)
        if head[:4] != b'TES4':
            return
        owners = [cstr(v) for t, v in subs(f.read(struct.unpack_from('<I', head, 4)[0])) if t == b'MAST'] + [os.path.basename(path)]
        while len(g := f.read(24)) == 24:
            size = struct.unpack_from('<I', g, 4)[0]
            if g[:4] != b'GRUP' or size < 24:
                return
            if g[8:12] not in wanted:
                f.seek(size - 24, 1)
                continue
            buf = f.read(size - 24)
            for sig, fid, body in records(buf, 0, len(buf)):
                yield sig, fid, body, owners


def voice_types(mods):
    """name -> 'M' or 'F', of every grown person's voice type in the game and in the active mods"""
    active = list(MASTERS)
    if mods and os.path.isfile(PLUGINS_TXT):
        active += [x.strip()[1:] for x in open(PLUGINS_TXT, encoding='utf-8', errors='replace') if x.startswith('*')]
    names, female, used = {}, {}, defaultdict(lambda: [0, 0])
    for name in dict.fromkeys(active):
        path = os.path.join(DATA, name)
        if not os.path.isfile(path):
            continue
        for sig, fid, body, owners in top_groups(path, (b'VTYP', b'NPC_')):
            key = lambda x: (owners[min(x >> 24, len(owners) - 1)].lower(), x & 0xFFFFFF)
            f = dict(subs(body))
            if sig == b'VTYP' and b'EDID' in f:
                names[key(fid)] = cstr(f[b'EDID'])
                female[key(fid)] = bool((f.get(b'DNAM') or b'\0')[0] & 2)
            elif sig == b'NPC_' and b'VTCK' in f and b'ACBS' in f:
                used[key(struct.unpack_from('<I', f[b'VTCK'])[0])][struct.unpack_from('<I', f[b'ACBS'])[0] & 1] += 1
    out = {}
    for k, n in names.items():
        low = n.lower()
        if 'child' in low or low.startswith('cr') or 'creature' in low or not n.isascii() or (k not in used and k[0] not in [m.lower() for m in MASTERS]):
            continue
        m, w = used.get(k, (0, 0))
        out[n] = 'F' if 'female' in low else 'M' if 'male' in low else 'F' if (w > m or (w == m and female[k])) else 'M'
    return out


def lender(name, sex):
    """the voice it borrows"""
    if name in BASE:
        return name
    if name in BORROW:
        return BORROW[name]
    rough = any(x in name.lower() for x in ROUGH)
    return ('FemaleCommoner' if rough else 'FemaleEvenToned') if sex == 'F' else ('MaleNord' if rough else 'MaleEvenToned')


BORROW = {'FemaleShrill': 'FemaleCommoner', 'FemaleElfHaughty': 'FemaleEvenToned'} | dict.fromkeys(
    ('FemaleYoungEager', 'FemaleSultry', 'FemaleCommander', 'FemaleCondescending', 'FemaleDarkElf', 'FemaleCoward'), 'FemaleEvenToned') | dict.fromkeys(
    ('FemaleOrc', 'FemaleNord', 'FemaleOldKindly', 'FemaleOldGrumpy', 'FemaleKhajiit', 'FemaleArgonian', 'FemaleSoldier'), 'FemaleCommoner') | dict.fromkeys(
    ('MaleYoungEager', 'MaleDarkElf', 'MaleEvenTonedAccented', 'MaleCondescending', 'MaleCoward', 'MaleCommander', 'MaleCommonerAccented', 'MaleCommoner'), 'MaleEvenToned') | dict.fromkeys(
    ('MaleGuard', 'MaleOrc', 'MaleBrute', 'MaleDrunk', 'MaleNordCommander', 'MaleOldGrumpy', 'MaleOldKindly', 'MaleKhajiit', 'MaleArgonian', 'MaleSoldier'), 'MaleNord')


# ---------------------------------------------------------------- the archive (Skyrim SE, version 105)
def tes_hash(name, is_file):
    """what the game sorts and finds folders and files by"""
    name, ext = name.lower(), ''
    if is_file and '.' in name:
        name, ext = name[:name.rfind('.')], name[name.rfind('.'):]
    b = name.encode('latin1')
    h1 = (b[-1] | ((b[-2] if len(b) > 2 else 0) << 8) | (len(b) << 16) | (b[0] << 24)) if b else 0
    h1 |= {'.kf': 0x80, '.nif': 0x8000, '.dds': 0x8080, '.wav': 0x80000000}.get(ext, 0)
    h2 = h3 = 0
    for c in b[1:-2]:
        h2 = (h2 * 0x1003F + c) & 0xFFFFFFFF
    for c in ext.encode('latin1'):
        h3 = (h3 * 0x1003F + c) & 0xFFFFFFFF
    return (((h2 + h3) & 0xFFFFFFFF) << 32) | (h1 & 0xFFFFFFFF)


def read_index(path):
    """[(folder, hash, [(file, hash, size, offset)])]"""
    with open(path, 'rb') as f:
        magic, version, _, _, nd, _, _, nl, _ = struct.unpack('<4sIIIIIIIH', f.read(34))
        assert magic == b'BSA\0' and version == 105, 'not a Skyrim SE archive'
        f.read(2)
        heads, blocks = [struct.unpack('<QIIQ', f.read(24)) for _ in range(nd)], []
        for h, count, _, at in heads:
            assert f.tell() == at - nl, 'a folder is not where the index says'
            name = f.read(f.read(1)[0]).rstrip(b'\0').decode('latin1')
            blocks.append((name, h, [struct.unpack('<QII', f.read(16)) for _ in range(count)]))
        names = iter(f.read(nl).split(b'\0'))
    return [(d, h, [(next(names).decode('latin1'), *r) for r in recs]) for d, h, recs in blocks]


def write_bsa(path, folders):
    """folders: {folder: {file name: (source path, start, size)}}; each source is stored once, whole; a file may be a part of it"""
    order = sorted(folders, key=lambda d: tes_hash(d, False))
    listing = {d: sorted(folders[d], key=lambda n: tes_hash(n, True)) for d in order}
    names = b''.join(n.encode('latin1') + b'\0' for d in order for n in listing[d])
    blocks = 36 + 24 * len(order)
    pos = blocks + sum(len(d) + 2 + 16 * len(listing[d]) for d in order) + len(names)
    where = {}
    for d in order:
        for n in listing[d]:
            src = folders[d][n][0]
            if src not in where:
                where[src] = pos
                pos += os.path.getsize(src)
    assert pos < 0x7FFFFFFF, 'the game reads no archive over 2 GB'
    with open(path, 'wb') as f:
        # flags 3: folder and file names; 0x18: sounds and voices; nothing compressed, as the game's own voice archive
        f.write(struct.pack('<4sIIIIIIIHH', b'BSA\0', 105, 36, 0x3, len(order), sum(map(len, listing.values())), sum(len(d) + 1 for d in order), len(names), 0x18, 0))
        at = blocks
        for d in order:
            f.write(struct.pack('<QIIQ', tes_hash(d, False), len(listing[d]), 0, at + len(names)))
            at += len(d) + 2 + 16 * len(listing[d])
        for d in order:
            f.write(bytes([len(d) + 1]) + d.encode('latin1') + b'\0')
            for n in listing[d]:
                src, start, size = folders[d][n]
                f.write(struct.pack('<QII', tes_hash(n, True), size, where[src] + start))
        f.write(names)
        for src, off in where.items():
            assert f.tell() == off
            f.write(open(src, 'rb').read())
    return len(where)


def check(path, folders):
    """read back: order, hashes, and every file byte for byte against its source"""
    index, files, cache = read_index(path), 0, {}
    data = open(path, 'rb').read()
    assert [x[1] for x in index] == sorted(x[1] for x in index) and {x[0] for x in index} == set(folders)
    for d, h, recs in index:
        assert tes_hash(d, False) == h and [r[1] for r in recs] == sorted({r[1] for r in recs}) and {r[0] for r in recs} == set(folders[d])
        for n, nh, size, off in recs:
            src, start, want = folders[d][n]
            if src not in cache:
                cache[src] = open(src, 'rb').read()
            assert tes_hash(n, True) == nh and size == want and data[off:off + size] == cache[src][start:start + want], (d, n)
            files += 1
    return files


def sounds_of(roots):
    """{voice: {id: (path, size, where its sound starts)}}"""
    voices = [*BASE, *FOES.values()]
    out = {v: {} for v in voices}
    for root in roots:
        for v in voices:
            for f in sorted(os.scandir(os.path.join(root, v)), key=lambda e: e.stat().st_mtime) if os.path.isdir(os.path.join(root, v)) else []:
                if f.name.endswith('.fuz'):
                    head = open(f.path, 'rb').read(12)
                    size, start = f.stat().st_size, 12 + struct.unpack_from('<I', head, 8)[0]
                    with open(f.path, 'rb') as h:
                        h.seek(start)
                        assert head[:4] == b'FUZE' and h.read(4) == b'RIFF', ('not a sound of the game', f.path)
                    stem = f.name[:-4]
                    out[v][stem if stem.startswith('smith_') else stem.split('_')[0]] = (f.path, size, start)
    return out


def check_hash():
    """our hash against the game's own voice archive"""
    path = os.path.join(DATA, 'Skyrim - Voices_en0.bsa')
    if not os.path.isfile(path):
        return print('hash check: the game archive is not there, skipped')
    index = read_index(path)
    bad = sum(tes_hash(d, False) != h for d, h, _ in index) + sum(tes_hash(n, True) != h for _, _, r in index for n, h, _, _ in r[:200])
    print(f'hash check against the game archive: {len(index)} folders, {bad} wrong')
    assert not bad


README = '''Procedural Weapon and Armor Destruction - Voices {ver}

The voices (English) of the people who comment on your armour, and of the blacksmiths who mend it.

NEEDS Procedural Weapon and Armor Destruction 0.34.0 or later, installed with its option "Blacksmith dialogue and repair
kit": the game loads this archive with that plugin, ProceduralArmorDestruction.esp.

Coming from an older voice pack: REMOVE IT, this one replaces it.

One file, ProceduralArmorDestruction.bsa. Four voices, and two more for your enemies, each sound stored once and shared by every voice type that borrows it.
The voices are computer-made. Remove the file to go back to subtitles only.
'''


def main():
    sounds = sounds_of([os.path.abspath(a) for a in sys.argv[1:] if not a.startswith('--')])
    public = '--public' in sys.argv
    ver = re.search(r'set_version\("([\d.]+)"\)', open(os.path.join(ROOT, 'xmake.lua'), encoding='utf-8').read()).group(1)
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import make_powder_esp as esp
    wanted = esp.voice_files()  # id -> the name the game looks for
    foe = esp.foe_lines()
    missing = sorted({k for k in wanted for v in (FOES.values() if k in foe else BASE) if k not in sounds[v]})
    if missing and '--partial' not in sys.argv:
        sys.exit(f'{len(missing)} line(s) without a sound in every voice, e.g. {missing[:8]}')
    wanted = {k: n for k, n in wanted.items() if k not in missing}
    folders = {}
    types = dict.fromkeys([*BASE, *BORROW], '') | voice_types(not public)
    for v, sex in sorted(types.items()):
        mine = sounds[lender(v, sex)] | {k: x for k, x in sounds[FOES['F' if lender(v, sex).startswith('Female') else 'M']].items() if k in foe}
        folders[f'sound\\voice\\{PLUGIN}\\{v}'.lower()] = {n.lower(): (mine[k][0], 0, mine[k][1]) for k, n in wanted.items()}
    for sex, base in (('male', 'MaleEvenToned'), ('female', 'FemaleEvenToned')):
        folders[f'sound\\pad\\voice\\default\\{sex}'] = {k + '.xwm': (p, start, size - start) for k, (p, size, start) in (sounds[base] | {k: x for k, x in sounds[FOES[sex[0].upper()]].items() if k in foe}).items() if k in wanted and not k.startswith('smith_')}
    if missing:
        print(f'PARTIAL: {len(missing)} lines have no sound yet')
    check_hash()
    out = os.path.join(ROOT, 'work', 'voice_bsa')
    os.makedirs(out, exist_ok=True)
    bsa = os.path.join(out, 'ProceduralArmorDestruction.bsa')
    stored = write_bsa(bsa, folders)
    files = check(bsa, folders)
    with open(os.path.join(out, 'voice_types.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.writelines(f'{v}\t{s}\t{lender(v, s)}\n' for v, s in sorted(types.items()))
    print(f'{len(types)} voice types, {len(wanted)} lines; {files} files pointing at {stored} stored once, {os.path.getsize(bsa) / 1048576:.1f} MB; read back byte for byte: the same')
    z = os.path.join(ROOT, 'dist', f'Procedural Weapon and Armor Destruction - Voices {ver}{" (public)" if public else ""}.zip')
    with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as f:
        f.write(bsa, 'ProceduralArmorDestruction.bsa')
        f.writestr('Docs/Procedural Weapon and Armor Destruction/Voices - README.txt', README.format(ver=ver).replace('\n', '\r\n'))
    print(f'{z}: {os.path.getsize(z) / 1048576:.1f} MB')


if __name__ == '__main__':
    main()
