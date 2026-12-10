"""Splits plate_survey.py's survey.jsonl into armour / clothes / hair and writes RAPPORT.md again, armour first.
Usage: py survey_split.py <survey.jsonl>"""
import collections
import json
import os
import sys

jl = sys.argv[1]
recs = [json.loads(line) for line in open(jl, encoding='utf-8')]
cu = [r for r in recs if r.get('cuirass')]


def cat(r):
    p, m = r['path'].lower().replace('\\', '/'), r['mod'].lower()
    if 'hair' in p or 'hair' in m:
        return 'cheveux'
    tail = p.split('/meshes/')[-1]
    if 'clothes' in tail or 'cloth' in tail or 'robe' in tail or 'dress' in tail:
        return 'vêtements'
    return 'armures'


def bucket(r):
    return 0 if r['left'] and r['right'] else 1 if (r['left'] or r['right']) else 2


groups = collections.defaultdict(list)
for r in cu:
    groups[cat(r)].append(r)

lines = ['# Épaulières : relevé hors du jeu sur ses mods (09/12)', '',
         f'Outil : `tools\\plate_survey.py` (même règle que le plugin), puis `tools\\survey_split.py`. Meshes lus : {len(recs)}, '
         f'illisibles : {sum(1 for r in recs if "error" in r)}. Seules les cuirasses comptent (os du dos + des deux bras, pas un corps). '
         'Les armures du jeu de base (dans les BSA) ne sont pas lues.', '',
         '| Genre | Cuirasses | Deux épaulières cassent seules | Une seule | Aucune |', '|---|---|---|---|---|']
for k in ('armures', 'vêtements', 'cheveux'):
    v = groups.get(k, [])
    if not v:
        continue
    c = collections.Counter(bucket(r) for r in v)
    lines.append(f'| {k} | {len(v)} | {c[0]} ({100 * c[0] / len(v):.0f} %) | {c[1]} | {c[2]} ({100 * c[2] / len(v):.0f} %) |')
lines += ['', '« Aucune » : pas d\'épaulière, ou épaulière soudée au reste. La pièce s\'use et se détruit quand même ; seule la casse '
          'de l\'épaulière seule ne se fait pas. Les cheveux longs et les vêtements passent le filtre « cuirasse » mais n\'ont pas '
          'd\'épaulière : rien n\'y est retiré, c\'est le bon résultat.', '',
          '## Armures, par mod (deux / une / aucune)', '', '| Mod | Deux | Une | Aucune |', '|---|---|---|---|']
by = collections.defaultdict(lambda: [0, 0, 0])
for r in groups.get('armures', []):
    by[r['mod']][bucket(r)] += 1
for mod in sorted(by, key=lambda m: (-by[m][0] / max(1, sum(by[m])), -sum(by[m]))):
    d = by[mod]
    lines.append(f'| {mod} | {d[0]} | {d[1]} | {d[2]} |')
out = os.path.join(os.path.dirname(jl), 'RAPPORT.md')
open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
mods = len(by)
full = sum(1 for d in by.values() if d[1] == 0 and d[2] == 0)
never = [m for m, d in by.items() if d[0] == 0 and d[1] == 0]
print('\n'.join(lines[5:9]))
print(f'mods d armures : {mods} ; toutes OK : {full} ; aucune : {len(never)}')
print('aucune (plus gros):', [m[:45] for m in sorted(never, key=lambda m: -sum(by[m]))[:12]])
