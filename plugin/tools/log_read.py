r"""Procedural Armor Destruction (plan 2, point 34) - reads the mod's log after a test in the game and says, in French, what
matters: version, length of the session, where the blows came from, what broke, the settings changed and the frames per second
(0.26.0), the suspicious cases, the failures, and what the last lines were
(a crash leaves the log cut short). Only reads.
Usage: py log_read.py [<log>]   (default: Documents\My Games\Skyrim Special Edition\SKSE\ProceduralArmorDestruction.log)
The game clears this log at each start: read it before starting the game again. Since 0.32.0 the four before it are kept
(ProceduralArmorDestruction.1.log = the game before, up to .4.log): give one of them as <log>."""
import collections
import os
import re
import statistics
import sys

DEFAULT = os.path.join(os.path.expanduser('~'), 'Documents', 'My Games', 'Skyrim Special Edition', 'SKSE', 'ProceduralArmorDestruction.log')
LINE = re.compile(r'^\[(\d\d):(\d\d):(\d\d)\.(\d+)\]\s*\[\s*(\d+)\s*\]\s*\[(\w)\]\s?(.*)$')

# what each kind of line means (DOCUMENTATION.md section 30, and what came after)
KINDS = [
    ('blow (game)', 'coups du jeu (combat, sans CIF)'),
    ('blow (CIF)', 'coups de Core Impact Framework'),
    ('blow (test key)', 'coups de la touche d\'essai (F8)'),
    ('blow (menu test)', 'coups des boutons du menu'),
    ('blow (stone spell)', 'sorts de pierre'),
    ('hits: the game kept no place', 'coups sans place donnée par le jeu (place de secours)'),
    ('spell:', 'marques de sorts'),
    ('block:', 'coups parés au bouclier'),
    ('weapon:', 'usure des armes'),
    ('bow:', 'arcs (corde)'),
    ('destroyed:', 'pièces détruites'),
    ('piece:', 'morceaux qui tombent'),
    ('own body: shown', 'vrai corps montré'),
    ('first person:', 'vue subjective'),
    ('repair:', 'réparations'),
    ('rating:', 'chiffre d\'armure'),
    ('ward:', 'protection des enchantements'),
    ('body object:', 'objets du corps remis'),
]
BAD = re.compile(r'could not be made|FAILED|safety:|keeps its shape|keeps its string|out of range|not as expected|crash|exception', re.I)


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT
    if not os.path.exists(path):
        print(f'Pas de journal ici : {path}')
        return 1
    raw = open(path, encoding='utf-8', errors='replace').read().splitlines()
    rows = []
    for line in raw:
        m = LINE.match(line)
        if m:
            h, mi, s, ms, tid, lvl, text = m.groups()
            rows.append((int(h) * 3600 + int(mi) * 60 + int(s) + int(ms[:3].ljust(3, '0')) / 1000, lvl, text))
    if not rows:
        print('Journal vide ou illisible.')
        return 1
    out = []
    ver = next((t for _, _, t in rows if t.endswith(' loaded') and 'Destruction' in t), '?')
    start, end = rows[0][0], rows[-1][0]
    if end < start:
        end += 24 * 3600  # past midnight
    out.append(f'Journal : {path}')
    out.append(f'Version : {ver}  |  {len(rows)} lignes  |  de {fmt(start)} à {fmt(end % 86400)} ({(end - start) / 60:.0f} min)')
    cif = [t for _, _, t in rows if 'Core Impact Framework' in t or 'hits: read from' in t]
    if cif:
        out.append('Source des coups : ' + cif[0])
    out.append('')
    out.append('Ce qui s\'est passé :')
    count = collections.Counter()
    for _, _, t in rows:
        for key, _ in KINDS:
            if t.startswith(key) or (key.endswith(':') and t.startswith(key)) or (key in t and key.startswith('hits:')):
                count[key] += 1
    for key, label in KINDS:
        if count[key]:
            out.append(f'  {count[key]:6d}  {label}')
    if not any(count[k] for k in ('blow (game)', 'blow (CIF)')):
        out.append('  ATTENTION : aucun coup de combat compté (seulement des essais) : était-ce voulu ?')
    rating = [t for _, _, t in rows if 'rating: the game' in t]
    out.append('  Chiffre d\'armure : ' + (rating[0] if rating else 'pas de ligne « follows » (le contrôle n\'a pas eu lieu ou le chiffre ne suit pas)'))
    times = [float(m.group(1)) for _, _, t in rows if (m := re.search(r'worked out in ([\d.]+) ms', t))]
    if times:
        out.append(f'  Calculs des dégâts : {len(times)}, médiane {statistics.median(times):.0f} ms, pire {max(times):.0f} ms')
    # 0.17.3: the diagnostic lines whose answer decides the next step (plan 2, points 47 and 31): given whole
    diag = [t for _, _, t in rows if t.startswith(('hair:', 'instance:', 'ruin:', 'remorph:', 'body shape:', 'pair:', 'bow:', 'price:', 'copy:', 'strike:', 'rust:', 'salvage:', 'enchantment:', 'compat:', 'shader:'))]
    if diag:
        out.append('')
        out.append('Lignes de diagnostic (à me donner telles quelles) :')
        seen = collections.Counter()
        for t in dict.fromkeys(diag):  # at most 12 of each kind
            seen[t.split(':')[0]] += 1
            if seen[t.split(':')[0]] <= 12:
                out.append('  ' + t[:160])
        for name, n in seen.items():
            if n > 12:
                out.append(f'  ... et {n - 12} autres « {name}: »')
    # 0.26.0 (idea 22): the settings changed in the menu, and the frames per second in fights
    sets = [(s, t) for s, _, t in rows if t.startswith('setting:')]
    if sets:
        out.append('')
        out.append('Réglages changés dans le menu :')
        for s, t in sets:
            out.append(f'  [{fmt(s % 86400)}] {t[len("setting: "):]}')
    fps = [(s, t) for s, _, t in rows if t.startswith('fps:')]
    if fps:
        out.append('')
        out.append('Images par seconde en combat (une ligne par 30 s, et à la fin de chaque combat) :')
        for s, t in fps:
            m = re.search(r'([\d.]+) s of fight: (\d+) on average, (\d+) in the worst second; enemies cut at once (\d+) at most \(limit (\d+)\), wear: ([^;]+); pieces waiting to be worked out (\d+) at most, the longest waited (\d+) ms', t)
            if m:
                out.append(f'  [{fmt(s % 86400)}] {m[2]:>3} en moyenne, {m[3]:>3} au pire ({m[1]} s) ; ennemis abîmés à la fois {m[4]}/{m[5]} ; usure : {m[6]} ; '
                           f'en attente {m[7]}, attente la plus longue {m[8]} ms')
            else:
                out.append(f'  [{fmt(s % 86400)}] {t[5:][:150]}')
    # 0.27.8: what the mod costs the game's thread (the check after the blows) and holds on the card
    slow = [t for _, _, t in rows if t.startswith('slow: the check')]
    gpu = [t for _, _, t in rows if t.startswith('gpu: our copies')]
    strain = [t for _, _, t in rows if t.startswith('strain:')]  # 0.27.9
    if slow or gpu or strain:
        out.append('')
        out.append('Ce que le mod coûte au jeu :')
        if slow:
            ms = sorted(float(m[1]) for t in slow if (m := re.search(r'took ([\d.]+) ms', t)))
            parts = collections.Counter()
            for t in slow:
                if (m := re.search(r'\(most: (.*)\)$', t)):
                    for name, v in re.findall(r'([^,]+?) ([\d.]+)(?:,|$)', m[1]):
                        parts[name.strip()] += float(v)
            out.append(f'  vérification de plus de 6 ms : {len(ms)} fois, médiane {ms[len(ms) // 2]:.0f} ms, pire {ms[-1]:.0f} ms' if ms else f'  vérification lente : {len(slow)} fois')
            if parts:
                out.append('  où va ce temps (total) : ' + ', '.join(f'{n} {v:.0f} ms' for n, v in parts.most_common(6)))
        if gpu:
            mb = [float(m[1]) for t in gpu if (m := re.search(r'([\d.]+) MB', t))]
            if mb:
                out.append(f'  mémoire de la carte prise par nos copies : {mb[-1]:.1f} Mo à la fin, {max(mb):.1f} Mo au plus')
        if strain:
            on = sum(1 for t in strain if 'less detail' in t)
            out.append(f'  allégé sous 45 images : {on} fois')
    # 0.26.0 (idea 23): what was found by hand in the log of the 0.25.0, put first
    sus = []
    for s, _, t in rows:
        # (0 triangles of the forearm or calf shown is not one: what is around covers it already; 0.26.0 says so in words)
        if (m := re.search(r'worked out in ([\d.]+) ms', t)) and float(m[1]) >= 1000:
            sus.append((s, f'calcul de plus d\'une seconde ({float(m[1]):.0f} ms) : {t[:90]}'))
        elif 'out of bounds brought back' in t:
            sus.append((s, 'au chargement, une valeur hors limites ramenée : ' + t))
        elif 'the engine made no private copy' in t:
            # 0.27.7: the piece and the check that refused it, whole (the rest of the line is counts)
            m = re.search(r"'([^']*)'.*the engine made no private copy(?:: (.*?))? \(\d+ vertices", t)
            sus.append((s, f"pas de copie privée : '{m[1]}' - {m[2] or 'raison non dite (avant la 0.27.7)'}" if m else 'pas de copie privée : ' + t[:120]))
        elif (m := re.search(r'fps: .* (\d+) in the worst second', t)) and int(m[1]) < 30:
            sus.append((s, f'moins de 30 images dans une seconde de combat ({m[1]})'))
        elif 'came back impossible' in t:
            sus.append((s, 'RaceMenu a rendu des points impossibles (corrigé en 0.25.0, ne doit plus apparaître) : ' + t[:100]))
    if sus:
        out.append('')
        out.append(f'Cas suspects : {len(sus)}')
        groups = {}
        for s, t in sus:  # by kind, in the order first seen
            groups.setdefault(re.sub(r'\d+(\.\d+)?', 'N', t), []).append((s, t))
        for g in groups.values():
            for s, t in g[:3]:
                out.append(f'  [{fmt(s % 86400)}] {t[:170]}')
            if len(g) > 3:
                out.append(f'      ... et {len(g) - 3} autre(s) de ce genre')
    out.append('')
    bad = [(s, l, t) for s, l, t in rows if l in ('W', 'E', 'C') or BAD.search(t)]
    kinds = collections.Counter(re.sub(r'\d+(\.\d+)?', 'N', t)[:110] for _, _, t in bad)
    out.append(f'Échecs et avertissements : {len(bad)}')
    for t, n in kinds.most_common(15):
        out.append(f'  {n:5d}  {t}')
    out.append('')
    out.append('Dernières lignes (un plantage coupe le journal ici) :')
    for s, l, t in rows[-8:]:
        out.append(f'  [{fmt(s % 86400)}] {t[:140]}')
    print('\n'.join(out))
    return 0


def fmt(s):
    s = int(s)
    return f'{s // 3600:02d}:{s // 60 % 60:02d}:{s % 60:02d}'


if __name__ == '__main__':
    sys.exit(main())
