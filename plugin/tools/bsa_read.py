r"""Procedural Armor Destruction - reads Skyrim SE BSA archives (version 105) with our own LZ4 decoder; only reads them.
Usage: py bsa_read.py <out_dir> <prefix>[,<prefix>...] <bsa> [<bsa> ...]
  extracts every file whose path starts with one of the prefixes (e.g. meshes\armor\,meshes\clothes\) into out_dir,
  keeping its path. Same layout as our another project\work\bsa_extract.py, which needed the lz4 module."""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lz4_frame  # noqa: E402


def listing(f):
    magic, ver, off, flags, nfold, nfile, lfold, lfile, ftype = struct.unpack('<4sIIIIIIII', f.read(36))
    if magic != b'BSA\x00' or ver not in (104, 105):
        raise ValueError(f'not a BSA 104/105 ({magic}, {ver})')
    rec = 24 if ver == 105 else 16
    folders = []
    for _ in range(nfold):
        if ver == 105:
            fh, cnt, _pad, foff = struct.unpack('<QIIQ', f.read(rec))
        else:
            fh, cnt, foff = struct.unpack('<QII', f.read(rec))
        folders.append(cnt)
    names, files = [], []
    for cnt in folders:
        nlen = f.read(1)[0]
        folder = f.read(nlen).rstrip(b'\0').decode('cp1252')
        for _ in range(cnt):
            nh, size, o = struct.unpack('<QII', f.read(16))
            files.append((folder, size, o))
    blob = f.read(lfile)
    names = blob.split(b'\0')[:nfile]
    out = []
    for (folder, size, o), name in zip(files, names):
        out.append((folder + '\\' + name.decode('cp1252'), size, o))
    return ver, flags, out


def extract(bsa, out_dir, prefixes):
    n = 0
    with open(bsa, 'rb') as f:
        ver, flags, files = listing(f)
        compressed = bool(flags & 4)
        embed = bool(flags & 0x100)
        for path, size, o in files:
            low = path.lower()
            if not any(low.startswith(p) for p in prefixes):
                continue
            comp = compressed ^ bool(size & 0x40000000)
            size &= 0x3FFFFFFF
            f.seek(o)
            data = f.read(size)
            if embed:
                k = data[0]
                data = data[1 + k:]
            if comp:
                data = data[4:]  # original size
                data = lz4_frame.decompress(data) if ver == 105 else zlib.decompress(data)
            dst = os.path.join(out_dir, low)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, 'wb') as g:
                g.write(data)
            n += 1
    return n


def main():
    out_dir, prefixes = sys.argv[1], [p.strip().lower() for p in sys.argv[2].split(',') if p.strip()]
    for bsa in sys.argv[3:]:
        print(os.path.basename(bsa), extract(bsa, out_dir, prefixes), 'files', flush=True)


if __name__ == '__main__':
    main()
