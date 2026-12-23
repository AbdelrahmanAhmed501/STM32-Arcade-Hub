# Laser-cut enclosures

All three enclosures (air hockey, arcade cabinet and skee-ball) come from one parametric Python generator.

| Path | Contents |
|---|---|
| `sheets/` | 3 MDF sheets (900 × 600 mm, 3 mm) and 1 acrylic sheet (520 × 350 mm). Each has a `.dxf` (R12, mm), a `.svg`, a `.png` preview and a `_MAP.png` with every part labelled |
| `cut_list.json` | every part: its sheet, cut length, pierces and estimated laser time |
| `arcadecad/` | the generator. Edit `params.py`, then run `python3 -m arcadecad.build out` from this folder |
| `viewer/index.html` | interactive 3D assembly viewer. Open it in a browser |

**Layers**

| Layer | Colour | Contents |
|---|---|---|
| CUT | red (255, 0, 0) | through-cuts |
| ENGRAVE | blue (0, 0, 255) | START / RESET labels and skee-ball scores |

**Already built into the drawings**
- 0.15 mm kerf compensation. Turn kerf offset **off** in your laser software.
- 14 mm round button holes.
- 20.2 × 12.2 mm cutouts for the START switches.
- +0.2 mm clearance on the other component holes.
- A 50 mm calibration square on every sheet.
