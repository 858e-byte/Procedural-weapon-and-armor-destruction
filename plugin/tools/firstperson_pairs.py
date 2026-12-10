r"""Procedural Armor Destruction - step 5: compares, piece by piece, the zones that come off in first person with those of
the third-person mesh (rule_check results of both). Usage: py firstperson_pairs.py <list.jsonl> <cpp 1st.tsv> <cpp 3rd.tsv> <out.md>"""
import collections
import json
import os
import sys

NAMES = ['épaulière G', 'épaulière D', 'bras G', 'bras D', 'tassette G', 'tassette D', 'jambe G', 'jambe D']


def zones(tsv):
    out = collections.defaultdict(set)
    for line in open(tsv, encoding='utf-8', errors='replace'):
        f = line.rstrip('\n').split('\t')
        if len(f) >= 8 and f[7] == '1':
            out[os.path.normpath(f[0]).lower()].add(int(f[3]))
    return out


def main():
    lst, t1, t3, out = sys.argv[1:5]
    z1, z3 = zones(t1), zones(t3)
    pairs = [json.loads(line) for line in open(lst, encoding='utf-8')]
    stats = collections.Counter()
    by_zone = collections.Counter()
    examples = collections.defaultdict(list)
    for p in pairs:
        a = os.path.normpath(p['path']).lower()
        if not p['third']:
            stats['sans pendant 3e personne'] += 1
            continue
        b = os.path.normpath(p['third']).lower()
        s1, s3 = z1.get(a, set()), z3.get(b, set())
        # first person shows arms: only the shoulder and arm zones matter there
        s1v, s3v = {z for z in s1 if z < 4}, {z for z in s3 if z < 4}
        if not s1v and not s3v:
            stats['rien à casser des deux côtés'] += 1
        elif s1v == s3v:
            stats['mêmes zones'] += 1
        else:
            only3, only1 = s3v - s1v, s1v - s3v
            if only3:
                stats['casse en 3e personne, pas en 1re'] += 1
                for z in only3:
                    by_zone['3e seulement : ' + NAMES[z]] += 1
                examples['3e seulement'].append(os.path.basename(p['third']))
            if only1:
                stats['casse en 1re personne, pas en 3e'] += 1
                for z in only1:
                    by_zone['1re seulement : ' + NAMES[z]] += 1
                examples['1re seulement'].append(os.path.basename(p['path']))
    lines = ['# Étape 5 — première personne', '', f'Meshes de première personne : {len(pairs)}.', '']
    for k, v in stats.most_common():
        lines.append(f'- {k} : {v}')
    lines += ['', '## Écarts par zone (épaulières et bras seulement : la première personne ne montre que les bras)', '']
    for k, v in sorted(by_zone.items()):
        lines.append(f'- {k} : {v}')
    for k, v in examples.items():
        lines.append(f'\nExemples ({k}) : ' + ', '.join(sorted(set(v))[:15]))
    open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print('\n'.join(lines))


if __name__ == '__main__':
    main()
