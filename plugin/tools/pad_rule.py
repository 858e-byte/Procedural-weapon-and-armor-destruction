r"""Procedural Armor Destruction - the part rule, in Python (same as src\Cut.cpp): which separate pieces of a worn mesh
come off when one zone of it breaks. Used by plate_survey.py and preview_blender.py. Only reads nifs (pynifly).

Zones (bit order, as Cut::Zone): 0 left shoulder, 1 right shoulder, 2 left arm, 3 right arm, 4 left thigh, 5 right thigh,
6 left leg, 7 right leg.
A part of zone z: a piece of the mesh that touches nothing else (vertices at the same place count as one), with at least
WEIGHT_SHARE of its weight on z's bones, at most OTHER_MAX on the same zone of the other side, and not too much of the
mesh (MAX_SHARE; HALF_SHARE when the piece is the zone's own armour: gauntlets for arms, boots for legs, or a mesh named
for it). Shoulders: the centre no lower than BELOW_JOINT under the shoulder joint (rest pose)."""
import math
import os
import re
import sys

ADD = r'H:\sbx\CLAUDE\MODS-STUDY\family-scene-framework\studio\_profile\scripts\addons\io_scene_nifly'
if ADD not in sys.path:
    sys.path.insert(0, ADD)
from pyn import pynifly as pn  # noqa: E402

WEIGHT_SHARE, OTHER_MAX, BELOW_JOINT, MAX_SHARE, HALF_SHARE = 0.35, 0.10, 10.0, 0.35, 0.65
MIN_PART_SIZE, MIN_PART_SHARE = 8.0, 0.15  # a zone's parts dropped when smaller than this AND than this share of the mesh; as Rule.h
WELD_SHARE, WELD_OTHER = 0.85, 0.05  # welded option: a triangle whose three corners are this much on the zone
SKIN = ('cbbe', '3ba', 'body', 'ube', 'himbo', 'bhunp')
ZONE_NAMES = ('left shoulder', 'right shoulder', 'left arm', 'right arm', 'left thigh', 'right thigh', 'left leg', 'right leg')
CHAINS = (
    ('Clavicle', 'UpperArm', 'Upperarm', 'Pauldron', 'Shoulder'),  # shoulder
    ('Forearm', 'Hand', 'Finger', 'Thumb', 'Index', 'Middle', 'Ring', 'Pinky'),  # arm
    ('Thigh',),  # thigh
    ('Calf', 'Foot', 'Toe'),  # leg
)
DEDICATED = (('pauldron', 'shoulder', 'spaulder'), ('gauntlet', 'glove', 'vambrace', 'bracer', 'hand'), ('tasset', 'faulds', 'thigh'),
             ('boot', 'greave', 'shoe', 'feet', 'foot'))
_loaded = False


def load():
    global _loaded
    if not _loaded:
        pn.NifFile.Load(os.path.join(ADD, 'NiflyDLL.dll'))
        _loaded = True


def zone_of(bone):
    left = ' L ' in bone or '[L' in bone
    right = ' R ' in bone or '[R' in bone
    if left == right:
        return -1
    for c, words in enumerate(CHAINS):
        if any(w in bone for w in words):
            # "UpperarmTwist" / "ForearmTwist" are found by their chain word; Forearm must not match Upperarm
            return 2 * c + (0 if left else 1)
    return -1


def is_skin(shape):
    """the body inside an armour: its material is skin (shader type 5, or 4 = face). The name only when there is no shader:
    up to 0.9.1 any name with "body" in it was skin, and 52 of 67 such shapes are armour (studded, wolf, bodysuits)"""
    try:
        return int(shape.shader.properties.Shader_Type) in (4, 5)
    except Exception:  # noqa: BLE001 - no shader
        return any(k in shape.name.lower() for k in SKIN)


def is_collision(name):
    """a physics shape, never drawn (as Rule.h IsCollisionName): "Belt Col", "BagCol", "Proxy", "VirtualGround"; "Collar" is not one"""
    for w in re.split('[^a-z]+', name.lower()):
        if w in ('collision', 'collisions', 'collider', 'proxy') or w.startswith('virtual') or w.endswith('col') or w.endswith('collision'):
            return True
    return False


def shoulder_joint(shape, side):
    L = 'L' if side == 0 else 'R'
    for b in (f'NPC {L} UpperArm [{L}Uar]', f'NPC {L} UpperarmTwist1 [{L}Ut1]', f'NPC {L} UpperarmTwist2 [{L}Ut2]', f'NPC {L} Clavicle [{L}Clv]'):
        if b in shape.bone_names:
            t = shape.get_shape_skin_to_bone(b)
            if t is not None:
                r, s = t.rotation, t.scale or 1.0
                return [-(r[0][i] * t.translation[0] + r[1][i] * t.translation[1] + r[2][i] * t.translation[2]) / s for i in range(3)]
    return None


def _find(p, x):
    while p[x] != x:
        p[x] = p[p[x]]
        x = p[x]
    return x


def parts(shape, piece_kind='', welded=False):
    """{zone: set of triangle indices} for every zone with parts. piece_kind: 'hands', 'feet' or '' (from the armour's slots)"""
    verts, tris = shape.verts, shape.tris
    nv = len(verts)
    zw = [[0.0] * nv for _ in range(8)]
    for bone, lst in shape.bone_weights.items():
        z = zone_of(bone)
        if z >= 0:
            for v, w in lst:
                zw[z][v] += w
    p = list(range(nv))
    for a, b, c in tris:
        p[_find(p, a)] = _find(p, b)
        p[_find(p, b)] = _find(p, c)
    seen = {}
    for v in range(nv):
        key = tuple(round(x * 50) for x in verts[v])
        if key in seen:
            p[_find(p, v)] = _find(p, seen[key])
        else:
            seen[key] = v
    roots = [_find(p, v) for v in range(nv)]
    pieces = {}
    for v in range(nv):
        d = pieces.setdefault(roots[v], {'w': [0.0] * 8, 'z': 0.0, 'n': 0, 't': 0, 'lo': [1e30] * 3, 'hi': [-1e30] * 3})
        for z in range(8):
            d['w'][z] += zw[z][v]
        d['z'] += verts[v][2]
        d['n'] += 1
        for k in range(3):
            d['lo'][k] = min(d['lo'][k], verts[v][k])
            d['hi'][k] = max(d['hi'][k], verts[v][k])
    for a, b, c in tris:
        pieces[roots[a]]['t'] += 1
    name = shape.name.lower()
    out = {}
    joints = [shoulder_joint(shape, 0), shoulder_joint(shape, 1)]
    for z in range(8):
        chain = z // 2
        dedicated = any(k in name for k in DEDICATED[chain]) or (piece_kind == 'hands' and chain == 1) or (piece_kind == 'feet' and chain == 3)
        limit = HALF_SHARE if dedicated else MAX_SHARE
        if chain in (0, 2) and any(k in name for k in DEDICATED[chain]):
            limit = 1.0  # 0.9.2: a 3D part that IS the pauldron (hide, ebony mail): what is under it is in the others
        if chain == 0 and joints[z % 2] is None:
            continue
        chosen = set()
        for root, d in pieces.items():
            if not d['t']:
                continue
            share, other = d['w'][z] / d['n'], d['w'][z ^ 1] / d['n']
            if share < WEIGHT_SHARE or other > OTHER_MAX or d['t'] > len(tris) * limit:
                continue
            if chain == 0 and d['z'] / d['n'] < joints[z % 2][2] - BELOW_JOINT:
                continue
            chosen.add(root)
        if chosen and MIN_PART_SIZE > 0:
            # everything the zone takes off, together, must be big enough (a lone buckle or ring is not a pauldron)
            lo = [min(pieces[r]['lo'][k] for r in chosen) for k in range(3)]
            hi = [max(pieces[r]['hi'][k] for r in chosen) for k in range(3)]
            size = max(hi[k] - lo[k] for k in range(3))
            mesh = max(max(v[k] for v in verts) - min(v[k] for v in verts) for k in range(3))
            if size < MIN_PART_SIZE and size < MIN_PART_SHARE * mesh:
                chosen = set()
        if chosen:
            out[z] = {t for t, (a, b, c) in enumerate(tris) if roots[a] in chosen}
        elif welded is True or (welded and chain in welded):  # welded: True (every zone) or the chains it applies to (0.9.0)
            # no separate part: the triangles whose three corners all sit on the zone (a jagged edge, but only where the
            # covered() check later finds something under them)
            sel = set()
            for t, tri in enumerate(tris):
                if all(zw[z][v] >= WELD_SHARE and zw[z ^ 1][v] <= WELD_OTHER for v in tri):
                    if chain == 0 and sum(verts[v][2] for v in tri) / 3 < joints[z % 2][2] - BELOW_JOINT:
                        continue
                    sel.add(t)
            if sel and len(sel) <= len(tris) * MAX_SHARE:
                out[z] = sel
    return out


def piece_kind_of_path(path):
    n = os.path.basename(path).lower()
    if any(k in n for k in ('gauntlet', 'glove', 'hand', 'bracer', 'vambrace')):
        return 'hands'
    if any(k in n for k in ('boot', 'shoe', 'feet', 'foot', 'greave')):
        return 'feet'
    return ''


COVER_RADIUS, COVER_MIN = 6.0, 0.5


def covered(shapes_parts, shapes):
    """drops the parts with nothing under them (a gauntlet that is the hand itself, a sleeve with no arm under it):
    shapes_parts = {shape name: {zone: tris}} from parts(); returns the same, filtered, and {(name, zone): coverage}.
    Under = a vertex of what stays (every shape of the nif, body included, minus all the parts) within COVER_RADIUS."""
    import math
    removed = {n: set().union(*z.values()) if z else set() for n, z in shapes_parts.items()}
    grid = {}
    R = COVER_RADIUS
    for s in shapes:
        gone = removed.get(s.name, set())
        keep = set()
        for t, tri in enumerate(s.tris):
            if t not in gone:
                keep.update(tri)
        for v in keep:
            p = s.verts[v]
            grid.setdefault(tuple(int(math.floor(c / R)) for c in p), []).append(p)

    def near(p):
        g = tuple(int(math.floor(c / R)) for c in p)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for q in grid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        if (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2 + (q[2] - p[2]) ** 2 <= R * R:
                            return True
        return False

    out, cov = {}, {}
    by_name = {s.name: s for s in shapes}
    for n, zones in shapes_parts.items():
        s = by_name[n]
        out[n] = {}
        for z, sel in zones.items():
            vs = sorted({v for t in sel for v in s.tris[t]})
            sample = vs[::max(1, len(vs) // 200)]
            c = sum(near(s.verts[v]) for v in sample) / max(1, len(sample))
            cov[(n, z)] = c
            if c >= COVER_MIN:
                out[n][z] = sel
    return out, cov


# ---------------------------------------------------------------- 0.9.2: plates welded to the rest, cut where skin is under
PLATE_WEIGHT, PLATE_OTHER = 0.5, 0.05   # a vertex on the zone's bones
PLATE_LATERAL = 1.5                     # the skin is right under it: this far aside at most
PLATE_LOW, PLATE_HIGH = 0.3, 12.0       # how high above the skin
PLATE_MEDIAN = 1.2                      # the whole cut-out: at least this high on the median (a tight sleeve: 0.5 to 1)
PLATE_RINGS = 2                         # the skin goes on for this many rings of vertices around (never a hole on nothing)
PLATE_MIN_TRIS, PLATE_MIN_SIZE = 12, 8.0


def _weld(verts):
    """the index of the first vertex at the same place, for each vertex"""
    seen, out = {}, []
    for i, v in enumerate(verts):
        out.append(seen.setdefault(tuple(math.floor(x * 50 + 0.5) for x in v), i))
    return out


LOW_BELOW, LOW_PART, LOW_MIN = 4.0, 0.30, 0.40  # a separate shoulder part that goes down the arm: what is this far under the
# joint, when at least this share of it, must have this much behind it
CHIP_THROUGH = 0.20  # a chip stays on when one would see through the piece behind more than this share of it
BODY_FAR, BODY_OUT, BODY_JOIN, BODY_RINGS = 10.0, 1.0, 1.5, 3  # the actor's own body shown under a part (0.9.4)
BODY_MIN, BODY_BARE = 0.40, 0.15
HOLE_MAX, HOLE_NEED = 0.03, 20  # 0.9.5: the share of the limb under a part that nothing else covers; good parts: 0.00 to 0.01
BEYOND_FAR, BEYOND_MAX = 7.0, 0.10  # an arm or leg part that goes on past the body (it is the hand or the foot too) stays
TEAR_FAR = 8.0  # a tear opens only on a surface this near behind it
EDGE_FAR, EDGE_MAX = 10.0, 8   # more than this many vertices of the skin's cut edge left bare: the part stays (an arm would float)
UNDER_FAR, UNDER_MIN = (8.0, 4.0), (0.40, 0.35)  # a surface one would see (its front) straight behind this share of the part, at
# least: shoulders and thighs, then arms and legs (nearer: the limb itself). Set on 17 armours judged by eye, 09/12.


class Rays:
    """triangles of several shapes, for rays"""

    def __init__(self, shapes):
        import numpy as np
        self.np = np
        a, b, c, self.first = [], [], [], {}
        n = 0
        for i, s in enumerate(shapes):
            self.first[i] = n
            v, tr = np.array(s.verts, float).reshape(-1, 3), np.array(s.tris, int).reshape(-1, 3)
            a.append(v[tr[:, 0]]), b.append(v[tr[:, 1]]), c.append(v[tr[:, 2]])
            n += len(tr)
        self.a = np.vstack(a)
        self.u, self.v = np.vstack(b) - self.a, np.vstack(c) - self.a
        self.n = np.cross(self.u, self.v)
        ln = np.linalg.norm(self.n, axis=1)
        self.flat = ln < 1e-9
        self.unit = self.n / np.maximum(ln, 1e-9)[:, None]
        self.mid = self.a + (self.u + self.v) / 3
        self.reach = np.sqrt(np.maximum(((self.a - self.mid) ** 2).sum(1), np.maximum(((self.a + self.u - self.mid) ** 2).sum(1), ((self.a + self.v - self.mid) ** 2).sum(1))))
        self.n_tris = n
        self.all = np.ones(n, bool)

    def points(self, k):
        """four points of a triangle: its middle, and near each corner; the middle alone when it is tiny"""
        if self.reach[k] < 0.75:
            return [self.mid[k]]
        a, u, v, m = self.a[k], self.u[k], self.v[k], self.mid[k]
        return [m] + [c * 0.9 + m * 0.1 for c in (a, a + u, a + v)]

    def cast(self, o, d, use, near, far, front=False, seen=False):
        """whether one of the triangles of `use` (a mask) is hit"""
        np = self.np
        rel = self.mid - o
        along = rel @ d
        ok = use & (along > near - self.reach) & (along < far + self.reach) & ((rel ** 2).sum(1) - along ** 2 <= (self.reach + 1e-3) ** 2)
        if seen:  # only surfaces facing away from where the ray comes from: from the body, what one sees from outside
            ok &= self.unit @ d > 0.05
        k = np.nonzero(ok)[0]
        if not len(k):
            return False
        u, v = self.u[k], self.v[k]
        pv = np.cross(d, v)
        det = (u * pv).sum(1)
        good = np.abs(det) > 1e-9
        inv = 1.0 / np.where(good, det, 1.0)
        tv = o - self.a[k]
        x = (tv * pv).sum(1) * inv
        q = np.cross(tv, u)
        y = (q @ d) * inv
        r = (v * q).sum(1) * inv
        good &= (x >= 0) & (y >= 0) & (x + y <= 1) & (r > near) & (r < far)
        if front:  # only triangles facing where the ray comes from: the game draws no back
            good &= det > 0
        return bool(good.any())


def bare_edge(rays, skin, mine, stays):
    """how many vertices of the skin's own cut edge (an arm that stops inside a sleeve) only the part `mine` hides: taken
    off, one would see the arm stop in the air. Looked at straight out from the skin."""
    np = rays.np
    n = 0
    for p, d, ring in zip(skin.pos, skin.nrm, skin.ring):
        if ring == 0:
            o, d = np.array(p), np.array(d)
            n += rays.cast(o, d, mine, 0.0, EDGE_FAR) and not rays.cast(o, d, stays, 0.02, EDGE_FAR)
    return n


def through(rays, part, off):
    """the share of a part's outer triangles behind which only backs of what stays are found: one would see through"""
    n = bad = 0
    for k in part[::max(1, len(part) // 100)]:
        if rays.flat[k] or rays.cast(rays.mid[k], rays.unit[k], off, 0.05, 25.0):
            continue
        n += 1
        d = -rays.unit[k]
        bad += rays.cast(rays.mid[k], d, ~off, 0.0, 25.0) and not rays.cast(rays.mid[k], d, ~off, 0.0, 25.0, True)
    return bad / n if n else 0.0


class Skin:
    """the body shapes of a nif: vertices, normals, and how many rings each vertex is from the edge of the skin"""

    def __init__(self, shapes):
        self.pos, self.nrm, self.ring = [], [], []
        for s in shapes:
            if not s.tris:
                continue
            w = _weld(s.verts)
            n = [[0.0, 0.0, 0.0] for _ in s.verts]
            edges, around = {}, {}
            for tri in s.tris:
                a, b, c = (w[i] for i in tri)
                if a == b or b == c or a == c:
                    continue
                A, B, C = s.verts[a], s.verts[b], s.verts[c]
                u, v = [B[k] - A[k] for k in range(3)], [C[k] - A[k] for k in range(3)]
                f = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                for i in (a, b, c):
                    for k in range(3):
                        n[i][k] += f[k]
                for i, j in ((a, b), (b, c), (c, a)):
                    e = (min(i, j), max(i, j))
                    edges[e] = edges.get(e, 0) + 1
                    around.setdefault(i, set()).add(j)
                    around.setdefault(j, set()).add(i)
            ring = {i: 99 for i in around}
            front = {i for e, k in edges.items() if k == 1 for i in e}
            for r in range(PLATE_RINGS + 1):
                for i in front:
                    ring[i] = r
                front = {j for i in front for j in around[i] if ring[j] == 99}
            for i in sorted(around):
                ln = math.sqrt(sum(x * x for x in n[i]))
                if ln > 1e-9:
                    self.pos.append(s.verts[i])
                    self.nrm.append([x / ln for x in n[i]])
                    self.ring.append(ring[i])
        self.tree = None

    def under(self, p):
        """(height above the skin, there is skin right under) for a point"""
        if not self.pos:
            return 0.0, False
        if self.tree is None:
            try:
                from scipy.spatial import cKDTree
                tree = cKDTree(self.pos)
                self.tree = lambda q: int(tree.query(q)[1])
            except ImportError:  # inside Blender
                from mathutils.kdtree import KDTree
                tree = KDTree(len(self.pos))
                for k, q in enumerate(self.pos):
                    tree.insert(q, k)
                tree.balance()
                self.tree = lambda q: tree.find(q)[1]
        i = self.tree(p)
        o = [p[k] - self.pos[i][k] for k in range(3)]
        h = sum(o[k] * self.nrm[i][k] for k in range(3))
        lat = math.sqrt(max(0.0, sum(x * x for x in o) - h * h))
        return h, lat <= PLATE_LATERAL and self.ring[i] >= PLATE_RINGS


def _groups(tris, w, inside):
    """the triangles of `inside` in groups that share a corner (welded vertices)"""
    p = {}
    for t in inside:
        for i in tris[t]:
            p.setdefault(w[i], w[i])
    for t in inside:
        a, b, c = (w[i] for i in tris[t])
        p[_find(p, a)] = _find(p, b)
        p[_find(p, b)] = _find(p, c)
    g = {}
    for t in inside:
        g.setdefault(_find(p, w[tris[t][0]]), []).append(t)
    return list(g.values())


def plates(shape, zones, skin):
    """{zone: set of triangles}: for each zone of `zones` (those with no separate part), the piece of plate to cut out"""
    verts, tris = shape.verts, shape.tris
    if not tris:
        return {}
    zw = [[0.0] * len(verts) for _ in range(8)]
    for bone, lst in shape.bone_weights.items():
        z = zone_of(bone)
        if z >= 0:
            for v, x in lst:
                zw[z][v] += x
    w = _weld(verts)
    edge = {}
    for t, tri in enumerate(tris):
        for i, j in ((0, 1), (1, 2), (2, 0)):
            a, b = w[tri[i]], w[tri[j]]
            if a != b:
                edge.setdefault((min(a, b), max(a, b)), []).append(t)
    beside = [[] for _ in tris]
    for ts in edge.values():
        for t in ts:
            beside[t] += [o for o in ts if o != t]
    out = {}
    for z in zones:
        joint = shoulder_joint(shape, z % 2) if z < 2 else None
        if z < 2 and joint is None:
            continue
        height, good = {}, {}

        def look(v):  # under this vertex
            if w[v] not in height:
                height[w[v]], good[w[v]] = skin.under(verts[w[v]])
                good[w[v]] = good[w[v]] and PLATE_LOW <= height[w[v]] <= PLATE_HIGH
            return good[w[v]]
        sel = set()
        for t, tri in enumerate(tris):
            if not all(zw[z][v] >= PLATE_WEIGHT and zw[z ^ 1][v] <= PLATE_OTHER for v in tri):
                continue
            if z < 2 and sum(verts[v][2] for v in tri) / 3 < joint[2] - BELOW_JOINT:
                continue
            if all(look(v) for v in tri):
                sel.add(t)
        # a cleaner edge: notches filled, teeth taken back (twice)
        for _ in range(2):
            near = {o for t in sel for o in beside[t]} - sel
            add = {t for t in near if sum(o in sel for o in beside[t]) >= 2 and all(look(v) and zw[z ^ 1][v] <= PLATE_OTHER for v in tris[t])}
            sel |= add
            sel -= {t for t in sel if sum(o in sel for o in beside[t]) <= 1 and len(beside[t]) >= 2}
        keep = set()
        for g in _groups(tris, w, sorted(sel)):
            if len(g) >= PLATE_MIN_TRIS:
                keep |= set(g)
        if not keep:
            continue
        # bits of the mesh that would be left hanging in the air go too
        whole = {}
        for k, g in enumerate(_groups(tris, w, range(len(tris)))):
            for t in g:
                whole[t] = (k, len(g))
        touched = {whole[t][0] for t in keep}
        rest = _groups(tris, w, [t for t in range(len(tris)) if t not in keep])
        largest = {}
        for g in rest:
            k = whole[g[0]][0]
            largest[k] = max(largest.get(k, 0), len(g))
        loose = [g for g in rest if whole[g[0]][0] in touched and len(g) < largest[whole[g[0]][0]] and len(g) <= len(keep) * 0.5]
        for g in loose:
            keep |= set(g)
        # small separate bits on the plate (a rivet, a fringe) go with it
        kv = [verts[v] for v in sorted({w[v] for t in keep for v in tris[t]})]
        for g in rest:
            if whole[g[0]][0] in touched or len(g) > len(keep) * 0.5:
                continue
            gv = sorted({w[v] for t in g for v in tris[t]})
            if sum(zw[z][v] for v in gv) / len(gv) >= PLATE_WEIGHT and all(any(sum((verts[v][k] - q[k]) ** 2 for k in range(3)) <= 9.0 for q in kv) for v in gv):
                keep |= set(g)
        vs = sorted({w[v] for t in keep for v in tris[t]})
        size = max(max(verts[v][k] for v in vs) - min(verts[v][k] for v in vs) for k in range(3))
        hs = sorted(height[v] for v in vs if good.get(v)) or [0.0]
        if size < PLATE_MIN_SIZE or hs[len(hs) // 2] < PLATE_MEDIAN or len(keep) > len(tris) * MAX_SHARE:
            continue
        out[z] = keep
    return out


def under_share(rays, mine, far, low=None):
    """the share of the part's outer triangles (about 200 looked at) with a surface that stays straight behind them"""
    np = rays.np
    k = np.nonzero(mine)[0]
    stays = ~mine
    n = h = ln = lh = 0
    for i in k[::max(1, len(k) // 200)]:
        if rays.flat[i] or rays.cast(rays.mid[i], rays.unit[i], mine, 0.05, 25.0):
            continue
        n += 1
        hit = rays.cast(rays.mid[i], -rays.unit[i], stays, 0.0, far, True)
        h += hit
        if low is not None and rays.mid[i][2] < low:
            ln += 1
            lh += hit
    if ln and ln >= LOW_PART * n and lh < LOW_MIN * ln:
        return 0.0  # 0.9.3: the top lies on the shoulder, but the arm is the part itself: it would be gone below
    return h / n if n else 0.0


_body_rays = {}
_body_skins = {}  # 0.16.3: the naked body as the skin, for welded plates on an armour with none


def body_rays(body):
    if id(body) not in _body_rays:
        _body_rays[id(body)] = (Rays([body]), body)
    return _body_rays[id(body)][0]


class Piece:
    """0.9.2: a worn piece (the skinned shapes of a nif, no collision shapes), asked zone by zone what comes off"""

    def __init__(self, shapes, kind=''):
        self.shapes, self.kind = shapes, kind
        self.is_skin = [is_skin(s) for s in shapes]
        self.parts = [{} if k else parts(s, kind) for s, k in zip(shapes, self.is_skin)]
        self.rays = Rays(shapes) if shapes else None
        self.skin = Skin([s for s, k in zip(shapes, self.is_skin) if k])

    def body(self, z, body, sel=None):
        """0.9.4: a separate part kept by the checks, taken off all the same with the actor's own body shown in its place:
        ([triangles per shape], triangles of `body` to show, how), or ([], set(), why not). body: the naked body's shape.
        Shown: the skin right under the part, and three more rings of it where the armour that stays hides them.
        0.16.3: sel, the part when it is not a separate one (a welded plate)."""
        np = self.rays.np
        if sel is None:
            sel = [p.get(z, set()) for p in self.parts]
        if not any(sel):
            return [], set(), 'no separate part'
        mine = ~self.rays.all
        for i, q in enumerate(sel):
            mine[[self.rays.first[i] + t for t in q]] = True
        pts = self.rays.mid[mine]
        lo, hi = pts.min(0) - BODY_FAR, pts.max(0) + BODY_FAR
        b = body_rays(body)
        near = np.nonzero(((b.mid > lo) & (b.mid < hi)).all(1) & ~b.flat)[0]
        under = {int(k): self.rays.cast(b.mid[k], b.unit[k], mine, -BODY_OUT, BODY_FAR) for k in near}
        show = {k for k, v in under.items() if v}
        if len(show) < 20:
            return [], set(), 'the body is not under it'
        w = _weld(body.verts)
        at = {}
        for k in near:
            for v in body.tris[k]:
                at.setdefault(w[v], []).append(int(k))
        front = set(show)
        for _ in range(BODY_RINGS):
            ring = {o for k in front for v in body.tris[k] for o in at[w[v]]} - show
            front = {k for k in ring if self.rays.cast(b.mid[k], b.unit[k], ~mine, 0.0, BODY_FAR)}
            show |= front
        # looked at again, with the body there
        whole = Rays(self.shapes + [body])
        off = np.concatenate([mine, np.zeros(b.n_tris, bool)])
        there = np.concatenate([~mine, np.isin(np.arange(b.n_tris), list(show))])
        k = np.nonzero(mine)[0]
        n = h = 0
        for i in k[::max(1, len(k) // 200)]:
            if whole.flat[i] or whole.cast(whole.mid[i], whole.unit[i], off, 0.05, 25.0):
                continue
            n += 1
            h += whole.cast(whole.mid[i], -whole.unit[i], there, 0.0, UNDER_FAR[0], True)
        share = h / n if n else 0.0
        # the edge of what is shown, where neither the armour nor the armour's own skin goes on from it
        edges = {}
        for t in show:
            c = [w[v] for v in body.tris[t]]
            for i, j in ((0, 1), (1, 2), (2, 0)):
                e = (min(c[i], c[j]), max(c[i], c[j]))
                edges[e] = edges.get(e, 0) + 1
        full = {}
        for tri in body.tris:
            c = [w[v] for v in tri]
            for i, j in ((0, 1), (1, 2), (2, 0)):
                e = (min(c[i], c[j]), max(c[i], c[j]))
                full[e] = full.get(e, 0) + 1
        ends = {v for e, c in full.items() if c == 1 for v in e}  # wrists, ankles, neck: hands, feet and head go on from there
        rim = {v for e, c in edges.items() if c == 1 for v in e} - ends
        nrm = {}
        for t in show:
            for v in body.tris[t]:
                nrm[w[v]] = nrm.get(w[v], 0) + b.unit[t]
        bare = 0
        for v in rim:
            p0 = np.array(body.verts[v])
            d = nrm[v] / max(np.linalg.norm(nrm[v]), 1e-9)
            if not self.rays.cast(p0, d, ~mine, -BODY_JOIN, BODY_FAR):
                bare += 1
        bare_share = bare / max(1, len(rim))
        how = f'{share:.2f} behind it, {bare} of {len(rim)} rim vertices bare'
        if share < BODY_MIN or bare_share > BODY_BARE:
            return [], set(), 'kept: ' + how
        return sel, show, 'body: ' + how

    def hole(self, z, body):
        """0.9.5: of the naked body right under the part, the share (by area) that nothing would cover any more: neither
        armour nor the armour's own skin, seen from outside. None when the body is not under the part."""
        np = self.rays.np
        mine = ~self.rays.all
        for i, p in enumerate(self.parts):
            mine[[self.rays.first[i] + t for t in p.get(z, ())]] = True
        pts = self.rays.mid[mine]
        lo, hi = pts.min(0) - BODY_FAR, pts.max(0) + BODY_FAR
        b = body_rays(body)
        near = np.nonzero(((b.mid > lo) & (b.mid < hi)).all(1) & ~b.flat)[0]
        n, total, bare = 0, 0.0, 0.0
        for k in near[::max(1, len(near) // 1500)]:
            if self.rays.cast(b.mid[k], b.unit[k], mine, -BODY_OUT, BODY_FAR):
                area = float(np.linalg.norm(b.n[k]))
                n += 1
                total += area
                if not self.rays.cast(b.mid[k], b.unit[k], ~mine, -3.0, BODY_FAR, seen=True):
                    bare += area
        return bare / total if n >= HOLE_NEED else None

    def beyond(self, z, body):
        """the share of the part's triangles further than BEYOND_FAR from every vertex of the body (about 300 looked at)"""
        np = self.rays.np
        mine = ~self.rays.all
        for i, p in enumerate(self.parts):
            mine[[self.rays.first[i] + t for t in p.get(z, ())]] = True
        v = np.array(body.verts, float)
        k = np.nonzero(mine)[0]
        k = k[::max(1, len(k) // 300)]
        return sum(((v - self.rays.mid[i]) ** 2).sum(1).min() > BEYOND_FAR ** 2 for i in k) / len(k)

    def decide(self, z, body, lend=True):
        """0.9.5, body armour: ([triangles per shape], triangles of the body to show, how). The separate parts of the zone come
        off when the body under them stays covered; else with the wearer's own body in their place; else they stay."""
        sel, what = self.zone(z)
        raw = [p.get(z, set()) for p in self.parts]
        if body is None or 'separate' not in what:
            return sel, set(), what
        none = [set() for _ in raw]
        limb = z // 2 % 2
        hole = self.hole(z, body)
        if hole is None:
            return sel, set(), what
        if hole <= HOLE_MAX and (not limb or what == 'separate'):
            return raw, set(), 'separate'
        if limb and self.beyond(z, body) > BEYOND_MAX:
            return none, set(), 'separate kept: the hand or foot itself'
        if lend:
            got, show, how = self.body(z, body)
            if show:
                return got, show, 'own body'
        return none, set(), 'separate kept: the limb would be gone'

    def plate_on_body(self, z, body):
        """0.16.3: a pauldron welded to an armour that has no skin of its own. The naked body is the skin: a true plate stands
        above it (PLATE_LOW to PLATE_HIGH, PLATE_MEDIAN on the median), a sleeve tight on the body does not (0.1 to 1). The
        plate comes off with the body shown in its place, or stays.
        STUDY ONLY, not in the plugin (Rule.h) nor called by decide(): measured on 10/12, a plate and a tight sleeve are not told
        apart below 1 unit (elven 0.61, Obsidian sleeves 0.64, tight suit 0.18), and above PLATE_MEDIAN the body check refused
        the cases seen (chitin). work/welded3, DOCUMENTATION.md section 33."""
        none = [set() for _ in self.shapes]
        if id(body) not in _body_skins:
            _body_skins[id(body)] = (Skin([body]), body)
        skin = _body_skins[id(body)][0]
        sel = [set() if k else plates(s, (z,), skin).get(z, set()) for s, k in zip(self.shapes, self.is_skin)]
        if not any(sel):
            return none, set(), 'none'
        got, show, how = self.body(z, body, sel)
        if show:
            return got, show, 'plate on own body'
        return none, set(), 'plate kept: ' + how

    def zone(self, z, welded=True):
        """([set of triangles per shape], what was decided) when zone z alone breaks"""
        sel = [p.get(z, set()) for p in self.parts]
        what = 'separate'
        if not any(sel) and welded and z < 2:
            sel = [set() if k else plates(s, (z,), self.skin).get(z, set()) for s, k in zip(self.shapes, self.is_skin)]
            what = 'plate'
        if not any(sel):
            return sel, 'none'
        mine = ~self.rays.all
        for i, q in enumerate(sel):
            mine[[self.rays.first[i] + t for t in q]] = True
        none = [set() for _ in sel]
        limb = z // 2 % 2
        low = None
        if z < 2 and what == 'separate':
            j = [shoulder_joint(s, z) for s, q in zip(self.shapes, sel) if q]
            low = j[0][2] - LOW_BELOW
        if under_share(self.rays, mine, UNDER_FAR[limb], low) < UNDER_MIN[limb]:
            return none, what + ' kept: nothing behind'
        if bare_edge(self.rays, self.skin, mine, ~mine) > EDGE_MAX:
            return none, what + ' kept: skin edge'
        return sel, what


# ---------------------------------------------------------------- 0.7: tears (cloth, leather) and chips (small pieces)
def _grid_near(points, R):
    import math
    grid = {}
    for p in points:
        grid.setdefault(tuple(int(math.floor(c / R)) for c in p), []).append(p)

    def near(p):
        g = tuple(int(math.floor(c / R)) for c in p)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for q in grid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        if (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2 + (q[2] - p[2]) ** 2 <= R * R:
                            return True
        return False
    return near


def tears(shapes, centres, radius, max_share=0.35, min_size=MIN_PART_SIZE):
    """{shape name: set of triangles} torn: triangles whose middle is within radius of a centre, kept only where what
    stays (every shape, body included, minus the tears) has something under them (COVER_RADIUS, COVER_MIN)"""
    sel = {}
    for s in shapes:
        if is_skin(s) or not s.tris:
            continue
        size = max(max(v[k] for v in s.verts) - min(v[k] for v in s.verts) for k in range(3))
        if size < min_size:
            continue  # as Cut.cpp (0.7.7): no tear on a tiny part
        hit = set()
        mids = [[(s.verts[a][i] + s.verts[b][i] + s.verts[c][i]) / 3 for i in range(3)] for a, b, c in s.tris]
        for cen in centres:  # oldest first, until max_share of the part is torn (as Cut.cpp)
            mine = {t for t, m in enumerate(mids) if (m[0] - cen[0]) ** 2 + (m[1] - cen[1]) ** 2 + (m[2] - cen[2]) ** 2 <= radius * radius}
            if mine and len(hit | mine) <= len(s.tris) * max_share:
                hit |= mine
        if hit:
            sel[s.name] = hit
    # 0.9.3: triangle by triangle, a hole only where a surface that stays is seen straight behind (up to 0.9.2: anything
    # within 6 units; one saw through the body, the skin being cut away under most armours)
    if not sel:
        return {}
    rays = Rays(shapes)
    off = ~rays.all
    for i, s in enumerate(shapes):
        off[[rays.first[i] + t for t in sel.get(s.name, ())]] = True
    out = {}
    for i, s in enumerate(shapes):
        ok = set()
        for t in sel.get(s.name, ()):
            k = rays.first[i] + t
            if not rays.flat[k] and all(rays.cast(p, -rays.unit[k], ~off, 0.0, TEAR_FAR, True) for p in rays.points(k)):
                ok.add(t)
        if ok:
            out[s.name] = ok
    return out


def chips(shapes, points, max_share=0.10, max_size=12.0):
    """{shape name: set of triangles}: for each point, the separate piece nearest to it, if small (max_share of its
    shape) and with something under it"""
    out = {}
    for s in shapes:
        if is_skin(s) or not s.tris:
            continue
        verts, tris = s.verts, s.tris
        nv = len(verts)
        p = list(range(nv))
        for a, b, c in tris:
            p[_find(p, a)] = _find(p, b)
            p[_find(p, b)] = _find(p, c)
        seen = {}
        for v in range(nv):
            key = tuple(round(x * 50) for x in verts[v])
            if key in seen:
                p[_find(p, v)] = _find(p, seen[key])
            else:
                seen[key] = v
        roots = [_find(p, v) for v in range(nv)]
        size = {}
        for a, b, c in tris:
            size[roots[a]] = size.get(roots[a], 0) + 1
        chosen = set()
        for pt in points:
            v = min(range(nv), key=lambda i: sum((verts[i][k] - pt[k]) ** 2 for k in range(3)))
            r = roots[v]
            vs = [i for i in range(nv) if roots[i] == r]
            ext = max(max(verts[i][k] for i in vs) - min(verts[i][k] for i in vs) for k in range(3))
            if size.get(r, 0) <= len(tris) * max_share and ext <= max_size:  # small (as Cut.cpp 0.7.7)
                chosen.add(r)
        if chosen:
            out[s.name] = {t for t, (a, b, c) in enumerate(tris) if roots[a] in chosen}
    # something under each chip
    stays = []
    for s in shapes:
        gone = out.get(s.name, set())
        stays += [s.verts[v] for v in {v for t, tri in enumerate(s.tris) if t not in gone for v in tri}]
    near = _grid_near(stays, COVER_RADIUS)
    for n in list(out):
        s = next(x for x in shapes if x.name == n)
        vs = sorted({v for t in out[n] for v in s.tris[t]})
        if sum(near(s.verts[v]) for v in vs) / max(1, len(vs)) < COVER_MIN:
            del out[n]
    if out:
        # 0.9.3: never a chip that opens on the inside of the piece (backs only behind it); a horn, out in the air, may go
        rays = Rays(shapes)
        off = ~rays.all
        for i, s in enumerate(shapes):
            off[[rays.first[i] + t for t in out.get(s.name, ())]] = True
        for i, s in enumerate(shapes):
            if s.name in out and through(rays, [rays.first[i] + t for t in sorted(out[s.name])], off) > CHIP_THROUGH:
                del out[s.name]
    return out
