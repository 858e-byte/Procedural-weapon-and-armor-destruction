r"""Procedural Armor Destruction - what can come off, nif by nif, from a cpp.tsv of rule_check (every shape of the nif,
as the game reads it, all zones at once, after the check for something under each part).
Usage: py tsv_parts.py <cpp.tsv> <list.jsonl> [<out.md>]"""
import json
import os
import sys

NAMES = ['épaulière G', 'épaulière D', 'bras G', 'bras D', 'tassette G', 'tassette D', 'jambe G', 'jambe D']
KINDS = (('gantelets', ('gauntlet', 'glove', 'bracer', 'hand')), ('bottes', ('boot', 'shoe', 'feet', 'greave')),
         ('casques', ('helmet', 'hood', 'hat', 'mask', 'circlet', 'crown', 'helm')), ('boucliers', ('shield',)))


def kind_of(path):
    n = os.path.basename(path).lower()
    for k, words in KINDS:
        if any(w in n for w in words):
            return k
    return 'corps (cuirasses, robes)'


def main():
    rows = {}
    for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
        f = line.rstrip('\n').split('\t')
        if len(f) >= 8 and f[7] == '1':
            rows.setdefault(os.path.normpath(f[0]).lower(), set()).add(int(f[3]))
    paths = [os.path.normpath(json.loads(line)['path']).lower() for line in open(sys.argv[2], encoding='utf-8')]
    by = {}
    for p in paths:
        k = kind_of(p)
        d = by.setdefault(k, [0, 0, [0] * 8])
        d[0] += 1
        zs = rows.get(p, set())
        d[1] += 1 if zs else 0
        for z in zs:
            d[2][z] += 1
    lines = ['| Sorte | Meshes | Au moins une partie | ' + ' | '.join(NAMES) + ' |', '|---' * (3 + len(NAMES)) + '|']
    for k in sorted(by):
        d = by[k]
        lines.append(f'| {k} | {d[0]} | {d[1]} ({100 * d[1] / max(1, d[0]):.0f} %) | ' + ' | '.join(str(x) for x in d[2]) + ' |')
    text = '\n'.join(lines) + '\n'
    if len(sys.argv) > 3:
        open(sys.argv[3], 'w', encoding='utf-8').write(text)
    print(text)


if __name__ == '__main__':
    main()
