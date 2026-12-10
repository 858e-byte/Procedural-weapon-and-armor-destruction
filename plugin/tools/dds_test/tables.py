r"""Procedural Armor Destruction - the BC7 partition and anchor tables of src\Dds.h, read off a trusted decoder (Pillow) with
blocks made for it, not typed from memory. Usage: py tables.py   (prints the C++ arrays)"""
import io
import struct

from PIL import Image


def decode(blocks):
    n = len(blocks)
    head = struct.pack('<4sIIIIIII44x', b'DDS ', 124, 0x81007, 4, 4 * n, 16 * n, 0, 1) + struct.pack('<II4sIIIII', 32, 4, b'DX10', 0, 0, 0, 0, 0)
    head += struct.pack('<IIIII', 0x1000, 0, 0, 0, 0) + struct.pack('<IIIII', 98, 3, 0, 1, 0)
    im = Image.open(io.BytesIO(head + b''.join(blocks))).convert('RGB')
    px = im.load()
    return [[px[4 * b + x, y] for y in range(4) for x in range(4)] for b in range(n)]


def block(fields):
    v = at = 0
    for value, bits in fields:
        v |= value << at
        at += bits
    assert at <= 128
    return v.to_bytes(16, 'little'), at


def ones(fields):
    b, at = block(fields)
    return (int.from_bytes(b, 'little') | (((1 << (128 - at)) - 1) << at)).to_bytes(16, 'little')


two, anchor2, three, anchor3 = [], [], [], []
for p in range(64):
    # mode 1: 2 subsets; R G B x 4 ends of 6 bits, a shared p bit each
    px = decode([block([(2, 2), (p, 6)] + [(0, 6), (0, 6), (63, 6), (63, 6)] * 3 + [(0, 1), (1, 1)])[0]])[0]
    two.append([1 if q[0] > 128 else 0 for q in px])
    px = decode([ones([(2, 2), (p, 6)] + [(0, 6), (63, 6), (0, 6), (63, 6)] * 3 + [(1, 1), (1, 1)])])[0]
    low = [i for i, q in enumerate(px) if q[0] < 200]
    assert len(low) == 2 and low[0] == 0, (p, low)
    anchor2.append(low[1])
    # mode 2: 3 subsets; 6 ends of 5 bits, no p bit
    ends = [(0, 5), (0, 5), (16, 5), (16, 5), (31, 5), (31, 5)]
    px = decode([block([(4, 3), (p, 6)] + ends * 3)[0]])[0]
    three.append([0 if q[0] < 60 else 1 if q[0] < 200 else 2 for q in px])
    px = decode([ones([(4, 3), (p, 6)] + [(0, 5), (31, 5)] * 9)])[0]
    low = [i for i, q in enumerate(px) if q[0] < 200]
    s = three[-1]
    assert len(low) == 3 and low[0] == 0 and {s[i] for i in low} == {0, 1, 2}, (p, low)
    anchor3.append((next(i for i in low if s[i] == 1), next(i for i in low if s[i] == 2)))


def rows(v, per, fmt):
    return ',\n'.join('\t\t' + ', '.join(fmt(x) for x in v[i:i + per]) for i in range(0, len(v), per))


print('\tinline constexpr std::uint16_t kTwo[64]{\n' + rows([sum(b << i for i, b in enumerate(s)) for s in two], 12, lambda x: f'0x{x:04X}') + '\n\t};')
print('\tinline constexpr std::uint32_t kThree[64]{\n' + rows([sum(b << (2 * i) for i, b in enumerate(s)) for s in three], 8, lambda x: f'0x{x:08X}') + '\n\t};')
print('\tinline constexpr std::uint8_t kAnchor2[64]{\n' + rows(anchor2, 24, str) + '\n\t};')
print('\tinline constexpr std::uint8_t kAnchor3[64][2]{\n' + rows(anchor3, 12, lambda x: f'{{ {x[0]}, {x[1]} }}') + '\n\t};')
