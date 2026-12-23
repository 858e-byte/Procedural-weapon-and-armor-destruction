r"""Procedural Armor Destruction - step 5: lists first-person meshes (1stperson*.nif) of the mods and of the base game copy,
each with its third-person counterpart when found. Files only read.
Usage: py firstperson_list.py <mods folder> <vanilla meshes folder> <out.jsonl>"""
import json
import os
import sys


def third_person_of(path):
    d, n = os.path.split(path)
    low = n.lower()
    i = low.find('1stperson')
    cand = n[:i] + n[i + len('1stperson'):]
    for c in (cand, cand.lstrip('_'), cand[0].lower() + cand[1:] if cand else cand):
        p = os.path.join(d, c)
        if os.path.exists(p):
            return p
    # some put the third-person files one folder up
    up = os.path.join(os.path.dirname(d), cand)
    return up if os.path.exists(up) else ''


def main():
    mods, vanilla, out = sys.argv[1:4]
    n = 0
    with open(out, 'w', encoding='utf-8') as f:
        for root in (mods, vanilla):
            for dp, dn, fn in os.walk(root):
                low = dp.lower()
                if 'meshes' not in low or not any(k in low for k in ('armor', 'armour', 'clothes', 'creationclub')):
                    continue
                for name in fn:
                    nl = name.lower()
                    if not nl.endswith('.nif') or '1stperson' not in nl or nl.endswith('_0.nif'):
                        continue
                    p = os.path.join(dp, name)
                    f.write(json.dumps({'path': p, 'third': third_person_of(p)}) + '\n')
                    n += 1
    print(n, 'first-person meshes')


if __name__ == '__main__':
    main()
