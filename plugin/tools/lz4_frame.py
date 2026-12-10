r"""Procedural Armor Destruction - an LZ4 frame decoder in plain Python (no module to install), for the game's BSA files.
Format: the public LZ4 frame and block specification (lz4.github.io). Checksums are skipped, not checked."""
import struct


def _block(src, out):
    """decodes one LZ4 block from bytes src, appending to bytearray out (which also holds the history)"""
    i, n = 0, len(src)
    while i < n:
        token = src[i]
        i += 1
        lit = token >> 4
        if lit == 15:
            while True:
                b = src[i]
                i += 1
                lit += b
                if b != 255:
                    break
        if lit:
            out += src[i:i + lit]
            i += lit
        if i >= n:
            break  # the last sequence has literals only
        off = src[i] | (src[i + 1] << 8)
        i += 2
        ml = token & 15
        if ml == 15:
            while True:
                b = src[i]
                i += 1
                ml += b
                if b != 255:
                    break
        ml += 4
        start = len(out) - off
        if off <= 0 or start < 0:
            raise ValueError('lz4: bad offset')
        if off >= ml:
            out += out[start:start + ml]
        else:  # overlapping copy: repeat the last off bytes
            chunk = out[start:]
            while ml > 0:
                take = chunk[:ml]
                out += take
                ml -= len(take)
                chunk = out[-off:]


def decompress(data):
    """an LZ4 frame (magic 0x184D2204) -> bytes"""
    magic, = struct.unpack_from('<I', data, 0)
    if magic != 0x184D2204:
        raise ValueError('lz4: not a frame')
    flg, bd = data[4], data[5]
    i = 6
    if flg & 0x08:
        i += 8  # content size
    if flg & 0x01:
        i += 4  # dictionary id
    i += 1  # header checksum
    block_sum = bool(flg & 0x10)
    out = bytearray()
    while i + 4 <= len(data):
        size, = struct.unpack_from('<I', data, i)
        i += 4
        if size == 0:
            break  # end mark
        raw = bool(size & 0x80000000)
        size &= 0x7FFFFFFF
        chunk = data[i:i + size]
        i += size
        if raw:
            out += chunk
        else:
            _block(chunk, out)
        if block_sum:
            i += 4
    return bytes(out)
