"""Side-profile enclosures: two identical side panels (the profile) plus cross panels
that span between them, each held by tabs through slots in both sides.

Profile coordinates are (y, z): y = depth from the front, z = height. World X runs
across the width; the sides sit at x in [-T, 0] and [W, W+T].
"""
import math
import numpy as np
from .core import Part, Frame, cut_through


def _unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


class Panel:
    def __init__(self, name, p0, p1, off, prio, flip, pid=None, mat="struct"):
        self.name, self.pid, self.mat = name, pid, mat
        self.p0, self.p1 = np.array(p0, float), np.array(p1, float)
        self.d = _unit(self.p1 - self.p0)
        self.n = np.array([-self.d[1], self.d[0]])        # left normal = material side
        self.off, self.prio, self.flip = off, prio, flip
        self.s0, self.s1 = 0.0, float(np.linalg.norm(self.p1 - self.p0))
        self.part = None

    def line(self, o):
        return self.p0 + o * self.n, self.d

    def param_on(self, o, other_pt, other_d):
        p, d = self.line(o)
        A = np.array([d, -other_d]).T
        s, _ = np.linalg.solve(A, other_pt - p)
        return s

    def pt(self, s, o=0.0):
        return self.p0 + s * self.d + o * self.n


class ProfileBox:
    def __init__(self, T, W, assembly, prefix):
        self.T, self.W, self.assembly, self.prefix = T, W, assembly, prefix
        self.panels = {}
        self.profile = None
        self.parts = []
        self._n = 0

    def pid(self):
        self._n += 1
        return f"{self.prefix}-{self._n:02d}"

    def add(self, name, p0, p1, off, prio, flip=True, mat="struct"):
        pn = Panel(name, p0, p1, off, prio, flip, mat=mat)
        self.panels[name] = pn
        return pn

    def join(self, a, b, owner=None):
        """Panel a's end meets panel b's start."""
        P, Q = self.panels[a], self.panels[b]
        T = self.T
        if owner is None:
            owner = a if P.prio >= Q.prio else b
        cr = P.d[0] * Q.d[1] - P.d[1] * Q.d[0]
        convex = cr > 0
        offs = lambda X: (X.off, X.off + T)
        Pout, Pin = P.line(P.off), P.line(P.off + T)
        Qout, Qin = Q.line(Q.off), Q.line(Q.off + T)
        sP = lambda L: [P.param_on(o, L[0], L[1]) for o in offs(P)]
        sQ = lambda L: [Q.param_on(o, L[0], L[1]) for o in offs(Q)]
        if convex:
            if owner == a:
                P.s1 = min(sP(Qout)); Q.s0 = max(sQ(Pin))
            else:
                Q.s0 = max(sQ(Pout)); P.s1 = min(sP(Qin))
        else:
            if owner == a:
                P.s1 = max(sP(Qin)); Q.s0 = max(sQ(Pout))
            else:
                Q.s0 = min(sQ(Pin)); P.s1 = min(sP(Qout))

    def frame(self, pn):
        W = self.W
        dy, dz = pn.d
        e = (0, pn.n[0], pn.n[1])
        if not pn.flip:
            y, z = pn.pt(pn.s0, pn.off)
            return Frame((W, y, z), (-1, 0, 0), (0, dy, dz), e)
        y, z = pn.pt(pn.s1, pn.off)
        return Frame((0, y, z), (1, 0, 0), (0, -dy, -dz), e)

    def build_sides(self, profile, pid=None, name="Side panel (x2, identical)"):
        T, W = self.T, self.W
        side = Part(pid or self.pid(), name, T, "struct", self.assembly)
        side.poly = [tuple(p) for p in profile]
        side.placements = [Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (-1, 0, 0)),
                           Frame((W, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0))]
        self.side = side
        self.parts.append(side)
        return side

    def build_panels(self, tab_len=22.0):
        T, W = self.T, self.W
        for name, pn in self.panels.items():
            Lp = pn.s1 - pn.s0
            part = Part(self.pid(), name, T, pn.mat, self.assembly)
            part.placements = [self.frame(pn)]
            part.rect(0, 0, W, Lp)
            part.Lp = Lp
            pn.part = part
            n = 1 if Lp < 55 else (2 if Lp < 400 else 3)      # few tabs = less cut time
            tl = min(tab_len, Lp * 0.55 / n)
            for i in range(n):
                c = (i + 0.5) * Lp / n
                for rect in ((-T, c - tl / 2, 0, c + tl / 2), (W, c - tl / 2, W + T, c + tl / 2)):
                    part.rect(*rect)
                    cut_through(self.side, part.placements[0], rect, T, self.side.placements[0])
            self.parts.append(part)
        return self.parts
