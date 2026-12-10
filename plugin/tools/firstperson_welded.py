r"""Procedural Armor Destruction - 0.8.8: first person, welded plates. Takes the pieces whose plate comes off in third person
but has no separate part in first person (step 5), and says whether the welded rule (rule_check --welded on the
first-person meshes) finds it there, with something under it.
Usage: py firstperson_welded.py <list.jsonl> <cpp 1st.tsv> <cpp 1st welded.tsv> <cpp 3rd.tsv> <out.md>"""
import collections
import json
import os
import sys

NAMES = ['épaulière G', 'épaulière D', 'bras G', 'bras D']


def zones(tsv, with_tris=False):
    out = collections.defaultdict(dict)
    for line in open(tsv, encoding='utf-8', errors='replace'):
        f = line.rstrip('\n').split('\t')
        if len(f) >= 8 and f[7] == '1' and int(f[3]) < 4:
            d = out[os.path.normpath(f[0]).lower()]
            d[int(f[3])] = d.get(int(f[3]), 0) + int(f[4])
    return out


def main():
    lst, t1, t1w, t3, out = sys.argv[1:6]
    z1, z1w, z3 = zones(t1), zones(t1w), zones(t3)
    found, missing = collections.Counter(), collections.Counter()
    ex_found, ex_missing = [], []
    for line in open(lst, encoding='utf-8'):
        p = json.loads(line)
        if not p['third']:
            continue
        a, b = os.path.normpath(p['path']).lower(), os.path.normpath(p['third']).lower()
        s1, s1w, s3 = z1.get(a, {}), z1w.get(a, {}), z3.get(b, {})
        for z in s3:
            if z in s1:
                continue
            if z in s1w:
                found[NAMES[z]] += 1
                ex_found.append(f'{os.path.basename(p["path"])} ({NAMES[z]}, {s1w[z]} triangles)  ')
            else:
                missing[NAMES[z]] += 1
                ex_missing.append(f'{os.path.basename(p["path"])} ({NAMES[z]})  ')
    lines = ['# 0.8.8 — plaques soudées en première personne', '',
             'Pièces dont la zone part en 3e personne mais sans partie séparée en 1re (règle normale).', '',
             '| Zone | trouvée par la règle soudée (avec dessous) | toujours rien |', '|---|---|---|']
    for n in NAMES:
        lines.append(f'| {n} | {found[n]} | {missing[n]} |')
    lines += ['', '## Trouvées', ''] + sorted(set(ex_found)) + ['', '## Toujours rien', ''] + sorted(set(ex_missing))
    open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print(dict(found), dict(missing))


if __name__ == '__main__':
    main()
