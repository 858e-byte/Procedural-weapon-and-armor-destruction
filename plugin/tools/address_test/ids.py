r"""Procedural Armor Destruction, VR edition - every place of the game the DLL asks for, looked for in the VR Address Library.
GPL-3.0-or-later.   py ids.py [csv]      (after build.cmd: reads the DLL and its .map)

An id the VR library lacks stops the game the first time it is asked for: this finds them before. The DLL is disassembled function by
function; each call of IDDB::id2offset is matched with the number put in its second argument just before."""
import bisect, collections, os, re, sys
import capstone, pefile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'build', 'windows', 'x64', 'release')
CSV = sys.argv[1] if len(sys.argv) > 1 else r'C:\skyrim-dev\toolchain\src\commonlibsse-ng\tests\REL\version-1-4-15-0.csv'
rows = [l.strip().split(',') for l in open(CSV) if l.strip()][2:]
vr = {int(a): int(b, 16) for a, b in rows}
pe = pefile.PE(os.path.join(OUT, 'ProceduralArmorDestruction.dll'))
base = pe.OPTIONAL_HEADER.ImageBase
code = next(s for s in pe.sections if s.Name.startswith(b'.text'))
raw, start = code.get_data(), base + code.VirtualAddress
funcs = {}
mapfile = next(os.path.join(d, f) for d, _, fs in os.walk(os.path.join(ROOT, 'build')) for f in fs if f.lower().endswith('.map'))
for l in open(mapfile, errors='replace'):
    m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s+(.*)', l)
    if m and start <= int(m[2], 16) < start + len(raw):
        funcs.setdefault(int(m[2], 16), (m[1], m[3].split()[-1]))
addrs = sorted(funcs)
target = [a for a in addrs if '?id2offset@IDDB@REL@@' in funcs[a][0]]
assert len(target) == 1, target
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
body = {}
for i, a in enumerate(addrs):
    end = addrs[i + 1] if i + 1 < len(addrs) else start + len(raw)
    body[a] = [(x.mnemonic, x.op_str) for x in md.disasm(raw[a - start:end - start], a)]
found, unknown = collections.defaultdict(set), []
# a function that hands on a number it was given (Relocation(RelocationID), RelocationID::address) is followed up to those that call it
todo, seen = [target[0]], set()
while todo:
    aim = todo.pop()
    seen.add(aim)
    for a in addrs:
        regs, last = {}, None
        for mn, ops in body[a]:
            m = re.match(r'([er][abcsd][xi]|r\d+d?), (0x[0-9a-f]+|\d+)$', ops)
            w = re.match(r'(?:qword|dword) ptr \[[^\]]+\], (0x[0-9a-f]+|\d+)$', ops)
            if mn in ('mov', 'movabs') and m:
                regs[re.sub('^r([abcsd])', r'e\1', m[1])] = n0 = int(m[2], 0)
                last = n0 if n0 < 1000000 else last
            elif mn == 'mov' and w:
                last = int(w[1], 0) if int(w[1], 0) < 1000000 else last
            elif re.match(r'[er]dx,', ops) and mn in ('mov', 'lea', 'xor', 'movzx'):
                src = ops.split(', ', 1)[1]
                regs['edx'] = regs.get(re.sub('^r([abcsd])', r'e\1', src), regs.get(src + 'd'))
            elif mn in ('call', 'jmp') and ops == hex(aim):
                n = regs.get('edx')
                if n not in vr and last is not None and last > 1000:
                    n = last if n is None or not 1000 < n < 1000000 else n
                if n is not None and 1000 < n < 1000000:
                    found[n].add(funcs[a][0])
                elif a not in seen and ('Relocation' in funcs[a][0]):
                    todo.append(a)
                    seen.add(a)
                elif a not in seen:
                    unknown.append(funcs[a][0])
                regs.pop('edx', None)
                last = None
missing = sorted(n for n in found if n not in vr)
print(f'{len(vr)} ids in the VR Address Library; the DLL asks for {len(found)} of them, {len(missing)} missing, {len(unknown)} call(s) whose id was not read')
for n in missing:
    print('  MISSING', n, sorted(found[n]))
for u in sorted(set(unknown)):
    print('  not read, in', u)
with open(os.path.join(ROOT, 'work', 'ids.tsv'), 'w') as f:
    for n in sorted(found):
        f.write(f"{n}\t{vr.get(n, 0):#x}\t{' '.join(sorted(found[n]))}\n")
# src/VrIds.h: the same list, checked by the mod at its start against the player's own library. A new one needs a new build
head = os.path.join(ROOT, 'src', 'VrIds.h')
text = ('// Procedural Armor Destruction, VR edition - written by tools\\address_test\\ids.py: do not edit\n// SPDX-License-Identifier: GPL-3.0-or-later\n#pragma once\n\n'
        'namespace PAD::Vr\n{\n\t// id, address in the VR Address Library 0.194.0\n\tinline constexpr std::pair<std::uint32_t, std::uint32_t> kIds[]{\n'
        + ''.join(f'\t\t{{ {n}, {vr.get(n, 0):#x} }},\n' for n in sorted(found)) + '\t};\n}\n')
same = os.path.exists(head) and open(head).read() == text
if not same:
    open(head, 'w').write(text)
    print('src/VrIds.h was not up to date: written again, BUILD AGAIN')
print('ALL OK' if not missing and not unknown and same else 'TO LOOK AT')
