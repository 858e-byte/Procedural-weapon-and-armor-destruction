r"""Procedural Armor Destruction - step 4 summary of tears_chips.jsonl files. Usage: py tears_chips_report.py <out.md> <jsonl> [...]"""
import json
import os
import statistics
import sys


def q(xs, p):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(p * len(xs)))] if xs else 0


def main():
    out = sys.argv[1]
    lines = ['# Étape 4 — déchirures et éclats sur ses mods et le jeu', '',
             "Un combat simulé par pièce : 15 déchirures (5,25 u, la taille moyenne de 40 à 100 d'usure) et 4 éclats, à des points "
             "au hasard de la pièce ; règle de `pad_rule.py` (= plugin). Les cheveux sont exclus.", '']
    for jl in sys.argv[2:]:
        recs = [json.loads(line) for line in open(jl, encoding='utf-8')]
        ok = [r for r in recs if 'tris' in r]
        lines.append(f'## {os.path.basename(os.path.dirname(jl))} : {len(recs)} meshes, {len(ok)} avec une pièce d\'armure')
        for kind in ('armure', 'vêtement'):
            k = [r for r in ok if r['kind'] == kind]
            if not k:
                continue
            sh = [r['torn_share'] for r in k]
            ref = [r['tears_refused'] for r in k]
            emp = [r for r in k if r['emptied']]
            lines += [f'- **{kind}** ({len(k)}) : part déchirée après 15 coups : médiane {100 * statistics.median(sh):.0f} %, '
                      f'90 % sous {100 * q(sh, .9):.0f} %, pire {100 * max(sh):.0f} % ; déchirures refusées (rien dessous) : '
                      f'{sum(ref)} sur {15 * len(k)} ; morceaux vidés à plus de 80 % : {len(emp)}']
        ch = [v for r in ok for v in r.get('chips', {}).values()]
        big = [(os.path.basename(r['path']), n, v) for r in ok for n, v in r.get('chips', {}).items() if v > 0.10]
        face = [(os.path.basename(r['path']), r['chip_face']) for r in ok if r.get('chip_face')]
        lines += [f'- **Éclats** : {len(ch)} morceaux partis ; part de leur mesh : médiane {100 * statistics.median(ch) if ch else 0:.1f} %, '
                  f'pire {100 * max(ch) if ch else 0:.0f} % ; plus de 10 % : {len(big)} ; sur une forme de visage/cheveux : {len(face)}']
        worst = sorted(ok, key=lambda r: -r['torn_share'])[:8]
        lines.append('- Les plus déchirées : ' + ', '.join(f"{os.path.basename(r['path'])} ({100 * r['torn_share']:.0f} %)" for r in worst))
        emp = [r for r in ok if r['emptied']]
        if emp:
            lines.append('- Morceaux vidés (exemples) : ' + ', '.join(f"{os.path.basename(r['path'])}: {'/'.join(r['emptied'][:2])}" for r in emp[:10]))
        if big:
            lines.append('- Gros éclats (exemples) : ' + ', '.join(f'{p} {n} ({100 * v:.0f} %)' for p, n, v in big[:10]))
        if face:
            lines.append('- Éclats sur visage/cheveux : ' + ', '.join(f'{p} {"/".join(n)}' for p, n in face[:10]))
        lines.append('')
    open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print('\n'.join(lines))


if __name__ == '__main__':
    main()
