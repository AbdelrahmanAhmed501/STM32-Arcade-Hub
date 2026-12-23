"""Tabletop air hockey: plenum box + integrated bumper rails, clear playing sheet,
goal-catch boxes, scoreboard bezel and accessories.

World axes: X along the 800 mm length, Y across the 450 mm width, Z up.
The plenum walls continue 30 mm above the playing sheet and form the bumper rails
(one piece per side, so the air box cannot leak where a rail would sit on the sheet).
"""
import math
from .core import Part, Frame, finger_plate, tab, cut_through, speaker_grille, text_paths, arc_path


def build(P):
    T, CL, FW = P["T"], P["CLEAR"], P["FINGER_W"]
    L, W = P["AH_L"], P["AH_W"]
    PLEN = P["AH_PLENUM_H"]           # 45: base underside to playing-surface top
    RAIL = P["AH_RAIL_H"]             # 30
    H = PLEN + RAIL                   # 75: wall height
    zs = PLEN - T                     # underside of the playing sheet
    GOAL = P["AH_GOAL_W"]
    g0, g1 = W / 2 - GOAL / 2, W / 2 + GOAL / 2
    parts = []
    A = "Air hockey"

    def mk(pid, name, mat="struct"):
        p = Part(pid, name, T, mat, A)
        parts.append(p)
        return p

    # ---------------------------------------------------------------- plenum box
    base = mk("AH-01", "Plenum base")
    base.placements = [Frame((0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1))]
    finger_plate(base, L, W, T, FW, {"B": True, "R": True, "T": True, "L": True})
    n_bl = P["AH_BLOWERS"]
    for i in range(n_bl):
        cx = L * (i + 0.5) / n_bl
        base.hole(cx, W / 2, P["AH_INTAKE_D"] + CL)
        for dx, dy in P["AH_BLOWER_SCREWS"]:
            base.hole(cx + dx, W / 2 + dy, P["AH_BLOWER_SCREW_D"] + CL)
    # no foot holes: use stick-on rubber feet >= 15 mm tall so the fan can breathe

    front = mk("AH-02", "Long wall + rail, scoreboard side")
    front.placements = [Frame((0, 0, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0))]
    back = mk("AH-03", "Long wall + rail, far side")
    back.placements = [Frame((0, W - T, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0))]
    for wall in (front, back):
        finger_plate(wall, L, H, T, FW, {"B": False, "R": True, "T": None, "L": True})

    endw = mk("AH-04", "End wall + rail with goal slot")
    endw.placements = [Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0))]
    endw.placements.append(endw.placements[0].mirrored(0, L / 2))
    finger_plate(endw, W, H, T, FW, {"B": False, "R": False, "T": None, "L": False})
    endw.cut_rect(g0, zs, g1, H + 1)                       # goal slot (puck exits at surface level)

    # cable pass-through for the blowers, on the scoreboard-side wall
    cx, cz = P["AH_CABLE_X"], T + (zs - T) / 2
    front.cut_rect(cx - 10, cz - 5, cx + 10, cz + 5)

    # ---------------------------------------------------------- playing surface
    sheet = mk("AH-05", "Playing surface (clear)", "clear")
    sheet.placements = [Frame((0, 0, PLEN), (1, 0, 0), (0, 1, 0), (0, 0, -1))]
    sheet.rect(T, T, L - T, W - T)
    TL = 30.0
    for c in P["AH_SHEET_TABS_X"]:
        tab(sheet, front, (c - TL / 2, 0, c + TL / 2, T), T, 0, 0)
        tab(sheet, back, (c - TL / 2, W - T, c + TL / 2, W), T, 0, 0)
    # The acrylic stops at the inner faces of the end walls (494 mm long), so it fits a
    # 500 mm-wide acrylic sheet. The end-wall slots stay in the MDF (already cut): fill
    # them with silicone. Set AH_SHEET_END_TABS=True to put the end tabs back (500 mm).
    for c in P["AH_SHEET_TABS_Y"]:
        r_ = (0, c - TL / 2, T, c + TL / 2)
        if P["AH_SHEET_END_TABS"]:
            tab(sheet, endw, r_, T, 0, 0)
            sheet.rect(L - T, c - TL / 2, L, c + TL / 2)
        else:
            cut_through(endw, sheet.placements[0], r_, T, endw.placements[0])
    if P["AH_SHEET_END_TABS"]:
        sheet.rect(0, g0, T, g1)
        sheet.rect(L - T, g0, L, g1)
    # air holes: uniform grid, >= border mm from every outer edge, centred
    pitch, border = P["AH_AIR_PITCH"], P["AH_AIR_BORDER"]
    nx = int((L - 2 * border) // pitch) + 1
    ny = int((W - 2 * border) // pitch) + 1
    x0 = (L - (nx - 1) * pitch) / 2
    y0 = (W - (ny - 1) * pitch) / 2
    for i in range(nx):
        for j in range(ny):
            sheet.hole(x0 + i * pitch, y0 + j * pitch, P["AH_AIR_D"])
    sheet.notes = f"{nx} x {ny} = {nx * ny} air holes, {pitch:g} mm pitch"
    # no engraving on the playing surface: it would roughen the acrylic the puck glides on
    sheet.no_label = True

    # ------------------------------------------------------------- goal catch boxes
    cbL, cbD, cbH = P["AH_CATCH"]                  # 160 wide (Y), 60 deep (X), 40 tall
    y0c, y1c = W / 2 - cbL / 2, W / 2 + cbL / 2
    cback = mk("AH-06", "Goal box back")
    cside = mk("AH-07", "Goal box side (IR sensor hole)")
    cfloor = mk("AH-08", "Goal box floor")
    cback.placements = [Frame((-cbD, y0c, zs), (0, 1, 0), (0, 0, 1), (1, 0, 0))]
    cside.placements = [Frame((-cbD, y0c, zs), (1, 0, 0), (0, 0, 1), (0, 1, 0)),
                        Frame((-cbD, y1c - T, zs), (1, 0, 0), (0, 0, 1), (0, 1, 0))]
    cfloor.placements = [Frame((-cbD + T, y0c + T, zs), (1, 0, 0), (0, 1, 0), (0, 0, 1))]
    finger_plate(cback, cbL, cbH, T, FW, {"B": None, "R": True, "T": None, "L": True})
    finger_plate(cside, cbD, cbH, T, FW, {"B": None, "R": None, "T": None, "L": False})
    fw_, fl_ = cbD - T, cbL - 2 * T
    cfloor.rect(0, 0, fw_, fl_)
    for a0, a1 in ((5, 15), (fw_ - 15, fw_ - 5)):   # kept clear of the IR hole
        tab(cfloor, cside, (a0, -T, a1, 0), T, 0, 0)
        tab(cfloor, cside, (a0, fl_, a1, fl_ + T), T, 0, 1)
    for b0, b1 in ((25, 45), (fl_ - 45, fl_ - 25)):
        tab(cfloor, cback, (-T, b0, 0, b1), T, 0, 0)
    top_b = min(cbH, H - zs) - 3                            # highest tab end that still lands in the wall
    mid_b = (6 + top_b) / 2
    for b0, b1 in ((6, mid_b - 2), (mid_b + 2, top_b)):     # side tabs into the end wall
        tab(cside, endw, (cbD, b0, cbD + T, b1), T, 0, 0)
        cut_through(endw, cside.placements[1], (cbD, b0, cbD + T, b1), T, endw.placements[0])
    ir = P["IR_D"] + CL
    cside.hole(cbD / 2, T + ir / 2 + 0.6, ir)
    # the right-hand goal box is the mirror image
    for p in (cback, cside, cfloor):
        p.placements += [f.mirrored(0, L / 2) for f in list(p.placements)]

    # ---------------------------------------------------------- scoreboard bezel
    # Open-bottom box on the outside of the near wall: display on TOP (both players can
    # read it), START switch and RESET button on the front. 4 parts, no bottom.
    bw, bd, bh, bz = P["AH_BEZEL"]
    bx0 = L / 2 - bw / 2
    bfront = mk("AH-09", "Scoreboard front (START + RESET)")
    btop = mk("AH-10", "Scoreboard top (display)")
    bside = mk("AH-11", "Scoreboard side")
    bfront.placements = [Frame((bx0, -bd, bz), (1, 0, 0), (0, 0, 1), (0, 1, 0))]
    btop.placements = [Frame((bx0, -bd, bz + bh - T), (1, 0, 0), (0, 1, 0), (0, 0, 1))]
    bside.placements = [Frame((bx0, -bd, bz), (0, 1, 0), (0, 0, 1), (1, 0, 0)),
                        Frame((bx0 + bw - T, -bd, bz), (0, 1, 0), (0, 0, 1), (1, 0, 0))]
    finger_plate(bfront, bw, bh, T, FW, {"B": None, "R": True, "T": True, "L": True})
    finger_plate(btop, bw, bd, T, FW, {"B": False, "R": True, "T": None, "L": True})
    for a0 in (20, bw - 50):
        tab(btop, front, (a0, bd, a0 + 30, bd + T), T, 0, 0)
    finger_plate(bside, bd, bh, T, FW, {"B": None, "R": None, "T": False, "L": False})
    for b0, b1 in ((6, 16), (bh - 16, bh - 6)):
        tab(bside, front, (bd, b0, bd + T, b1), T, 0, 0)
        cut_through(front, bside.placements[1], (bd, b0, bd + T, b1), T, front.placements[0])
    # display window + M2 holes, centred on the top panel
    ox, oy = bw / 2, bd / 2
    ww, wh = P["OLED_WIN"]
    btop.cut_rect(ox - (ww + CL) / 2, oy - (wh + CL) / 2, ox + (ww + CL) / 2, oy + (wh + CL) / 2)
    for sx in (-1, 1):
        for sy in (-1, 1):
            btop.hole(ox + sx * P["OLED_HOLES"][0] / 2, oy + sy * P["OLED_HOLES"][1] / 2, P["M2_D"] + CL)
    btop.no_label = True
    # front: START rocker switch (rectangular) and RESET button (14 mm incl. clearance)
    sw, sh = P["START_SW"]
    sx_, rx_, by_ = bw * 0.3, bw * 0.7, bh / 2 + 3
    bfront.cut_rect(sx_ - (sw + CL) / 2, by_ - (sh + CL) / 2, sx_ + (sw + CL) / 2, by_ + (sh + CL) / 2)
    bfront.hole(rx_, by_, P["BTN_HOLE"])
    bfront.engrave += text_paths("START", sx_, 10, 3.0)
    bfront.engrave += text_paths("RESET", rx_, 10, 3.0)
    bfront.no_label = True

    # --------------------------------------------------------------- pucks (acrylic)
    puck = mk("AH-12", "Puck disc, acrylic (glue 2 per puck = 6 mm)", "clear")
    puck.outer_circle = (0.0, 0.0, P["PUCK_D"] / 2)
    puck.no_label = True
    for (px, py) in ((L * 0.3, W * 0.45), (L * 0.62, W * 0.6)):
        for k in range(2):
            puck.placements.append(Frame((px, py, PLEN + T * (k + 1)), (1, 0, 0), (0, 1, 0), (0, 0, -1)))

    comps = [
        *[{"kind": "box", "c": [L * (i + 0.5) / n_bl, W / 2, T + P["AH_FAN"][2] / 2], "s": list(P["AH_FAN"]), "col": "#2b2b2b", "name": "12037 fan"} for i in range(n_bl)],
        {"kind": "box", "c": [bx0 + ox, -bd + oy, bz + bh + 1], "s": [27, 27, 2], "col": "#0b0f1a", "name": "score display", "glow": "#58b7ff"},
        {"kind": "box", "c": [bx0 + sx_, -bd - 3, bz + by_], "s": [sw, 6, sh], "col": "#21c45d", "name": "START switch"},
        {"kind": "cyl", "c": [bx0 + rx_, -bd - 2, bz + by_], "r": 8.75, "h": 5, "axis": "y", "col": "#e63b3b", "name": "RESET"},
    ]
    return parts, comps
