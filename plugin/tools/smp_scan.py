r"""Procedural Armor Destruction - step 3: which armour meshes carry HDT-SMP / FSMP physics, and which of them have parts
that would come off (from a rule_check cpp.tsv). Files only read.
Usage: py smp_scan.py <survey.jsonl> <cpp.tsv> <out.md>"""
import collections
import json
import os
import sys

TAG = b'HDT Skinned Mesh Physics Object'


def mod_of(path):
    parts = path.replace('/', '\\').split('\\')
    low = [p.lower() for p in parts]
    return parts[low.index('mods') + 1] if 'mods' in low and low.index('mods') + 1 < len(parts) else '?'


def main():
    survey, tsv, out = sys.argv[1:4]
    paths = [os.path.normpath(json.loads(line)['path']) for line in open(survey, encoding='utf-8')]
    smp = set()
    for p in paths:
        try:
            with open(p, 'rb') as f:
                if TAG in f.read():
                    smp.add(p.lower())
        except OSError:
            pass
    kept = collections.defaultdict(set)
    for line in open(tsv, encoding='utf-8', errors='replace'):
        f = line.rstrip('\n').split('\t')
        if len(f) >= 8 and f[7] == '1':
            kept[os.path.normpath(f[0]).lower()].add(int(f[3]))
    both = sorted(p for p in kept if p in smp)
    by_mod = collections.Counter(mod_of(p) for p in smp)
    by_mod_parts = collections.Counter(mod_of(p) for p in both)
    hair = sum(1 for p in smp if any(k in p for k in ('hair', 'hairdo', 'wig', 'facepart')))
    lines = ['# Étape 3 — armures à physique (HDT-SMP / FSMP)', '',
             f'- Meshes du relevé : {len(paths)} ; avec la marque « HDT Skinned Mesh Physics Object » : **{len(smp)}** '
             f'(dont cheveux/perruques/visage : {hair}).',
             f'- Meshes avec au moins une partie qui se détache (règle du jeu) : {len(kept)} ; **dont physiques : {len(both)}**.', '',
             '## Mods dont des meshes physiques ont des parties qui se détacheraient', '', '| Mod | Meshes physiques avec partie | Meshes physiques en tout |', '|---|---|---|']
    for m, n in by_mod_parts.most_common():
        lines.append(f'| {m} | {n} | {by_mod[m]} |')
    open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    open(os.path.join(os.path.dirname(out), 'smp_with_parts.txt'), 'w', encoding='utf-8').write('\n'.join(both) + '\n')
    print('\n'.join(lines[:6 + min(25, len(by_mod_parts))]))


if __name__ == '__main__':
    main()
