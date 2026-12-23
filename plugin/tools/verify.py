r"""Procedural Armor Destruction, VR edition - the desk checks before a zip (GPL-3.0-or-later).   py tools\verify.py
The tests of PAD compiled on THIS folder's sources, four at a time. The samples are read in PAD's folder, never written there;
what is made goes to work\verify here."""
import os, shutil, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAD = r'C:\skyrim-dev\procedural-armor-destruction\plugin'
CSV = r'C:\skyrim-dev\toolchain\src\commonlibsse-ng\tests\REL\version-1-4-15-0.csv'
VC = r'C:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
GAME = r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets'
W = os.path.join(ROOT, 'work', 'verify')
os.makedirs(W, exist_ok=True)
lab, old = os.path.join(PAD, 'work', 'lab'), os.path.join(PAD, 'work', 'verify')
L, V = lambda f: os.path.join(lab, f), lambda f: os.path.join(old, f)
T = lambda *p: os.path.join(ROOT, 'tools', *p)
D = lambda f: T('damage_lab', f + '.cpp')
M = lambda t: T(t, 'main.cpp')
# name, source, the runs (arguments of each)
TESTS = [
    ('address_test', M('address_test'), [[CSV]]),
    ('remorph_test', M('remorph_test'), [[]]), ('save_test', M('save_test'), [[]]), ('fall_test', M('fall_test'), [[]]), ('copy_test', M('copy_test'), [[]]),
    ('shape_test', M('shape_test'), [[os.path.join(GAME, f) for f in ('malebody.tri', 'femalebody.tri', '1stpersonmalebody.tri')]]),
    ('vertex_test', M('vertex_test'), [[V('vertices.bin')]]),
    ('damage', D('damage'), [[L('many.padm'), '--check'], [L('bones.padm'), '--check'], [L('many.padm'), '--check', '--elements'], [L('bones.padm'), '--check', '--elements']]),
    ('worn', D('worn'), [[L('body30.padm')], [L('shields30.padm')]]), ('weapon', D('weapon'), [[L('weapons40.padm'), '--check']]),
    ('hang', D('hang'), [[L('many.padm'), '--check']]), ('element', D('element'), [[L('spells.tsv')]]),
    ('boned_test', M('boned_test'), [[L('boned.padm'), L('boned.txt')]]), ('split_test', M('split_test'), [[V('shields.bin')]]),
    ('hair_test', M('hair_test'), [[V('hair.bin')]]), ('bow_test', M('bow_test'), [[V('bows.bin')]]),
    ('flesh_test', M('flesh_test'), [[L('body30.padm')], [L('femme30.padm')]]), ('gap_test', M('gap_test'), [[L('body30.padm'), '40', '1'], [L('femme30.padm'), '40', '1']]),
    ('inside_test', M('inside_test'), [[L('body30.padm')]]),
    ('react_test', M('react_test'), [[os.path.join(ROOT, 'data', 'SKSE', 'Plugins', 'ProceduralArmorDestruction_Lines.tsv')]]),
    ('kit_test', M('kit_test'), [[ROOT]]), ('bounce_test', M('bounce_test'), [[L('bounce.bin')]]), ('hand_test', M('hand_test'), [[]]),
    ('under_test', M('under_test'), [[os.path.join(PAD, 'work', 'v0371', f), '90'] for f in ('dawn.padm', 'mage.padm')]),
    ('compat_test', M('compat_test'), [[os.path.join(W, 'smp.txt')]]),
    ('rule_check', M('rule_check'), None),
]
only = sys.argv[1:]
# 0.36.3: models with physics and without, told apart by their whole file
DAWN = os.path.join(GAME, '..', '..', '..', 'armor', '84_dawn')
with open(os.path.join(W, 'smp.txt'), 'w', encoding='mbcs') as smp:
    for f in sorted(os.listdir(DAWN)) if os.path.isdir(DAWN) else []:
        if f.lower().endswith('.nif'):
            with open(os.path.join(DAWN, f), 'rb') as nif:
                smp.write(f"{int(b'HDT Skinned Mesh Physics Object' in nif.read())}|{os.path.join(DAWN, f)}\n")
env = dict(l.split('=', 1) for l in subprocess.run(f'cmd /c "call "{VC}" >nul 2>&1 && set"', capture_output=True, text=True).stdout.splitlines() if '=' in l)
def build(t):
    name, src, _ = t
    d = os.path.join(W, name); os.makedirs(d, exist_ok=True)
    r = subprocess.run(['cl', '/nologo', '/std:c++latest', '/EHsc', '/O2', '/W3', src, '/Fe:' + name + '.exe'], cwd=d, env=env, shell=True, capture_output=True, text=True, errors='replace')
    return name, r.returncode, r.stdout
def run(job):
    name, args = job
    t0 = time.time()
    try:
        r = subprocess.run([os.path.join(W, name, name + '.exe'), *args], cwd=os.path.join(W, name), capture_output=True, text=True, errors='replace', timeout=1500)
        out = r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        out = 'TOO LONG'
    return name, args, out, time.time() - t0
tests = [t for t in TESTS if not only or t[0] in only]
fail = []
with ThreadPoolExecutor(int(os.environ.get("PAD_JOBS", "4"))) as ex:
    for name, code, out in ex.map(build, tests):
        if code:
            fail.append(name + ' build'); print(name, 'DOES NOT BUILD\n', out[-1500:])
    if any(t[0] == 'rule_check' for t in tests):
        for f in ('python.tsv', 'sample.jsonl'):
            shutil.copy(V(f), W)
    jobs = [(t[0], a) for t in tests for a in (t[2] or [[V('meshes.bin'), os.path.join(W, 'cpp.tsv'), os.path.join(W, 'timing.tsv'), '--body=' + V('body.bin')]])]
    for name, args, out, s in ex.map(run, jobs):
        if name == 'rule_check':
            out = subprocess.run([sys.executable, T('rule_compare.py'), W], capture_output=True, text=True, errors='replace').stdout
            ok = '(100.00 %)' in out
            ok = ok and 'identical' in out
        else:
            ok = 'ALL OK' in out
        ok = ok and 'no armour' not in out
        print(f"{'ok ' if ok else 'BAD'} {name} {os.path.basename(args[0]) if args else ''} {' '.join(args[1:]) if name == 'damage' else ''} ({s:.0f} s)", flush=True)
        if not ok:
            fail.append(name); print(out[-1200:])
if not only:
    for f, good in (('fr_check.py', 'TOUT EST TRADUIT'), (os.path.join('address_test', 'ids.py'), 'ALL OK')):
        out = subprocess.run([sys.executable, '-X', 'utf8', T(f)], capture_output=True, text=True, errors='replace').stdout
        print(('ok ' if good in out else 'BAD') + ' ' + f + ' : ' + (out.strip().splitlines() or ['no answer'])[0])
        if good not in out:
            fail.append(f); print(out[-1500:])
print('FAILED: ' + ', '.join(fail) if fail else 'EVERYTHING PASSED')
sys.exit(1 if fail else 0)
