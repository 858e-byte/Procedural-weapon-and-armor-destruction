r"""Procedural Armor Destruction - per zone and per armour summary of a survey.jsonl (plate_survey.py v0.6).
Usage: py survey_zones.py <survey.jsonl> [<out.md>]   (zones[z] = triangles that come off after the check for
something under them; kept[z] = parts kept because nothing was under them)"""
import json
import os
import sys

NAMES = ['épaulière G', 'épaulière D', 'bras G', 'bras D', 'tassette G', 'tassette D', 'jambe G', 'jambe D']


def main():
    jl = sys.argv[1]
    recs = [json.loads(line) for line in open(jl, encoding='utf-8')]
    cu = [r for r in recs if r.get('cuirass')]
    off = lambda r, z: r['zones'][z] > 0  # noqa: E731
    anyp = [r for r in cu if any(off(r, z) for z in range(8))]
    lines = [f'Meshes lus : {len(recs)} ; cuirasses : {len(cu)} ; illisibles : {sum(1 for r in recs if "error" in r)}.', '',
             f'- **Au moins une partie qui casse seule : {len(anyp)} ({100 * len(anyp) / max(1, len(cu)):.0f} %)**',
             f'- Deux épaulières : {sum(1 for r in cu if off(r, 0) and off(r, 1))}']
    for z in range(8):
        lines.append(f'- {NAMES[z]} : {sum(1 for r in cu if off(r, z))} (gardées faute de dessous : {sum(1 for r in cu if r["kept"][z])})')
    lines += ['', '| Dossier | Cuirasses avec une partie | Zones |', '|---|---|---|']
    by = {}
    for r in cu:
        p = r['path'].replace('/', '\\').lower()
        p = p.split('meshes\\', 1)[1] if 'meshes\\' in p else p
        d = by.setdefault(os.path.dirname(p), [0, 0, set()])
        zs = {NAMES[z] for z in range(8) if off(r, z)}
        d[0] += 1
        d[1] += 1 if zs else 0
        d[2] |= zs
    for k in sorted(by):
        d = by[k]
        lines.append(f'| {k} | {d[1]}/{d[0]} | {", ".join(sorted(d[2], key=NAMES.index)) or "-"} |')
    text = '\n'.join(lines) + '\n'
    if len(sys.argv) > 2:
        open(sys.argv[2], 'w', encoding='utf-8').write(text)
    print(text)


if __name__ == '__main__':
    main()
