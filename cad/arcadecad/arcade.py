"""Desktop mini arcade cabinet: 16x16 LED dot-matrix 'screen', arcade buttons,
16x2 character LCD marquee for scores. No graphical screen anywhere."""
import math
import numpy as np
from .core import Part, Frame, text_paths
from .profile import ProfileBox


def build(P):
    """Minimal cabinet: 2 sides + 5 cross panels (no marquee, no back panel, no lens).
    The four LED modules are soldered to one perfboard that is bolted straight to the
    screen panel with 4 x M3 standoffs, so no holder or backing plates are needed."""
    T, CL, M = P["T"], P["CLEAR"], P["SIDE_INSET"]
    W = P["AR_W"]
    pb = ProfileBox(T, W, "Arcade cabinet", "AR")
    prof = P["AR_PROFILE"]
    pb.build_sides(prof)
    pb.add("Base", prof[0], prof[1], M, 9)
    pb.add("Top", prof[2], prof[3], M, 8)
    pb.add("Screen panel", prof[3], prof[4], M, 4)
    pb.add("Control deck", prof[4], prof[5], M, 5)
    pb.add("Kick panel", prof[5], prof[0], M, 6)
    pb.join("Top", "Screen panel"); pb.join("Screen panel", "Control deck", "Control deck")
    pb.join("Control deck", "Kick panel"); pb.join("Kick panel", "Base")
    pb.panels["Base"].s1 -= M          # open back: stop the free ends short of the side edge
    pb.panels["Top"].s0 += M
    parts = pb.build_panels()
    byname = {p.name: p for p in parts}

    # ------------------------------------------------------------ screen panel
    scr = byname["Screen panel"]
    Ls = scr.Lp
    cx, cy = W / 2, Ls / 2
    win = P["AR_MATRIX"] + CL
    scr.cut_rect(cx - win / 2, cy - win / 2, cx + win / 2, cy + win / 2)
    hp = P["AR_STACK_HOLE_PITCH"] / 2
    for sx in (-1, 1):
        for sy in (-1, 1):
            scr.hole(cx + sx * hp, cy + sy * hp, P["M3_D"] + CL)
    scr.no_label = True
    f0 = scr.placements[0]

    # -------------------------------------------------------------- control deck
    # 9 x B165L buttons wired as a 3 x 3 matrix, a RESET button and the START switch.
    dk = byname["Control deck"]
    Ld = dk.Lp
    pitch_b, db = P["AR_BTN_PITCH"], P["BTN_HOLE"]
    gx, gy = W * 0.38, Ld / 2
    grid = []
    for r_ in range(3):
        for c_ in range(3):
            x, y = gx + (c_ - 1) * pitch_b, gy + (1 - r_) * pitch_b
            dk.hole(x, y, db)
            grid.append((x, y))
    rx = W - 28
    ry, sy_ = gy + 20, gy - 16
    dk.hole(rx, ry, db)
    sw, sh = P["START_SW"]
    dk.cut_rect(rx - (sw + CL) / 2, sy_ - (sh + CL) / 2, rx + (sw + CL) / 2, sy_ + (sh + CL) / 2)
    dk.engrave += text_paths("RESET", rx, ry - 13, 3.0)
    dk.engrave += text_paths("START", rx, sy_ - 12, 3.0)
    dk.no_label = True

    # ------------------------------------------------------------- components
    comps = []
    led = []
    pitch = P["AR_PITCH"]
    art = _pixel_art()
    for i in range(16):
        for j in range(16):
            c = art[15 - j][i]
            if c == ".":
                continue
            pa = cx - 8 * pitch + (i + 0.5) * pitch
            pb_ = cy - 8 * pitch + (j + 0.5) * pitch
            w = f0.world(pa, pb_, T - 0.4)
            led.append([round(x, 2) for x in w] + [c])
    comps.append({"kind": "leds", "pts": led, "n": list(f0.e), "u": list(f0.u), "v": list(f0.v), "size": 3.4})
    comps.append({"kind": "box", "c": f0.world(cx, cy, T + 7).round(2).tolist(), "s": [76, 76, 7], "col": "#141414", "name": "4 x 8x8 modules"})
    fd = dk.placements[0]
    cols = ["#ff3b3b", "#ffd21f", "#21c45d", "#2f7bff", "#ffffff", "#2f7bff", "#21c45d", "#ffd21f", "#ff3b3b"]
    for (x, y), col in zip(grid, cols):
        comps.append({"kind": "button", "c": fd.world(x, y, -4).round(2).tolist(), "axis": (-fd.e).round(4).tolist(), "r": 8.75, "h": 7, "col": col})
    comps.append({"kind": "button", "c": fd.world(rx, ry, -4).round(2).tolist(), "axis": (-fd.e).round(4).tolist(), "r": 8.75, "h": 7, "col": "#e8e8e8"})
    comps.append({"kind": "button", "c": fd.world(rx, sy_, -3).round(2).tolist(), "axis": (-fd.e).round(4).tolist(), "r": 7, "h": 5, "col": "#21c45d"})
    return parts, comps


def _pixel_art():
    # a tiny snake game frame for the preview (g = snake, r = apple)
    rows = [
        "................",
        "................",
        "..r.............",
        "................",
        "......gggggg....",
        "...........g....",
        "...........g....",
        "....ggggggGg....",
        "....g...........",
        "....g...........",
        "....g...........",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    return rows
