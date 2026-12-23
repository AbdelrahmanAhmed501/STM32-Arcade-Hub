"""Build every enclosure: validate, nest, export DXF/SVG/PNG, write viewer data + cut list.

    python3 -m arcadecad.build [output_dir]
"""
import os
import sys
import json
import math
from .params import P
from . import airhockey, arcade, skeeball
from .core import add_label
from .export import (check_part_2d, check_interference, nest, build_sheet,
                     write_dxf, write_svg, render_png, render_map)

ASSEMBLIES = [("AH", "Air hockey table", "AirHockey", airhockey),
              ("AR", "Mini arcade cabinet", "ArcadeCabinet", arcade),
              ("SK", "Tabletop skee-ball", "SkeeBall", skeeball)]
MAT_NAMES = {"struct": "3 mm MDF",
             "clear": "3 mm clear cast acrylic (air hockey playing surface + pucks)",
             "opal": "red-tinted or smoked acrylic 3 mm (screen lens)"}
MAT_CODE = {"struct": "MDF", "clear": "ACR", "opal": "OPAL"}


def _plen(pts, closed=True):
    n = len(pts)
    return sum(math.hypot(pts[(i + 1) % n][0] - pts[i][0], pts[(i + 1) % n][1] - pts[i][1]) for i in range(n if closed else n - 1))


def r(v, n=3):
    return round(float(v), n)


def part_json(p):
    f = p.finalize()
    d = {"id": p.pid, "name": p.name, "mat": p.material, "qty": p.qty,
         "holes": [[[r(x), r(y)] for x, y in h] for h in f["holes"]],
         "circles": [[r(cx), r(cy), r(rad)] for cx, cy, rad in f["circles"]],
         "engrave": [[[r(x, 2), r(y, 2)] for x, y in pl] for pl in p.engrave],
         "frames": [fr.as_dict() for fr in p.placements]}
    if f["outer"] is not None:
        d["outer"] = [[r(x), r(y)] for x, y in f["outer"]]
    else:
        d["circle"] = [r(v) for v in p.outer_circle]
    return d


def main(out="out"):
    os.makedirs(out, exist_ok=True)
    viewer = {"T": P["T"], "kerf": P["KERF"], "assemblies": []}
    summary = {"sheets": [], "parts": [], "checks": []}
    k2 = P["KERF"] / 2
    all_parts = []
    for code, title, folder, mod in ASSEMBLIES:
        parts, comps = mod.build(P)
        for p in parts:
            p.finalize()
            if P.get("ENGRAVE_IDS"):
                add_label(p, 4.0)
        issues = []
        for p in parts:
            issues += check_part_2d(p, P["MIN_BRIDGE"])
        inter = check_interference(parts)
        summary["checks"].append({"assembly": title, "bridge_issues": issues, "interference": inter,
                                  "parts": len(parts), "pieces": sum(p.qty for p in parts)})
        print(f"\n== {title}: {len(parts)} part types, {sum(p.qty for p in parts)} pieces")
        for i in issues: print("  2D:", i)
        for i in inter: print("  3D:", i)

        all_parts.append((title, parts))
        viewer["assemblies"].append({"code": code, "title": title,
                                     "parts": [part_json(p) for p in parts], "comps": comps})
    # ----------------------------------------------------- nesting (all games share sheets)
    os.makedirs(os.path.join(out, "Sheets"), exist_ok=True)
    sheet_of, owner = {}, {}
    by_mat = {}
    for title, parts in all_parts:
        for p in parts:
            by_mat.setdefault(p.material, []).append(p)
            owner[p.pid] = title
    for mat, plist in by_mat.items():
        items, keymap = [], {}
        for p in plist:
            x0, y0, x1, y1 = p.local_bbox()
            for i in range(p.qty):
                key = f"{p.pid}#{i}"
                keymap[key] = [p]
                items.append({"key": key, "w": x1 - x0 + 2 * k2, "h": y1 - y0 + 2 * k2})
        PM = dict(P)
        PM["SHEET_W"], PM["SHEET_H"] = P["SHEET_SIZES"].get(mat, (P["SHEET_W"], P["SHEET_H"]))
        PM["SHEET_MARGIN"] = P.get("SHEET_MARGINS", {}).get(mat, P["SHEET_MARGIN"])
        SWm, SHm = PM["SHEET_W"], PM["SHEET_H"]
        for si, entries in enumerate(nest(items, PM)):
            sname = f"{MAT_CODE[mat]}-{si + 1}"
            ents = build_sheet(entries, keymap, PM, sname)
            base = os.path.join(out, "Sheets", f"Sheet_{sname}_{mat}")
            write_dxf(base + ".dxf", ents)
            write_svg(base + ".svg", ents, SWm, SHm)
            render_png(base + ".png", ents, SWm, SHm, f"Sheet {sname} - {MAT_NAMES[mat]} - {SWm:g} x {SHm:g} mm")
            layout = []
            for key, x, y, rot in entries:
                p0 = keymap[key][0]
                x0_, y0_, x1_, y1_ = p0.local_bbox()
                w_, h_ = (x1_ - x0_, y1_ - y0_) if not rot else (y1_ - y0_, x1_ - x0_)
                layout.append({"id": p0.pid, "name": p0.name, "game": owner[p0.pid], "x": x, "y": y, "w": w_ + 2 * k2, "h": h_ + 2 * k2})
            render_map(base + "_MAP.png", ents, layout, SWm, SHm, f"Sheet {sname}: which piece belongs to which game")
            ids = sorted({m.pid for e in entries for m in keymap[e[0]]})
            for pid in ids:
                sheet_of.setdefault(pid, []).append(sname)
            cut = sum(_plen(e[1]) for e in ents if e[0] == "poly" and e[3] == "CUT") + \
                sum(2 * math.pi * e[3] for e in ents if e[0] == "circle")
            eng = sum(_plen(e[1], False) for e in ents if e[0] == "poly" and e[3] != "CUT")
            pierces = sum(1 for e in ents if (e[0] == "poly" and e[3] == "CUT") or e[0] == "circle")
            speed = P["CUT_SPEED"][mat]
            mins = (cut / speed * 1.1 + pierces * P["PIERCE_S"] + eng / P["ENGRAVE_SPEED"]) / 60
            used = sum(it["w"] * it["h"] for it in items if it["key"] in {e[0] for e in entries})
            summary["sheets"].append({"assemblies": sorted({owner[i] for i in ids}), "sheet": sname,
                                      "material": MAT_NAMES[mat], "file": os.path.basename(base),
                                      "pieces": len(entries), "cut_m": round(cut / 1000, 2), "pierces": pierces,
                                      "engrave_m": round(eng / 1000, 2), "minutes": round(mins, 1),
                                      "fill": round(100 * used / (SWm * SHm), 1), "size": f"{SWm:g} x {SHm:g}"})
            sh = summary["sheets"][-1]
            print(f"  sheet {sname}: {len(entries)} pcs, cut {sh['cut_m']} m, {pierces} pierces, ~{sh['minutes']} min")
    for title, parts in all_parts:
        for p in parts:
            x0, y0, x1, y1 = p.local_bbox()
            summary["parts"].append({"assembly": title, "id": p.pid, "name": p.name, "qty": p.qty,
                                     "size": f"{x1 - x0:.1f} x {y1 - y0:.1f}", "material": p.material,
                                     "sheets": sorted(set(sheet_of.get(p.pid, []))), "notes": p.notes})
    with open(os.path.join(out, "viewer_data.json"), "w") as fh:
        json.dump(viewer, fh, separators=(",", ":"))
    with open(os.path.join(out, "summary.json"), "w") as fh:
        json.dump(summary, fh, indent=1)
    return summary


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "out")
