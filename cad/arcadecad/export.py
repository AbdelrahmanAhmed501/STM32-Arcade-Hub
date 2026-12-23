"""Validation, nesting and DXF / SVG / PNG export."""
import math
import numpy as np
from scipy.spatial import cKDTree
from matplotlib.path import Path as MPath
from .core import circle_poly, offset_poly, bbox, text_paths

# ------------------------------------------------------------------ 2D validation

def _sample_ring(poly, step=0.4):
    pts = []
    n = len(poly)
    for i in range(n):
        p = np.array(poly[i]); q = np.array(poly[(i + 1) % n])
        L = np.linalg.norm(q - p)
        k = max(1, int(L / step))
        for j in range(k):
            pts.append(p + (q - p) * j / k)
    return np.array(pts)


def check_part_2d(part, min_bridge):
    """Every hole lies inside the outline and no bridge is thinner than min_bridge."""
    issues = []
    f = part.finalize()
    outer = part.outline_poly()
    outer_s = _sample_ring(outer)
    opath = MPath(np.array(outer + [outer[0]]))
    holes = [_sample_ring(h) for h in f["holes"]]
    holes += [_sample_ring(circle_poly(cx, cy, r, max(12, int(2 * math.pi * r / 0.4)))) for cx, cy, r in f["circles"]]
    if not holes:
        return issues
    allpts = np.vstack(holes)
    ids = np.concatenate([np.full(len(h), i) for i, h in enumerate(holes)])
    if not opath.contains_points(allpts).all():
        issues.append(f"{part.pid}: a hole crosses the outline")
    d, _ = cKDTree(outer_s).query(allpts)
    if d.min() < min_bridge:
        issues.append(f"{part.pid}: hole {d.min():.2f} mm from edge (< {min_bridge})")
    tree = cKDTree(allpts)
    pairs = tree.query_pairs(min_bridge, output_type="ndarray")
    if len(pairs):
        bad = pairs[ids[pairs[:, 0]] != ids[pairs[:, 1]]]
        if len(bad):
            dd = np.linalg.norm(allpts[bad[:, 0]] - allpts[bad[:, 1]], axis=1).min()
            issues.append(f"{part.pid}: two holes {dd:.2f} mm apart (< {min_bridge})")
    return issues


# ------------------------------------------------------------- 3D interference check

def check_interference(parts, step=1.0, tol=0.02):
    """Sample each placed plate on a grid at three depths and test whether the points
    fall inside the material of any other placed plate."""
    inst = []
    for p in parts:
        fn = p.contains_fn()
        x0, y0, x1, y1 = p.local_bbox()
        for k, fr in enumerate(p.placements):
            corners = np.array([fr.world(a, b, t) for a in (x0, x1) for b in (y0, y1) for t in (0, p.T)])
            inst.append((p, k, fr, fn, (x0, y0, x1, y1), corners.min(0), corners.max(0)))
    issues = []
    for i, (p, k, fr, fn, bb, lo, hi) in enumerate(inst):
        xs = np.arange(bb[0] + 0.3713, bb[2], step)
        ys = np.arange(bb[1] + 0.2917, bb[3], step)
        if len(xs) == 0 or len(ys) == 0:
            continue
        G = np.stack(np.meshgrid(xs, ys), -1).reshape(-1, 2)
        G = G[fn(G)]
        if not len(G):
            continue
        for t in (0.2 * p.T, 0.5 * p.T, 0.8 * p.T):
            W = fr.o + np.outer(G[:, 0], fr.u) + np.outer(G[:, 1], fr.v) + t * fr.e
            for j, (q, kq, fq, fnq, bbq, loq, hiq) in enumerate(inst):
                if j <= i:
                    continue
                if (hi < loq - 0.01).any() or (hiq < lo - 0.01).any():
                    continue
                d = W - fq.o
                la, lb, lt = d @ fq.u, d @ fq.v, d @ fq.e
                m = (lt > tol) & (lt < q.T - tol) & (la > bbq[0]) & (la < bbq[2]) & (lb > bbq[1]) & (lb < bbq[3])
                if not m.any():
                    continue
                hit = fnq(np.column_stack([la[m], lb[m]]))
                if hit.any():
                    n = int(hit.sum())
                    pt = W[m][hit][0].round(1)
                    issues.append(f"{p.pid}#{k} overlaps {q.pid}#{kq} ({n} pts, e.g. at {pt.tolist()})")
    return sorted(set(issues))


# ----------------------------------------------------------------------- nesting

class MaxRects:
    def __init__(self, W, H):
        self.W, self.H = W, H
        self.free = [(0.0, 0.0, W, H)]

    def find(self, w, h, allow_rot=True):
        best = None
        for fx, fy, fw, fh in self.free:
            for rot, (iw, ih) in ((0, (w, h)), (1, (h, w))):
                if rot and not allow_rot:
                    continue
                if iw <= fw + 1e-9 and ih <= fh + 1e-9:
                    score = (fy + ih, fx)          # bottom-left: keep sheets compact
                    if best is None or score < best[0]:
                        best = (score, fx, fy, iw, ih, rot)
        return best

    def place(self, x, y, w, h):
        new = []
        for fx, fy, fw, fh in self.free:
            if x >= fx + fw or x + w <= fx or y >= fy + fh or y + h <= fy:
                new.append((fx, fy, fw, fh)); continue
            if x > fx: new.append((fx, fy, x - fx, fh))
            if x + w < fx + fw: new.append((x + w, fy, fx + fw - x - w, fh))
            if y > fy: new.append((fx, fy, fw, y - fy))
            if y + h < fy + fh: new.append((fx, y + h, fw, fy + fh - y - h))
        pruned = []
        for i, a in enumerate(new):
            if a[2] < 1e-6 or a[3] < 1e-6:
                continue
            contained = False
            for j, b in enumerate(new):
                if i != j and a[0] >= b[0] - 1e-9 and a[1] >= b[1] - 1e-9 and \
                   a[0] + a[2] <= b[0] + b[2] + 1e-9 and a[1] + a[3] <= b[1] + b[3] + 1e-9 and \
                   (a != b or j < i):
                    contained = True; break
            if not contained:
                pruned.append(a)
        self.free = pruned


def nest(items, P):
    """items: list of dicts {key, w, h}. Returns list of sheets, each a list of
    (key, x, y, rot) in sheet coordinates (lower-left origin)."""
    SW, SH, mg, gap, cal = P["SHEET_W"], P["SHEET_H"], P["SHEET_MARGIN"], P["PART_GAP"], P["CAL_SIZE"]
    order = sorted(items, key=lambda it: (-max(it["w"], it["h"]), -it["w"] * it["h"]))
    sheets = []
    def new_sheet():
        mr = MaxRects(SW - 2 * mg + gap, SH - 2 * mg + gap)
        mr.place(0, 0, cal + gap + 2, cal + gap + 2)      # calibration square corner
        sheets.append((mr, []))
    for it in order:
        w, h = it["w"] + gap, it["h"] + gap
        placed = False
        for mr, lst in sheets:
            f = mr.find(w, h)
            if f:
                _, x, y, iw, ih, rot = f
                mr.place(x, y, iw, ih)
                lst.append((it["key"], x + mg, y + mg, rot))
                placed = True; break
        if not placed:
            new_sheet()
            mr, lst = sheets[-1]
            f = mr.find(w, h)
            if not f:
                raise ValueError(f"part {it['key']} ({it['w']:.0f} x {it['h']:.0f}) does not fit a sheet")
            _, x, y, iw, ih, rot = f
            mr.place(x, y, iw, ih)
            lst.append((it["key"], x + mg, y + mg, rot))
    return [lst for _, lst in sheets]


# ------------------------------------------------------------------- sheet build

def _xf(pts, x0, y0, rot, ox, oy):
    """Move local pts so that the bbox lower-left lands at (ox, oy) after rotation."""
    out = []
    for x, y in pts:
        lx, ly = x - x0, y - y0
        if rot:
            lx, ly = -ly, lx
        out.append((lx, ly))
    return out


def build_sheet(entries, parts_by_key, P, sheet_name):
    """Return entity list: ('poly', pts, closed, layer) / ('circle', x, y, r, layer)."""
    ents = []
    mg, cal = P["SHEET_MARGIN"], P["CAL_SIZE"]
    # calibration square + label (engraved inside the square, which is scrap)
    c0, c1 = mg - P["KERF"] / 2, mg + cal + P["KERF"] / 2      # kerf-compensated: measures 50.00 when kerf is right
    ents.append(("poly", [(c0, c0), (c1, c0), (c1, c1), (c0, c1)], True, "CUT"))
    for pl in text_paths("50 MM", mg + cal / 2, mg + cal / 2 + 7, 5):
        ents.append(("poly", pl, False, "ENGRAVE"))
    for pl in text_paths(sheet_name, mg + cal / 2, mg + cal / 2 - 6, 3.2):
        ents.append(("poly", pl, False, "ENGRAVE"))
    k2 = P["KERF"] / 2
    for key, x, y, rot in entries:
      members = parts_by_key[key]
      bx0, by0, bx1, by1 = members[0].local_bbox()
      for part in members:
        polys, circles = part.cut_geometry(P["KERF"])
        bx0, by0, bx1, by1 = members[0].local_bbox()
        bx0 -= k2; by0 -= k2; bx1 += k2; by1 += k2
        w, h = bx1 - bx0, by1 - by0

        def place(pts):
            q = []
            for px, py in pts:
                lx, ly = px - bx0, py - by0
                if rot:
                    lx, ly = h - ly, lx
                q.append((lx + x, ly + y))
            return q
        for pl in polys:
            ents.append(("poly", place(pl), True, "CUT"))
        for cx, cy, r in circles:
            (qx, qy), = place([(cx, cy)])
            ents.append(("circle", qx, qy, r, "CUT"))
        for pl in part.engrave:
            ents.append(("poly", place(pl), False, "ENGRAVE"))
        for pl in part.labels:
            ents.append(("poly", place(pl), False, "LABELS"))
    return ents


# ------------------------------------------------------------------------ writers

LAYERS = {"CUT": 1, "ENGRAVE": 5, "LABELS": 5}


def write_dxf(path, ents):
    o = []
    def g(code, val):
        o.append(f"{code}\n{val}")
    g(0, "SECTION"); g(2, "HEADER")
    g(9, "$ACADVER"); g(1, "AC1009")
    g(9, "$INSUNITS"); g(70, 4)
    g(9, "$MEASUREMENT"); g(70, 1)
    g(0, "ENDSEC")
    g(0, "SECTION"); g(2, "TABLES")
    g(0, "TABLE"); g(2, "LTYPE"); g(70, 1)
    g(0, "LTYPE"); g(2, "CONTINUOUS"); g(70, 0); g(3, "Solid line"); g(72, 65); g(73, 0); g(40, 0.0)
    g(0, "ENDTAB")
    g(0, "TABLE"); g(2, "LAYER"); g(70, len(LAYERS))
    for name, col in LAYERS.items():
        g(0, "LAYER"); g(2, name); g(70, 0); g(62, col); g(6, "CONTINUOUS")
    g(0, "ENDTAB")
    g(0, "ENDSEC")
    g(0, "SECTION"); g(2, "ENTITIES")
    for e in ents:
        if e[0] == "poly":
            _, pts, closed, layer = e
            g(0, "POLYLINE"); g(8, layer); g(62, LAYERS[layer]); g(66, 1); g(10, 0.0); g(20, 0.0); g(30, 0.0)
            g(70, 1 if closed else 0)
            for x, y in pts:
                g(0, "VERTEX"); g(8, layer); g(10, f"{x:.4f}"); g(20, f"{y:.4f}"); g(30, 0.0)
            g(0, "SEQEND"); g(8, layer)
        else:
            _, x, y, r, layer = e
            g(0, "CIRCLE"); g(8, layer); g(62, LAYERS[layer]); g(10, f"{x:.4f}"); g(20, f"{y:.4f}"); g(30, 0.0); g(40, f"{r:.4f}")
    g(0, "ENDSEC"); g(0, "EOF")
    with open(path, "w") as fh:
        fh.write("\n".join(o) + "\n")


def write_svg(path, ents, W, H):
    col = {"CUT": "#FF0000", "ENGRAVE": "#0000FF", "LABELS": "#0000FF"}
    groups = {k: [] for k in col}
    for e in ents:
        if e[0] == "poly":
            _, pts, closed, layer = e
            d = "M" + " L".join(f"{x:.3f},{H - y:.3f}" for x, y in pts) + (" Z" if closed else "")
            groups[layer].append(f'<path d="{d}"/>')
        else:
            _, x, y, r, layer = e
            groups[layer].append(f'<circle cx="{x:.3f}" cy="{H - y:.3f}" r="{r:.4f}"/>')
    out = [f'<?xml version="1.0" encoding="UTF-8"?>',
           f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}mm" height="{H}mm" viewBox="0 0 {W} {H}">',
           f'<!-- red = through-cut, blue = engrave; units mm; kerf already compensated -->']
    for k, items in groups.items():
        if items:
            out.append(f'<g id="{k}" fill="none" stroke="{col[k]}" stroke-width="0.01">')
            out += items
            out.append("</g>")
    out.append("</svg>")
    with open(path, "w") as fh:
        fh.write("\n".join(out))


def render_png(path, ents, W, H, title, dpi=110):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig = plt.figure(figsize=(W / 70, H / 70 + 0.4))
    ax = fig.add_axes([0.01, 0.01, 0.98, 0.93])
    ax.add_patch(plt.Rectangle((0, 0), W, H, fill=True, fc="#f4f1ea", ec="#999", lw=0.8))
    for e in ents:
        if e[0] == "poly":
            _, pts, closed, layer = e
            a = np.array(pts + ([pts[0]] if closed else []))
            ax.plot(a[:, 0], a[:, 1], color="red" if layer == "CUT" else "blue", lw=0.35 if layer == "CUT" else 0.3)
        else:
            _, x, y, r, layer = e
            ax.add_patch(plt.Circle((x, y), r, fill=False, ec="red", lw=0.3))
    ax.set_xlim(-5, W + 5); ax.set_ylim(-5, H + 5); ax.set_aspect("equal"); ax.axis("off")
    ax.set_title(title, fontsize=9, loc="left")
    fig.savefig(path, dpi=dpi)
    plt.close(fig)


GAME_COL = {"Air hockey table": "#1f6fd1", "Mini arcade cabinet": "#2e9d4a", "Tabletop skee-ball": "#d9731a"}


def render_map(path, ents, layout, W, H, title, dpi=110):
    """Assembly helper: the sheet with every piece shaded by game and labelled."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig = plt.figure(figsize=(W / 70, H / 70 + 0.9))
    ax = fig.add_axes([0.01, 0.01, 0.98, 0.88])
    ax.add_patch(plt.Rectangle((0, 0), W, H, fill=True, fc="#f7f5f0", ec="#999", lw=0.8))
    for it in layout:
        ax.add_patch(plt.Rectangle((it["x"], it["y"]), it["w"], it["h"], fc=GAME_COL[it["game"]], alpha=0.16, ec="none"))
    for e in ents:
        if e[0] == "poly" and e[3] == "CUT":
            a = np.array(e[1] + [e[1][0]])
            ax.plot(a[:, 0], a[:, 1], color="#333", lw=0.35)
        elif e[0] == "circle" and e[3] > 4:
            ax.add_patch(plt.Circle((e[1], e[2]), e[3], fill=False, ec="#333", lw=0.3))
    seen = {}
    for it in layout:
        seen.setdefault(it["id"], []).append(it)
    for pid, its in seen.items():
        for k, it in enumerate(its):
            small = it["w"] < 70 or it["h"] < 40
            txt = pid if small else f"{pid}\n{it['name'][:34]}"
            ax.text(it["x"] + it["w"] / 2, it["y"] + it["h"] / 2, txt, ha="center", va="center",
                    fontsize=5.5 if small else 7, color=GAME_COL[it["game"]], fontweight="bold",
                    bbox=dict(boxstyle="round,pad=0.2", fc="white", ec="none", alpha=0.85))
    ax.set_xlim(-5, W + 5); ax.set_ylim(-5, H + 5); ax.set_aspect("equal"); ax.axis("off")
    games = sorted({it["game"] for it in layout})
    fig.text(0.01, 0.965, title, fontsize=11, fontweight="bold")
    for i, g in enumerate(games):
        fig.text(0.01 + i * 0.22, 0.925, "\u25A0 " + g, color=GAME_COL[g], fontsize=10, fontweight="bold")
    fig.savefig(path, dpi=dpi)
    plt.close(fig)
