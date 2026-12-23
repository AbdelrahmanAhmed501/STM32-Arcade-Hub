"""Compact tabletop skee-ball: inclined lane with a kicker, flat sloped target board with
five 40 mm scoring holes (10 / 20 / 50 / 100 / 100), IR break-beam brackets under every
hole, ball collector with side pick-up windows, score marquee with START switch."""
import math
import numpy as np
from .core import Part, Frame, text_paths, cut_through
from .profile import ProfileBox


def build(P):
    T, CL, M = P["T"], P["CLEAR"], P["SIDE_INSET"]
    W = P["SK_W"]
    D, Hh = P["SK_D"], P["SK_H"]
    a = math.radians(P["SK_LANE_DEG"])
    pf = lambda y: P["SK_LANE_Z0"] + y * math.tan(a)
    rail = lambda y: pf(y) + P["SK_RAIL"]
    my = P["SK_MARQUEE_Y"]
    prof = [(0, 0), (D, 0), (D, Hh), (my, Hh), (my, Hh - 60), (P["SK_GUARD_Y"], rail(P["SK_GUARD_Y"])), (0, rail(0))]

    pb = ProfileBox(T, W, "Skee-ball", "SK")
    side = pb.build_sides(prof)
    wy0, wy1, wz0, wz1 = P["SK_WINDOW"]
    side.poly_holes.append([(wy0, wz0), (wy1, wz0), (wy1, wz1), (wy0, wz1)])   # ball pick-up window
    pb.add("Base", prof[0], prof[1], M, 9)
    pb.add("Back panel", prof[1], prof[2], M, 7, flip=False)
    pb.add("Hood", prof[2], prof[3], M, 8)
    pb.add("Score marquee", prof[3], prof[4], M, 6)
    pb.join("Base", "Back panel"); pb.join("Back panel", "Hood"); pb.join("Hood", "Score marquee")

    # lane (top surface = the line; material below)
    kink = np.array([P["SK_KINK_Y"], pf(P["SK_KINK_Y"])])
    pb.add("Lane", kink, (M, pf(M)), 0.0, 4)
    ka = math.radians(P["SK_KICK_DEG"])
    kick_top = kink + P["SK_KICK_L"] * np.array([math.cos(ka), math.sin(ka)])
    pb.add("Kicker", kick_top, kink, 0.0, 4)

    # target board: bottom edge B0, leaning back at SK_BOARD_DEG
    ba = math.radians(P["SK_BOARD_DEG"])
    B0 = np.array(P["SK_BOARD_B0"])
    B1 = B0 + P["SK_BOARD_L"] * np.array([math.cos(ba), math.sin(ba)])
    pb.add("Target board", B1, B0, 0.0, 4)

    # No return channel under the lane (the lane starts almost on the table). Balls that
    # drop through the holes or the gutter land on a short collector floor that slopes
    # forward to a stop panel under the kicker; pick them up through the side windows.
    back_in = D - M - T
    sy = P["SK_STOP_Y"]
    lane_under = pf(sy) - T / math.cos(a) - 0.4
    pb.add("Ball stop", (sy, lane_under), (sy, M + T), 0.0, 4)
    rf = math.radians(P["SK_COLLECT_DEG"])
    y_front, y_back = sy + T, back_in - 0.3
    z_front = M + T + T
    pb.add("Ball collector floor", (y_back, z_front + (y_back - y_front) * math.tan(rf)), (y_front, z_front), 0.0, 4)

    parts = pb.build_panels()
    by = {p.name: p for p in parts}

    # --------------------------------------------------------------- target board
    # Sloped board with five 40 mm holes, each bounded by a raised rim (stacked rings).
    # A ball that misses rolls down the board into the gutter.
    board = by["Target board"]
    fb = board.placements[0]
    rh = P["SK_HOLE_D"] / 2
    holes = {lab: (W / 2 + dx, u) for lab, dx, u in P["SK_HOLES"]}
    r0, r1 = P["SK_RIM"]
    for lab, (x, y) in holes.items():
        board.hole(x, y, 2 * rh)
        side_ = -1 if lab == "100R" else 1                      # score number beside the rim
        board.engrave += text_paths(lab.rstrip("LR"), x + side_ * (r1 + 12), y, 6)
    if max(u for _, _, u in P["SK_HOLES"]) + P["SK_RIM"][1] + 3 > board.Lp:
        raise ValueError("target board too short for the hole layout")
    board.no_label = True

    # IR break-beam brackets under each hole (two plates per hole)
    ir = P["IR_D"] + CL
    gapx = rh + 2.5
    Lh = rh + 4
    depth = P["SK_BRACKET_DEPTH"]
    br = Part(pb.pid(), "IR sensor bracket", T, "struct", "Skee-ball")
    br.rect(0, 0, 2 * Lh, depth)
    br.hole(Lh, depth / 2, ir)
    tabs = [(6, -T, 16, 0), (2 * Lh - 16, -T, 2 * Lh - 6, 0)]
    for r_ in tabs:
        br.rect(*r_)
    for lab, (hx, hy) in holes.items():
        for x0 in (hx - gapx - T, hx + gapx):
            fr = Frame(fb.world(x0, hy - Lh, T), fb.v, fb.e, (1, 0, 0))
            br.placements.append(fr)
            for r_ in tabs:
                cut_through(board, fr, r_, T, fb)
    br.no_label = True
    parts.append(br)

    # raised rim around every hole: SK_RIM_LAYERS stacked MDF rings glued on the board
    rim = Part(pb.pid(), f"Hole rim ring (glue {P['SK_RIM_LAYERS']} per hole)", T, "struct", "Skee-ball")
    rim.outer_circle = (0.0, 0.0, r1)
    rim.hole(0, 0, 2 * r0)
    rim.no_label = True
    for lab, (hx, hy) in holes.items():
        for k in range(P["SK_RIM_LAYERS"]):
            rim.placements.append(Frame(fb.world(hx, hy, -(k + 1) * T), fb.u, fb.v, fb.e))
    parts.append(rim)

    # ------------------------------------------------------------------- marquee
    # score display + START switch; no speaker anywhere in the project
    mq = by["Score marquee"]
    Lm = mq.Lp
    dw, dh = P["SEG_WIN"]
    mcx, mcy = W / 2 - 25, Lm / 2
    mq.cut_rect(mcx - (dw + CL) / 2, mcy - (dh + CL) / 2, mcx + (dw + CL) / 2, mcy + (dh + CL) / 2)
    for sx in (-1, 1):
        for sy in (-1, 1):
            mq.hole(mcx + sx * P["SEG_HOLES"][0] / 2, mcy + sy * P["SEG_HOLES"][1] / 2, P["M2_D"] + CL)
    sw, sh = P["START_SW"]
    sx_, sy_ = W - 35, Lm / 2 + 5
    mq.cut_rect(sx_ - (sw + CL) / 2, sy_ - (sh + CL) / 2, sx_ + (sw + CL) / 2, sy_ + (sh + CL) / 2)
    mq.engrave += text_paths("START", sx_, sy_ - 14, 3.0)
    mq.no_label = True

    # ---------------------------------------------------------------- back panel
    bk = by["Back panel"]
    bk.cut_rect(W / 2 - 10, 85, W / 2 + 10, 95)          # sensor / display cable to the controller

    # ------------------------------------------------------------------ components
    comps = []
    fm = mq.placements[0]
    comps.append({"kind": "panel", "c": fm.world(mcx, mcy, T + 1).round(2).tolist(), "u": list(fm.u), "v": list(fm.v),
                  "w": dw - 2, "h": dh - 2, "col": "#1a0505", "glow": "#ff4a3d", "name": "score display", "text": "0420"})
    comps.append({"kind": "box", "c": fm.world(sx_, sy_, -3).round(2).tolist(), "s": [sw, sh, 6], "col": "#21c45d", "name": "START switch"})
    return parts, comps
