r"""Procedural Armor Destruction - compares python.tsv (pad_rule.py) and cpp.tsv (the plugin's Rule.h via rule_check),
and sums up timing.tsv. Usage: py rule_compare.py <dir>   -> prints a report, writes <dir>\differences.tsv"""
import os
import statistics
import sys


def load(path):
    rows = {}
    for line in open(path, encoding='utf-8', errors='replace'):
        f = line.rstrip('\n').split('\t')
        if len(f) < 8:
            continue
        rows[(f[0].lower(), int(f[1]), int(f[3]))] = (f[2], int(f[4]), int(f[5]), float(f[6]), int(f[7]))
    return rows


def main():
    d = sys.argv[1]
    py, cp = load(os.path.join(d, 'python.tsv')), load(os.path.join(d, 'cpp.tsv'))
    keys = set(py) | set(cp)
    same = only_py = only_cpp = sel_diff = kept_diff = 0
    cov_gap = []
    with open(os.path.join(d, 'differences.tsv'), 'w', encoding='utf-8') as out:
        out.write('what\tpath\tshape\tzone\tpython (tris, sum, cov, kept)\tc++ (tris, sum, cov, kept)\n')
        for k in sorted(keys):
            a, b = py.get(k), cp.get(k)
            what = None
            if a and not b:
                only_py += 1
                what = 'python only'
            elif b and not a:
                only_cpp += 1
                what = 'c++ only'
            else:
                cov_gap.append(abs(a[3] - b[3]))
                if (a[1], a[2]) != (b[1], b[2]):
                    sel_diff += 1
                    what = 'selection differs'
                elif a[4] != b[4]:
                    kept_diff += 1
                    what = 'kept differs'
                else:
                    same += 1
            if what:
                name = (a or b)[0]
                out.write(f'{what}\t{k[0]}\t{name}\t{k[2]}\t{a[1:] if a else "-"}\t{b[1:] if b else "-"}\n')
    total = len(keys)
    print(f'parts compared (mesh part x zone): {total}')
    print(f'  identical (same triangles, same verdict): {same} ({100 * same / max(1, total):.2f} %)')
    print(f'  found by Python only: {only_py}, by C++ only: {only_cpp}')
    print(f'  same part, other triangles: {sel_diff}')
    print(f'  same triangles, other verdict (something under it): {kept_diff}')
    if cov_gap:
        print(f'  coverage gap: mean {statistics.mean(cov_gap):.4f}, max {max(cov_gap):.4f}')
    tpath = os.path.join(d, 'timing.tsv')
    if os.path.exists(tpath):
        rows = []
        for line in open(tpath, encoding='utf-8', errors='replace').readlines()[1:]:
            f = line.rstrip('\n').split('\t')
            extra = tuple(float(x) for x in f[7:10]) if len(f) >= 10 else (0.0, 0.0, 0.0)
            rows.append((f[0], int(f[1]), int(f[2]), int(f[3]), float(f[5]), float(f[6])) + extra)
        if rows:
            cold = sorted(r[4] for r in rows)
            warm = sorted(r[5] for r in rows)
            q = lambda xs, p: xs[min(len(xs) - 1, int(p * len(xs)))]  # noqa: E731
            print(f'\ncost of one blow that breaks a zone (rule only), {len(rows)} meshes:')
            print(f'  first time (mesh not cached): median {q(cold, .5):.2f} ms, 95 % under {q(cold, .95):.2f} ms, max {cold[-1]:.2f} ms')
            print(f'  cached:                        median {q(warm, .5):.2f} ms, 95 % under {q(warm, .95):.2f} ms, max {warm[-1]:.2f} ms')
            print(f'  over 5 ms first time: {sum(1 for c in cold if c > 5)}; cached: {sum(1 for c in warm if c > 5)}')
            first = sorted(r[4] + r[6] + r[7] + r[8] for r in rows)  # rule + reading + lists/copy + dents, mesh not cached
            later = sorted(r[5] + r[7] + r[8] for r in rows)         # cached: rule + lists/copy + dents
            print('\nwhole blow, CPU side (rule + reading + lists and copy + 24 dents; GPU buffers not counted):')
            print(f'  first time: median {q(first, .5):.2f} ms, 95 % under {q(first, .95):.2f} ms, max {first[-1]:.2f} ms, over 5 ms: {sum(1 for c in first if c > 5)}')
            print(f'  cached:     median {q(later, .5):.2f} ms, 95 % under {q(later, .95):.2f} ms, max {later[-1]:.2f} ms, over 5 ms: {sum(1 for c in later if c > 5)}')
            for r in sorted(rows, key=lambda r: -(r[5] + r[7] + r[8]))[:8]:
                print(f'    cached {r[5] + r[7] + r[8]:6.2f} ms (rule {r[5]:.2f}, lists {r[7]:.2f}, dents {r[8]:.2f})  {r[2]:6d} verts  {os.path.basename(r[0])}')
            for r in sorted(rows, key=lambda r: -r[4])[:8]:
                print(f'    {r[4]:7.2f} / {r[5]:6.2f} ms  {r[2]:6d} verts {r[3]:6d} tris  {r[1]} parts  {os.path.basename(r[0])}  ({r[0].split(os.sep)[-3] if os.sep in r[0] else ""})')


if __name__ == '__main__':
    main()
