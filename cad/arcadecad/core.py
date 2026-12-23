"""Core geometry for laser-cut enclosures.

Units: millimetres everywhere. Every part is a flat plate of thickness T described in
its own 2D frame (a, b). A Frame places that plate in 3D: world = o + a*u + b*v + t*e,
with t in [0, T]. The face at t=0 is the face the laser sees (engraving side).
"""
import math
import numpy as np
from matplotlib.path import Path as MPath

# ----------------------------------------------------------------------------- polygons

def signed_area(poly):
    a = 0.0
    n = len(poly)
    for i in range(n):
        x0, y0 = poly[i]
        x1, y1 = poly[(i + 1) % n]
        a += x0 * y1 - x1 * y0
    return a / 2.0


def clean_poly(poly, tol=1e-7):
    pts = [(float(x), float(y)) for x, y in poly]
    changed = True
    while changed and len(pts) > 3:
        changed = False
        n = len(pts)
        for i in range(n):
            p0, p1, p2 = pts[i - 1], pts[i], pts[(i + 1) % n]
            ax, ay = p1[0] - p0[0], p1[1] - p0[1]
            bx, by = p2[0] - p1[0], p2[1] - p1[1]
            la, lb = math.hypot(ax, ay), math.hypot(bx, by)
            if la < 1e-6:
                pts.pop(i); changed = True; break
            if lb < 1e-6:
                continue
            cr = (ax * by - ay * bx) / (la * lb)
            if abs(cr) < tol and (ax * bx + ay * by) > 0:
                pts.pop(i); changed = True; break
    return pts


def ccw(poly):
    return poly if signed_area(poly) > 0 else poly[::-1]


def offset_poly(poly, d):
    """Mitre offset. d>0 grows the polygon's own interior, d<0 shrinks it."""
    pts = clean_poly(poly)
    s = 1.0 if signed_area(pts) > 0 else -1.0
    P = np.array(pts)
    n = len(P)
    N = []
    for i in range(n):
        dv = P[(i + 1) % n] - P[i]
        L = math.hypot(*dv)
        N.append(np.array([dv[1], -dv[0]]) / L * s)   # outward normal
    out = []
    for i in range(n):
        n0, n1 = N[i - 1], N[i]
        k = 1.0 + n0 @ n1
        if k < 1e-6:
            raise ValueError("spike in polygon offset")
        out.append(tuple(P[i] + d * (n0 + n1) / k))
    return out


def circle_poly(cx, cy, r, seg=None):
    if seg is None:
        seg = max(12, int(2 * math.pi * r / 1.0))
    return [(cx + r * math.cos(2 * math.pi * i / seg), cy + r * math.sin(2 * math.pi * i / seg)) for i in range(seg)]


def convex_hull(points):
    pts = sorted(set((round(x, 9), round(y, 9)) for x, y in points))
    if len(pts) <= 2:
        return pts
    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, up = [], []
    for p in pts:
        while len(lo) >= 2 and cross(lo[-2], lo[-1], p) <= 1e-12:
            lo.pop()
        lo.append(p)
    for p in reversed(pts):
        while len(up) >= 2 and cross(up[-2], up[-1], p) <= 1e-12:
            up.pop()
        up.append(p)
    return lo[:-1] + up[:-1]


def bbox(points):
    a = np.asarray(points)
    return a[:, 0].min(), a[:, 1].min(), a[:, 0].max(), a[:, 1].max()


# ------------------------------------------------------------------ rectilinear regions

def trace_region(adds, subs, nd=6):
    """Union(adds) minus union(subs) of axis-aligned rects (x0,y0,x1,y1) -> loops.
    Returns (outer_loops CCW, hole_loops CW)."""
    allr = list(adds) + list(subs)
    xs = np.array(sorted({round(r[0], nd) for r in allr} | {round(r[2], nd) for r in allr}))
    ys = np.array(sorted({round(r[1], nd) for r in allr} | {round(r[3], nd) for r in allr}))
    cx = (xs[:-1] + xs[1:]) / 2
    cy = (ys[:-1] + ys[1:]) / 2
    X, Y = np.meshgrid(cx, cy, indexing="ij")
    F = np.zeros(X.shape, bool)
    for r in adds:
        F |= (X > r[0]) & (X < r[2]) & (Y > r[1]) & (Y < r[3])
    for r in subs:
        F &= ~((X > r[0]) & (X < r[2]) & (Y > r[1]) & (Y < r[3]))
    nx, ny = F.shape

    def f(i, j):
        return 0 <= i < nx and 0 <= j < ny and F[i, j]

    out = {}
    def add(p, q):
        out.setdefault(p, []).append(q)
    for i, j in zip(*np.nonzero(F)):
        x0, x1, y0, y1 = xs[i], xs[i + 1], ys[j], ys[j + 1]
        if not f(i, j - 1): add((x0, y0), (x1, y0))
        if not f(i + 1, j): add((x1, y0), (x1, y1))
        if not f(i, j + 1): add((x1, y1), (x0, y1))
        if not f(i - 1, j): add((x0, y1), (x0, y0))

    loops = []
    while out:
        start = next(iter(out))
        loop = [start]
        prev = None
        cur = start
        while True:
            cands = out[cur]
            if len(cands) == 1:
                nxt = cands[0]
            else:  # pinch vertex: prefer the right-most turn
                din = (cur[0] - prev[0], cur[1] - prev[1]) if prev else (1, 0)
                def turn(q):
                    dq = (q[0] - cur[0], q[1] - cur[1])
                    return din[0] * dq[1] - din[1] * dq[0]
                nxt = min(cands, key=turn)
            cands.remove(nxt)
            if not cands:
                del out[cur]
            prev, cur = cur, nxt
            if cur == start:
                break
            loop.append(cur)
        loops.append(clean_poly(loop))
    outers = [l for l in loops if signed_area(l) > 0]
    holes = [l for l in loops if signed_area(l) < 0]
    return outers, holes


# ----------------------------------------------------------------------------- frames

class Frame:
    def __init__(self, o, u, v, e):
        self.o = np.array(o, float)
        self.u = np.array(u, float); self.u /= np.linalg.norm(self.u)
        self.v = np.array(v, float); self.v /= np.linalg.norm(self.v)
        self.e = np.array(e, float); self.e /= np.linalg.norm(self.e)

    def world(self, a, b, t=0.0):
        return self.o + a * self.u + b * self.v + t * self.e

    def local(self, p):
        d = np.asarray(p, float) - self.o
        return d @ self.u, d @ self.v, d @ self.e

    def mirrored(self, axis, c):
        def m(p, is_point):
            q = np.array(p, float)
            q[axis] = (2 * c - q[axis]) if is_point else -q[axis]
            return q
        return Frame(m(self.o, True), m(self.u, False), m(self.v, False), m(self.e, False))

    def shifted(self, dv):
        return Frame(self.o + np.asarray(dv, float), self.u, self.v, self.e)

    def as_dict(self):
        return {"o": self.o.round(4).tolist(), "u": self.u.round(6).tolist(),
                "v": self.v.round(6).tolist(), "e": self.e.round(6).tolist()}


# ------------------------------------------------------------------------------ font
# single-stroke engraving font on a 4 x 6 grid
_F = {
    "0": [[(0,1),(0,5),(1,6),(3,6),(4,5),(4,1),(3,0),(1,0),(0,1)]],
    "1": [[(1,5),(2,6),(2,0)],[(1,0),(3,0)]],
    "2": [[(0,5),(1,6),(3,6),(4,5),(4,4),(0,0),(4,0)]],
    "3": [[(0,5),(1,6),(3,6),(4,5),(4,4),(3,3),(1,3)],[(3,3),(4,2),(4,1),(3,0),(1,0),(0,1)]],
    "4": [[(3,0),(3,6),(0,2),(4,2)]],
    "5": [[(4,6),(0,6),(0,3),(3,3),(4,2),(4,1),(3,0),(0,0)]],
    "6": [[(4,5),(3,6),(1,6),(0,5),(0,1),(1,0),(3,0),(4,1),(4,2),(3,3),(0,3)]],
    "7": [[(0,6),(4,6),(1,0)]],
    "8": [[(1,3),(0,4),(0,5),(1,6),(3,6),(4,5),(4,4),(3,3),(1,3),(0,2),(0,1),(1,0),(3,0),(4,1),(4,2),(3,3)]],
    "9": [[(4,3),(1,3),(0,4),(0,5),(1,6),(3,6),(4,5),(4,1),(3,0),(1,0),(0,1)]],
    "A": [[(0,0),(0,4),(2,6),(4,4),(4,0)],[(0,3),(4,3)]],
    "B": [[(0,0),(0,6),(3,6),(4,5),(4,4),(3,3),(0,3)],[(3,3),(4,2),(4,1),(3,0),(0,0)]],
    "C": [[(4,5),(3,6),(1,6),(0,5),(0,1),(1,0),(3,0),(4,1)]],
    "D": [[(0,0),(0,6),(2,6),(4,4),(4,2),(2,0),(0,0)]],
    "E": [[(4,6),(0,6),(0,0),(4,0)],[(0,3),(3,3)]],
    "F": [[(4,6),(0,6),(0,0)],[(0,3),(3,3)]],
    "G": [[(4,5),(3,6),(1,6),(0,5),(0,1),(1,0),(3,0),(4,1),(4,3),(2,3)]],
    "H": [[(0,0),(0,6)],[(4,0),(4,6)],[(0,3),(4,3)]],
    "I": [[(1,6),(3,6)],[(2,6),(2,0)],[(1,0),(3,0)]],
    "J": [[(4,6),(4,1),(3,0),(1,0),(0,1)]],
    "K": [[(0,0),(0,6)],[(4,6),(0,2)],[(1,3),(4,0)]],
    "L": [[(0,6),(0,0),(4,0)]],
    "M": [[(0,0),(0,6),(2,3),(4,6),(4,0)]],
    "N": [[(0,0),(0,6),(4,0),(4,6)]],
    "O": [[(1,0),(0,1),(0,5),(1,6),(3,6),(4,5),(4,1),(3,0),(1,0)]],
    "P": [[(0,0),(0,6),(3,6),(4,5),(4,4),(3,3),(0,3)]],
    "Q": [[(1,0),(0,1),(0,5),(1,6),(3,6),(4,5),(4,1),(3,0),(1,0)],[(2,2),(4,0)]],
    "R": [[(0,0),(0,6),(3,6),(4,5),(4,4),(3,3),(0,3)],[(2,3),(4,0)]],
    "S": [[(4,5),(3,6),(1,6),(0,5),(0,4),(1,3),(3,3),(4,2),(4,1),(3,0),(1,0),(0,1)]],
    "T": [[(0,6),(4,6)],[(2,6),(2,0)]],
    "U": [[(0,6),(0,1),(1,0),(3,0),(4,1),(4,6)]],
    "V": [[(0,6),(2,0),(4,6)]],
    "W": [[(0,6),(1,0),(2,3),(3,0),(4,6)]],
    "X": [[(0,0),(4,6)],[(0,6),(4,0)]],
    "Y": [[(0,6),(2,3),(4,6)],[(2,3),(2,0)]],
    "Z": [[(0,6),(4,6),(0,0),(4,0)]],
    "-": [[(1,3),(3,3)]],
    "+": [[(2,1),(2,5)],[(0,3),(4,3)]],
    ".": [[(1.6,0),(2.4,0),(2.4,0.8),(1.6,0.8),(1.6,0)]],
    "/": [[(0,0),(4,6)]],
    ":": [[(2,1),(2,1.6)],[(2,4.4),(2,5)]],
    "X2": [],
}


def text_width(s, h):
    return (6 * len(s) - 2) * h / 6.0


def text_paths(s, x, y, h, align="center", angle=0.0):
    """Polylines for text with cap height h, centred (or left-aligned) at x, middle y."""
    sc = h / 6.0
    w = text_width(s, h)
    x0 = -w / 2 if align == "center" else 0.0
    ca, sa = math.cos(angle), math.sin(angle)
    paths = []
    for k, ch in enumerate(s.upper()):
        for stroke in _F.get(ch, []):
            pl = []
            for gx, gy in stroke:
                lx = x0 + (k * 6 + gx) * sc
                ly = gy * sc - h / 2
                pl.append((x + lx * ca - ly * sa, y + lx * sa + ly * ca))
            paths.append(pl)
    return paths


def arc_path(cx, cy, r, a0, a1, seg=None):
    if seg is None:
        seg = max(8, int(abs(a1 - a0) * r / 2))
    return [(cx + r * math.cos(a0 + (a1 - a0) * i / seg), cy + r * math.sin(a0 + (a1 - a0) * i / seg)) for i in range(seg + 1)]


# ------------------------------------------------------------------------------ parts

class Part:
    """A flat laser-cut plate."""

    def __init__(self, pid, name, T, material="struct", assembly=""):
        self.pid, self.name, self.T, self.material, self.assembly = pid, name, T, material, assembly
        self.adds, self.subs = [], []          # rectilinear construction (local rects)
        self.poly = None                       # or an explicit outline polygon
        self.outer_circle = None               # or a circular outline (cx, cy, r)
        self.poly_holes = []                   # polygon holes
        self.circles = []                      # circular holes (cx, cy, r)
        self.engrave = []                      # open polylines (blue)
        self.labels = []                       # part-ID polylines (blue, separate layer)
        self.placements = []                   # Frames
        self.spares = 0
        self.group = None                      # concentric nest group key
        self.label_text = pid
        self.no_label = False
        self.notes = ""
        self._final = None

    # construction helpers
    def rect(self, x0, y0, x1, y1):
        self.adds.append((min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)))

    def cut_rect(self, x0, y0, x1, y1):
        self.subs.append((min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)))

    def hole(self, cx, cy, d):
        self.circles.append((cx, cy, d / 2.0))

    @property
    def qty(self):
        return len(self.placements) + self.spares

    def finalize(self):
        if self._final:
            return self._final
        holes = []
        if self.outer_circle is not None:
            outer = None
        elif self.poly is not None:
            outer = ccw(clean_poly(self.poly))
        else:
            outers, rh = trace_region(self.adds, self.subs)
            if len(outers) != 1:
                raise ValueError(f"{self.pid}: region has {len(outers)} outer loops")
            outer = outers[0]
            holes += rh
        holes += [clean_poly(h) for h in self.poly_holes]
        self._final = {"outer": outer, "holes": holes, "circles": list(self.circles)}
        return self._final

    def outline_poly(self):
        f = self.finalize()
        if f["outer"] is not None:
            return f["outer"]
        cx, cy, r = self.outer_circle
        return circle_poly(cx, cy, r, 96)

    def local_bbox(self):
        return bbox(self.outline_poly())

    def contains_fn(self):
        """Vectorised point-in-material test in local 2D coords."""
        f = self.finalize()
        if f["outer"] is not None:
            outer = MPath(np.array(f["outer"] + [f["outer"][0]]), closed=True)
            oc = None
        else:
            outer, oc = None, self.outer_circle
        hp = [MPath(np.array(h + [h[0]]), closed=True) for h in f["holes"]]
        circ = np.array(f["circles"]) if f["circles"] else None

        def inside(pts):
            pts = np.asarray(pts)
            if outer is not None:
                m = outer.contains_points(pts)
            else:
                m = np.hypot(pts[:, 0] - oc[0], pts[:, 1] - oc[1]) < oc[2]
            for h in hp:
                if m.any():
                    m &= ~h.contains_points(pts)
            if circ is not None and m.any():
                for cx, cy, r in circ:
                    m &= np.hypot(pts[:, 0] - cx, pts[:, 1] - cy) >= r
            return m
        return inside

    def cut_geometry(self, kerf):
        """Kerf-compensated cut paths: outline grows kerf/2, holes shrink kerf/2."""
        f = self.finalize()
        k = kerf / 2.0
        polys, circles = [], []
        if f["outer"] is not None:
            polys.append(offset_poly(f["outer"], +k))
        else:
            cx, cy, r = self.outer_circle
            circles.append((cx, cy, r + k))
        for h in f["holes"]:
            polys.append(offset_poly(h, -k))
        for cx, cy, r in f["circles"]:
            circles.append((cx, cy, r - k))
        return polys, circles


def add_label(part, h=4.0):
    """Engrave the part ID at the first clear spot nearest the part centre."""
    if part.no_label:
        return
    f = part.finalize()
    text = part.label_text
    w = text_width(text, h)
    inside = part.contains_fn()
    x0, y0, x1, y1 = part.local_bbox()
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    eng_pts = np.array([p for pl in part.engrave for p in pl]) if part.engrave else None
    best = None
    for ang in (0.0, math.pi / 2):
        bw, bh = (w + 4, h + 4) if ang == 0 else (h + 4, w + 4)
        if bw > (x1 - x0) or bh > (y1 - y0):
            continue
        xs = np.arange(x0 + bw / 2, x1 - bw / 2 + 1e-9, 2.0)
        ys = np.arange(y0 + bh / 2, y1 - bh / 2 + 1e-9, 2.0)
        for x in xs:
            for y in ys:
                d = math.hypot(x - cx, y - cy)
                if best and d >= best[0]:
                    continue
                gx, gy = np.meshgrid(np.linspace(x - bw / 2, x + bw / 2, 7), np.linspace(y - bh / 2, y + bh / 2, 4))
                pts = np.column_stack([gx.ravel(), gy.ravel()])
                if not inside(pts).all():
                    continue
                # holes must not poke into the box
                bad = False
                for hpoly in f["holes"]:
                    hb = bbox(hpoly)
                    if hb[0] < x + bw / 2 and hb[2] > x - bw / 2 and hb[1] < y + bh / 2 and hb[3] > y - bh / 2:
                        bad = True; break
                if not bad:
                    for (hx, hy, r) in f["circles"]:
                        if abs(hx - x) < bw / 2 + r and abs(hy - y) < bh / 2 + r:
                            bad = True; break
                if not bad and eng_pts is not None:
                    m = (abs(eng_pts[:, 0] - x) < bw / 2 + 1) & (abs(eng_pts[:, 1] - y) < bh / 2 + 1)
                    bad = bool(m.any())
                if not bad:
                    best = (d, x, y, ang)
    if best:
        _, x, y, ang = best
        part.labels = text_paths(text, x, y, h, angle=ang)


# ----------------------------------------------------------------------- joinery

def finger_pattern(L, fw, ends_out):
    """Return list of (s0, s1, is_out). Odd segment count so both ends match."""
    n = max(3, int(round(L / fw)))
    if n % 2 == 0:
        n += 1
    seg = L / n
    return [(i * seg, (i + 1) * seg, (i % 2 == 0) == ends_out) for i in range(n)]


def finger_plate(part, w, h, T, fw, edges):
    """Rectangular plate [0,w]x[0,h] with finger edges.
    edges: dict with keys 'B','R','T','L' -> True (fingers, ends out), False (fingers,
    ends in) or None (plain)."""
    part.rect(0, 0, w, h)
    for key, spec in edges.items():
        if spec is None:
            continue
        L = w if key in "BT" else h
        for s0, s1, out in finger_pattern(L, fw, spec):
            if out:
                continue
            if key == "B": part.cut_rect(s0, 0, s1, T)
            if key == "T": part.cut_rect(s0, h - T, s1, h)
            if key == "L": part.cut_rect(0, s0, T, s1)
            if key == "R": part.cut_rect(w - T, s0, w, s1)


def project_box_corners(frame_from, rect, T, frame_to):
    """Corners of a plate-local cuboid (rect x [0,T] in frame_from) in frame_to's 2D."""
    a0, b0, a1, b1 = rect
    pts = []
    for a in (a0, a1):
        for b in (b0, b1):
            for t in (0.0, T):
                w = frame_from.world(a, b, t)
                la, lb, lt = frame_to.local(w)
                pts.append((la, lb, lt))
    return pts


def tab(A, B, rect, T, ia=0, ib=0):
    """Add a tab `rect` (A-local) to A and cut the matching slot through B."""
    A.rect(*rect)
    cut_through(B, A.placements[ia], rect, T, B.placements[ib])


def cut_through(B, frame_from, rect, T, frame_to):
    pts = project_box_corners(frame_from, rect, T, frame_to)
    xy = [(round(p[0], 6), round(p[1], 6)) for p in pts]
    hull = convex_hull(xy)
    xs = sorted({p[0] for p in hull}); ys = sorted({p[1] for p in hull})
    if len(hull) == 4 and len(xs) == 2 and len(ys) == 2:
        r = (xs[0], ys[0], xs[1], ys[1])
        if B.poly is None and B.outer_circle is None:
            if r not in B.subs:
                B.subs.append(r)
            return
        hull = [(xs[0], ys[0]), (xs[1], ys[0]), (xs[1], ys[1]), (xs[0], ys[1])]
    key = tuple(hull)
    if key not in [tuple(h) for h in B.poly_holes]:
        B.poly_holes.append(list(hull))


def speaker_grille(part, cx, cy, d_outer=35.0, hole=3.0, pitch=5.0, ring=True):
    r = d_outer / 2 - hole / 2 - 0.5
    rows = int(r // (pitch * 0.866)) + 1
    for j in range(-rows, rows + 1):
        y = j * pitch * 0.866
        off = (pitch / 2) if j % 2 else 0
        for i in range(-rows - 1, rows + 2):
            x = i * pitch + off
            if math.hypot(x, y) <= r:
                part.hole(cx + x, cy + y, hole)
    if ring:
        part.engrave.append(arc_path(cx, cy, d_outer / 2 + 1.5, 0, 2 * math.pi, 72))
