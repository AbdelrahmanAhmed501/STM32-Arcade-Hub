"""All dimensions in millimetres. Edit here, then run:  python3 -m arcadecad.build"""

P = dict(
    # ---- material & laser -------------------------------------------------------
    T=3.0,                 # sheet thickness (set 6.0 for 6 mm MDF; everything re-derives)
    KERF=0.15,             # laser kerf; every cut path is offset by KERF/2 (outlines grow, holes shrink)
    CLEAR=0.2,             # extra clearance added to every component mounting hole
    FINGER_W=1e9,          # 1e9 = only 3 fingers per edge (least cut time); 20 = classic fine fingers
    SIDE_INSET=4.0,        # how far cross panels sit inside the side-panel outline (cabinet, skee-ball)
    MIN_BRIDGE=1.2,
    ENGRAVE_IDS=False,     # part-ID engraving off: saves laser time        # thinnest material allowed between two cuts (validation)

    # ---- sheets -------------------------------------------------------------------
    # rough laser-time model (set these to your shop's numbers)
    CUT_SPEED={"struct": 15.0, "clear": 12.0, "opal": 12.0},   # mm/s through-cut, 3 mm
    PIERCE_S=0.5, ENGRAVE_SPEED=100.0,                          # s per pierce, mm/s vector engrave
    SHEET_SIZES={"clear": (520.0, 350.0)},   # acrylic bought cut-to-size; MDF uses SHEET_W x SHEET_H
    SHEET_W=900.0, SHEET_H=600.0, SHEET_MARGIN=5.0, PART_GAP=3.0, CAL_SIZE=50.0,

    # ---- shared components ------------------------------------------------------
    START_SW=(20.0, 12.0),           # START switch body, every game (cut 20.2 x 12.2)
    BTN_HOLE=14.0,                   # every round button: 14 mm hole, clearance included
    M2_D=2.2, M3_D=3.2, IR_D=5.0, BTN12_D=12.0, BTN24_D=24.0, BTN30_D=30.0, SPEAKER_D=35.0,
    OLED_WIN=(27.0, 15.0), OLED_HOLES=(23.5, 23.8),    # 0.96in SSD1306 module (verify yours)
    LCD_FRAME=(71.2, 24.2), LCD_HOLES=(75.0, 31.0),    # 1602 character LCD
    SEG_WIN=(50.4, 19.0), SEG_HOLES=(58.0, 16.0),      # 0.56in 4-digit 7-segment (TM1637 type, verify)

    # ---- air hockey -------------------------------------------------------------
    AH_L=500.0, AH_W=280.0, AH_PLENUM_H=48.0, AH_RAIL_H=25.0, AH_GOAL_W=90.0,
    AH_BLOWERS=1, AH_INTAKE_D=116.0, AH_BLOWER_SCREWS=[(-52.5, -52.5), (52.5, -52.5), (52.5, 52.5), (-52.5, 52.5)], AH_BLOWER_SCREW_D=4.3,
    AH_FAN=(120.0, 120.0, 38.0),     # one 12 V 12037 1.6A fan inside the air box, blowing up
    AH_CABLE_X=400.0,
    AH_SHEET_TABS_X=[100.0, 250.0, 400.0], AH_SHEET_END_TABS=True, AH_SHEET_TABS_Y=[40.0, 240.0],
    AH_AIR_PITCH=25.0, AH_AIR_BORDER=30.0, AH_AIR_D=1.5, AH_CENTER_R=32.0, AH_CREASE_R=55.0,
    AH_CATCH=(110.0, 45.0, 32.0), AH_BEZEL=(130.0, 40.0, 40.0, 30.0),   # width, depth, height, z of bottom
    PUCK_D=35.0,

    # ---- arcade cabinet ---------------------------------------------------------
    AR_W=150.0,
    AR_PROFILE=[(0, 0), (170, 0), (170, 215), (105, 215), (95, 75), (0, 60)],   # open back
    # screen: four 8x8 modules, 38 x 38 mm measured (3.75 mm dots, 4.75 mm pitch), tiled 2 x 2 = 76 mm
    AR_MODULE=38.0, AR_MATRIX=76.0, AR_STACK=100.0, AR_STACK_HOLE_PITCH=88.0, AR_PITCH=4.75, AR_CELL=0.0, AR_LED_THICK=15.0,
    AR_BTN_PITCH=26.0,               # 3 x 3 button matrix pitch (B165L head is ~17.5 mm)
    BTN_B165L_D=12.0,                # B165L / PBS-33B type: 12 mm panel hole (measure your thread)

    # ---- skee-ball --------------------------------------------------------------
    SK_W=220.0, SK_D=600.0, SK_H=288.0, SK_LANE_DEG=10.0, SK_LANE_Z0=11.0, SK_RAIL=40.0,
    SK_MARQUEE_Y=344.0, SK_GUARD_Y=264.0, SK_KINK_Y=304.0, SK_KICK_DEG=25.0, SK_KICK_L=40.0,
    SK_BOARD_DEG=35.0, SK_BOARD_B0=(370.0, 83.4), SK_BOARD_L=260.0,
    SK_STOP_Y=300.0, SK_COLLECT_DEG=4.0,
    SK_WINDOW=(308.0, 378.0, 22.0, 56.0),          # ball pick-up window in both sides: y0, y1, z0, z1
    SK_BALL=30.0, SK_HOLE_D=40.0, SK_RIM=(23.0, 28.0), SK_RIM_LAYERS=3,   # rim inner/outer radius, 3 x 3 mm = 9 mm tall
    SK_BRACKET_DEPTH=22.0,
    SK_HOLES=[("10", 0.0, 45.0), ("20", 0.0, 105.0), ("50", 0.0, 165.0), ("100L", -70.0, 225.0), ("100R", 70.0, 225.0)],
)
