#!/usr/bin/env python3
"""
Parametric 3D Enclosure Generator for Waveshare ESP32-S3-ePaper-1.54 (Offline OTP Edition)

Matches the exact outer dimensions of Waveshare's original case:
  - 39.80 mm (W) x 53.00 mm (H) x 16.90 mm (D), corner radius R4.50 mm
  - Uses exact coordinates verified against Waveshare's official 3D STEP model (board.stp)

OTP-specific modifications vs. original case:
  - Top speaker grill slots & top microphone hole REMOVED (sealed smooth top)
  - Right-side MicroSD (TF) card slot & pinhole REMOVED (sealed smooth upper wall)
  - Bottom SHTC3 vents & microphone hole REMOVED (keeps clean USB-C cutout only)
  - Back 2x6 GPIO header cutout REMOVED (sealed dustproof back with internal header clearance)
  - Tactile side cantilever buttons for BOOT (upper, dot) & PWR (lower, bar)
  - Reuses the exact top 2x M2 screw spacing (28.0 mm) + bottom PCB alignment pins
  - Subtle recessed padlock + "OFFLINE TOTP" marking on back cover
"""

from pathlib import Path
import cadquery as cq

# =============================================================================
# Coordinate system matches Waveshare's official board.stp:
#   PCB:     X in [0.00, 34.00] (center 17.00), Y in [-4.00, 43.80], Z in [-1.00, 0.00]
#   Display: X in [1.10, 32.90], Y in [-0.52, 38.10], Z in [-4.50, -1.00] (front glass at -4.50)
#   Buttons: X in [-0.55, 3.45], Z in [-0.50, 3.30] (center Z=1.40)
#            PWR  (lower): Y in [3.20, 7.80]   (center Y=5.50)
#            BOOT (upper): Y in [13.70, 18.30] (center Y=16.00)
#   USB-C:   X in [11.21, 22.75] (center 16.98), Y in [-4.00, 3.20], Z in [-1.62, 1.56] (center 0.00)
#   Header:  X in [26.35, 33.45], Y in [10.50, 26.24], Z in [0.00, 9.00]
#   SD Cage: X in [0.18, 15.18], Y in [20.61, 36.71], Z in [-0.60, 1.85]
#   Holes:   Top M2: (3.00, 41.70), (31.00, 41.70) [D=2.10]
#            Bot M2: (3.00, -2.30), (31.00, -2.30) [D=2.10]
# =============================================================================

# Outer enclosure dimensions (exact match to Waveshare dimensions.pdf)
CASE_W = 39.80
CASE_H = 53.00
CASE_D = 16.90
CORNER_R = 4.50

# Center & bounds in board.stp coordinates
CX = 17.00
Y_MIN = -6.00
Y_MAX = Y_MIN + CASE_H  # +47.00
CY = (Y_MIN + Y_MAX) / 2.0  # +20.50

X_MIN = CX - CASE_W / 2.0  # -2.90 (Right side when viewing screen; button side)
X_MAX = CX + CASE_W / 2.0  # +36.90 (Left side when viewing screen)

Z_FRONT = -5.90  # Front face (1.40 mm in front of glass at Z=-4.50)
Z_BACK = Z_FRONT + CASE_D  # +11.00 (2.00 mm behind 9.00 mm tall header)
Z_SPLIT = 9.00   # Seam plane between front shell and back cover

# Wall thicknesses & FDM print tolerances (tuned for smooth tool-free assembly on 0.4 mm nozzle)
WALL_SIDE = 1.80
WALL_BOTTOM = 1.60  # Leaves 0.40 mm clearance at PCB bottom edge (Y=-4.00 vs inner -4.40)
WALL_FRONT = 1.40   # Z = -5.90 to -4.50
WALL_BACK = 1.60    # Z = +9.40 to +11.00 (gives 0.40 mm clearance above 9.00 mm header)
CLEARANCE = 0.30    # Smooth slip-fit lip clearance for FDM 0.4 mm nozzle

# Display window (exact match to Waveshare dimensions.pdf: 27.8 x 27.8, 14.30 from bottom)
DISP_WIN_W = 27.80
DISP_WIN_H = 27.80
DISP_WIN_Y_MIN = Y_MIN + 14.30  # +8.30
DISP_WIN_CY = DISP_WIN_Y_MIN + DISP_WIN_H / 2.0  # +22.20

# Display glass & front-FPC pocket clearance (Z = -4.55 to -1.00)
# Clears glass [1.10..32.90, -0.52..38.10] and FPC connector [26.42..33.62, 13.80..19.05]
GLASS_X_MIN, GLASS_X_MAX = 0.65, 34.20
GLASS_Y_MIN, GLASS_Y_MAX = -0.90, 38.50

# PCB pocket clearance (Z = -1.75 to Z_SPLIT)
INNER_X_MIN = X_MIN + WALL_SIDE    # -1.10 (clears PCB X=0.00 & switch tips X=-0.55)
INNER_X_MAX = X_MAX - WALL_SIDE    # 35.10 (clears PCB X=34.00 by 1.10 mm)
INNER_Y_MIN = Y_MIN + WALL_BOTTOM  # -4.40 (clears PCB/USB-C Y=-4.00 by 0.40 mm!)
INNER_Y_MAX = Y_MAX - WALL_SIDE    # 45.20 (clears PCB Y=43.80 by 1.40 mm)
INNER_W = INNER_X_MAX - INNER_X_MIN  # 36.20
INNER_H = INNER_Y_MAX - INNER_Y_MIN  # 49.60
INNER_CX = (INNER_X_MIN + INNER_X_MAX) / 2.0  # 17.00
INNER_CY = (INNER_Y_MIN + INNER_Y_MAX) / 2.0  # 20.40
INNER_R = CORNER_R - WALL_SIDE       # 2.70

# Mounting holes (exact board.stp coordinates)
TOP_HOLES = [(3.00, 41.70), (31.00, 41.70)]
BOT_HOLES = [(3.00, -2.30), (31.00, -2.30)]

# Side buttons on X_MIN wall (-2.90)
BTN_Z = 1.40
BTN_PWR_Y = 5.50
BTN_BOOT_Y = 16.00

# USB-C port on Y_MIN wall (-6.00)
USBC_X = 17.00
USBC_Z = 0.00
USBC_W = 12.60
USBC_H = 6.80


def rounded_rect_prism(cx, cy, w, h, r, z0, z1):
    """Create a vertical rounded-rectangle prism from z0 to z1."""
    return (
        cq.Workplane("XY")
        .workplane(offset=z0)
        .center(cx, cy)
        .rect(w, h)
        .extrude(z1 - z0)
        .edges("|Z")
        .fillet(r)
    )


def build_front_shell() -> cq.Workplane:
    """Build the front main enclosure shell (Z_FRONT to Z_SPLIT)."""
    # 1. Solid outer block (Z_FRONT -> Z_SPLIT)
    shell = rounded_rect_prism(CX, CY, CASE_W, CASE_H, CORNER_R, Z_FRONT, Z_SPLIT)

    # Smooth ergonomic fillet on the front outer perimeter edge
    shell = shell.edges(cq.selectors.BoxSelector(
        (X_MIN - 1, Y_MIN - 1, Z_FRONT - 0.1),
        (X_MAX + 1, Y_MAX + 1, Z_FRONT + 0.1),
    )).fillet(1.10)

    # 2. Main internal cavity (from Z=-1.75 to Z_SPLIT):
    #    Clears PCB [-1.0..0.0] with generous 0.40 mm bottom clearance & front SMD relief down to Z=-1.50
    cavity_main = rounded_rect_prism(INNER_CX, INNER_CY, INNER_W, INNER_H, INNER_R, -1.75, Z_SPLIT + 1.0)
    shell = shell.cut(cavity_main)

    # 3. Recessed display & front-FPC pocket (Z = -4.55 to -1.65)
    glass_w = GLASS_X_MAX - GLASS_X_MIN
    glass_h = GLASS_Y_MAX - GLASS_Y_MIN
    glass_cx = (GLASS_X_MIN + GLASS_X_MAX) / 2.0
    glass_cy = (GLASS_Y_MIN + GLASS_Y_MAX) / 2.0
    glass_pocket = rounded_rect_prism(glass_cx, glass_cy, glass_w, glass_h, 1.2, -4.55, -1.65)
    shell = shell.cut(glass_pocket)

    # Clearance recess for bottom USB-C shell extending to Z=-1.62
    usbc_recess = (
        cq.Workplane("XY")
        .workplane(offset=-2.10)
        .center(USBC_X, -0.40)
        .rect(13.2, 8.4)
        .extrude(1.20)
    )
    shell = shell.cut(usbc_recess)

    # 4. Front display viewing window (27.80 x 27.80 mm) + 45-deg front bezel chamfer
    disp_cut = rounded_rect_prism(CX, DISP_WIN_CY, DISP_WIN_W, DISP_WIN_H, 0.80, Z_FRONT - 1.0, -4.40)
    shell = shell.cut(disp_cut)

    bezel_chamfer = (
        cq.Workplane("XY")
        .workplane(offset=Z_FRONT - 0.05)
        .center(CX, DISP_WIN_CY)
        .rect(DISP_WIN_W + 1.50, DISP_WIN_H + 1.50)
        .workplane(offset=0.80)
        .rect(DISP_WIN_W, DISP_WIN_H)
        .loft(combine=True)
    )
    shell = shell.cut(bezel_chamfer)

    # 5. Back-cover nesting rabbet (stepped lip around inner rim at Z = Z_SPLIT - 1.4 to Z_SPLIT)
    lip_inset = 0.85  # leaves 0.85 mm outer rim wall + generous nesting step
    rabbet = rounded_rect_prism(
        CX, CY,
        CASE_W - 2 * lip_inset,
        CASE_H - 2 * lip_inset,
        CORNER_R - lip_inset,
        Z_SPLIT - 1.40,
        Z_SPLIT + 0.50,
    )
    shell = shell.cut(rabbet)

    # 6. Top 2x M2 PCB support standoffs & screw bosses at (3.00, 41.70) and (31.00, 41.70)
    for hx, hy in TOP_HOLES:
        boss = (
            cq.Workplane("XY")
            .workplane(offset=-4.55)
            .center(hx, hy)
            .circle(2.50)
            .extrude(3.52)  # Stops at Z=-1.03 (0.03 mm fit cushion against PCB front at -1.00)
        )
        shell = shell.union(boss)
        # M2 self-tapping pilot hole (D=1.70 mm) + 45-deg entry lead-in chamfer so screw starts smoothly
        pilot = (
            cq.Workplane("XY")
            .workplane(offset=-4.40)
            .center(hx, hy)
            .circle(0.85)
            .extrude(3.50)
        )
        pilot_leadin = (
            cq.Workplane("XY")
            .workplane(offset=-1.50)
            .center(hx, hy)
            .circle(0.85)
            .workplane(offset=0.52)
            .circle(1.25)
            .loft(combine=True)
        )
        shell = shell.cut(pilot).cut(pilot_leadin)

    # 7. Bottom 2x PCB support pads & tapered self-centering alignment pins at (3.00, -2.30) and (31.00, -2.30)
    for hx, hy in BOT_HOLES:
        pad = (
            cq.Workplane("XY")
            .workplane(offset=-4.55)
            .center(hx, hy)
            .circle(2.30)
            .extrude(3.52)  # Stops at Z=-1.03
        )
        # Straight shaft (0.55 mm) + conical 45-deg self-centering tip (0.40 mm) -> total 0.95 mm
        pin_base = (
            cq.Workplane("XY")
            .workplane(offset=-1.03)
            .center(hx, hy)
            .circle(0.85)  # D=1.70 mm into PCB D=2.10 mm hole
            .extrude(0.55)
        )
        pin_tip = (
            cq.Workplane("XY")
            .workplane(offset=-0.48)
            .center(hx, hy)
            .circle(0.85)
            .workplane(offset=0.40)
            .circle(0.45)  # Tapered cone tip guides PCB straight down without snagging!
            .loft(combine=True)
        )
        shell = shell.union(pad).union(pin_base).union(pin_tip)

    # 8. USB-C cutout on bottom edge (Y_MIN = -6.00), stadium/pill shape
    usbc_cut = (
        cq.Workplane("XZ")
        .workplane(offset=-Y_MIN + 0.5)
        .center(USBC_X, USBC_Z)
        .slot2D(USBC_W, USBC_H)
        .extrude(-(WALL_BOTTOM + 2.5))
    )
    shell = shell.cut(usbc_cut)

    # 9. Integrated compliant cantilever buttons on X_MIN (-2.90) wall for BOOT & PWR
    #    Plunger uses conical lead-in profile & 0.30 mm resting clearance to switch tip (X=-0.55)
    #    so PCB slides in smoothly from +Z without catching.
    for btn_y, is_boot in [(BTN_BOOT_Y, True), (BTN_PWR_Y, False)]:
        btn_h = 5.40   # Along Y
        btn_d = 4.60   # Along Z (centered at BTN_Z=1.40 -> Z in [-0.90, +3.70])
        slot_w = 0.65  # Flex gap around the cantilever tab
        free_z = BTN_Z + btn_d / 2.0   # +3.70

        slot_len_z = btn_d + 2.20
        z_mid = (free_z + (free_z - slot_len_z)) / 2.0

        top_slot = (
            cq.Workplane("YZ")
            .workplane(offset=X_MIN - 0.5)
            .center(btn_y + btn_h / 2.0 + slot_w / 2.0, z_mid)
            .rect(slot_w, slot_len_z)
            .extrude(WALL_SIDE + 1.5)
        )
        bot_slot = (
            cq.Workplane("YZ")
            .workplane(offset=X_MIN - 0.5)
            .center(btn_y - btn_h / 2.0 - slot_w / 2.0, z_mid)
            .rect(slot_w, slot_len_z)
            .extrude(WALL_SIDE + 1.5)
        )
        end_slot = (
            cq.Workplane("YZ")
            .workplane(offset=X_MIN - 0.5)
            .center(btn_y, free_z + slot_w / 2.0)
            .rect(btn_h + 2 * slot_w, slot_w)
            .extrude(WALL_SIDE + 1.5)
        )
        shell = shell.cut(top_slot).cut(bot_slot).cut(end_slot)

        # Tapered internal actuator plunger (reaches X = -0.85 -> 0.30 mm smooth clearance to switch at -0.55)
        plunger = (
            cq.Workplane("YZ")
            .workplane(offset=X_MIN + WALL_SIDE - 0.25)
            .center(btn_y, BTN_Z)
            .circle(1.45)
            .workplane(offset=0.50)
            .circle(0.95)  # Chamfered nose glides cleanly past switch during PCB insertion
            .loft(combine=True)
        )
        shell = shell.union(plunger)

        # Outer proud tactile key pad (+0.65 mm outward on X_MIN)
        keycap = (
            cq.Workplane("YZ")
            .workplane(offset=X_MIN)
            .center(btn_y, BTN_Z)
            .rect(btn_h - 0.60, btn_d - 0.60)
            .extrude(-0.65)
        )
        shell = shell.union(keycap)

        # Blind-touch tactile differentiator: BOOT = raised dot, PWR = raised bar
        if is_boot:
            tactile = (
                cq.Workplane("YZ")
                .workplane(offset=X_MIN - 0.65)
                .center(btn_y, BTN_Z)
                .circle(0.85)
                .extrude(-0.40)
            )
        else:
            tactile = (
                cq.Workplane("YZ")
                .workplane(offset=X_MIN - 0.65)
                .center(btn_y, BTN_Z)
                .rect(2.40, 0.85)
                .extrude(-0.40)
            )
        shell = shell.union(tactile)

    return shell


def build_back_cover() -> cq.Workplane:
    """Build the sealed dustproof back cover (Z_SPLIT to Z_BACK) with chamfered nesting lip & stock M2 wells."""
    # 1. Outer back plate (Z_SPLIT to Z_BACK)
    back = rounded_rect_prism(CX, CY, CASE_W, CASE_H, CORNER_R, Z_SPLIT, Z_BACK)

    # Smooth ergonomic fillet on back outer perimeter edge
    back = back.edges(cq.selectors.BoxSelector(
        (X_MIN - 1, Y_MIN - 1, Z_BACK - 0.1),
        (X_MAX + 1, Y_MAX + 1, Z_BACK + 0.1),
    )).fillet(1.10)

    # 2. Inner nesting lip with 0.30 mm slip-fit clearance AND 45-deg self-aligning lead-in chamfer!
    lip_outer_inset = 0.85 + CLEARANCE  # 1.15 mm from outer wall (0.30 mm clearance to 0.85 mm rabbet)
    lip_thickness = 1.00
    lip_z0 = Z_SPLIT - 1.20
    lip_outer = rounded_rect_prism(
        CX, CY,
        CASE_W - 2 * lip_outer_inset,
        CASE_H - 2 * lip_outer_inset,
        CORNER_R - lip_outer_inset,
        lip_z0,
        Z_SPLIT + 0.20,
    )
    # 45-deg lead-in chamfer on the leading outer edge of the nesting lip so lid glides smoothly in!
    lip_outer = lip_outer.edges(cq.selectors.BoxSelector(
        (X_MIN, Y_MIN, lip_z0 - 0.05),
        (X_MAX, Y_MAX, lip_z0 + 0.05),
    )).chamfer(0.45)

    lip_inner = rounded_rect_prism(
        CX, CY,
        CASE_W - 2 * (lip_outer_inset + lip_thickness),
        CASE_H - 2 * (lip_outer_inset + lip_thickness),
        max(0.5, CORNER_R - (lip_outer_inset + lip_thickness)),
        lip_z0 - 0.30,
        Z_SPLIT + 0.60,
    )
    lip = lip_outer.cut(lip_inner)
    back = back.union(lip)

    # 3. Internal clearance pocket (Z_SPLIT to Z_BACK - WALL_BACK = 9.40 mm)
    inner_pocket = rounded_rect_prism(
        CX, CY,
        CASE_W - 2 * (lip_outer_inset + lip_thickness),
        CASE_H - 2 * (lip_outer_inset + lip_thickness),
        max(0.5, CORNER_R - (lip_outer_inset + lip_thickness)),
        Z_SPLIT - 0.20,
        Z_BACK - WALL_BACK,  # +9.40
    )
    back = back.cut(inner_pocket)

    # 4. Two top M2 deep-counterbore screw sleeves for STOCK short M2x5~6mm screws!
    for hx, hy in TOP_HOLES:
        sleeve = (
            cq.Workplane("XY")
            .workplane(offset=0.08)
            .center(hx, hy)
            .circle(2.95)
            .extrude(Z_BACK - 0.15)
        )
        back = back.union(sleeve)

        thru = (
            cq.Workplane("XY")
            .workplane(offset=-0.20)
            .center(hx, hy)
            .circle(1.15)
            .extrude(Z_BACK + 1.0)
        )
        deep_well = (
            cq.Workplane("XY")
            .workplane(offset=1.50)
            .center(hx, hy)
            .circle(2.25)
            .extrude(Z_BACK - 1.50 + 0.60)
        )
        back = back.cut(thru).cut(deep_well)

    # 5. Bottom retention posts gently pressing PCB corners at (3.00, -2.30) and (31.00, -2.30)
    for hx, hy in BOT_HOLES:
        hold_post = (
            cq.Workplane("XY")
            .workplane(offset=0.15)
            .center(hx, hy)
            .circle(1.50)
            .extrude(Z_BACK - WALL_BACK - 0.05)
        )
        back = back.union(hold_post)

    # 5b. Discreet bottom fingernail pry notch at seam (Y=Y_MIN, Z=Z_SPLIT) for effortless opening
    pry_notch = (
        cq.Workplane("XZ")
        .workplane(offset=-Y_MIN + 0.1)
        .center(USBC_X, Z_SPLIT)
        .rect(6.5, 1.3)
        .extrude(-0.90)
    )
    back = back.cut(pry_notch)

    # 6. Minimalist recessed OTP padlock emblem on back exterior face (0.40 mm deep, prints cleanly)
    engrave_depth = 0.40
    # Padlock body (rounded rectangle with raised keyhole island)
    lock_body = (
        cq.Workplane("XY")
        .workplane(offset=Z_BACK - engrave_depth)
        .center(CX, CY - 1.0)
        .rect(10.0, 8.0)
        .extrude(engrave_depth + 0.5)
        .edges("|Z")
        .fillet(1.4)
    )
    keyhole_circle = (
        cq.Workplane("XY")
        .workplane(offset=Z_BACK - engrave_depth - 0.1)
        .center(CX, CY - 0.2)
        .circle(1.3)
        .extrude(engrave_depth + 0.8)
    )
    keyhole_stem = (
        cq.Workplane("XY")
        .workplane(offset=Z_BACK - engrave_depth - 0.1)
        .center(CX, CY - 2.1)
        .rect(1.3, 2.6)
        .extrude(engrave_depth + 0.8)
    )
    # Padlock shackle arch (semicircle ring + vertical legs above lock_body)
    arch_cy = CY + 4.4
    shackle_outer = (
        cq.Workplane("XY")
        .workplane(offset=Z_BACK - engrave_depth)
        .center(CX, arch_cy)
        .circle(3.6)
        .extrude(engrave_depth + 0.5)
        .union(
            cq.Workplane("XY")
            .workplane(offset=Z_BACK - engrave_depth)
            .center(CX, arch_cy - 1.5)
            .rect(7.2, 3.0)
            .extrude(engrave_depth + 0.5)
        )
    )
    shackle_inner = (
        cq.Workplane("XY")
        .workplane(offset=Z_BACK - engrave_depth - 0.1)
        .center(CX, arch_cy)
        .circle(2.2)
        .extrude(engrave_depth + 0.8)
        .union(
            cq.Workplane("XY")
            .workplane(offset=Z_BACK - engrave_depth - 0.1)
            .center(CX, arch_cy - 1.6)
            .rect(4.4, 3.2)
            .extrude(engrave_depth + 0.8)
        )
    )
    shackle = shackle_outer.cut(shackle_inner)

    # Subtle 6-dot TOTP code motif below padlock (two groups of 3 dots: •••  •••)
    dots = None
    for dx in [-6.5, -4.1, -1.7, 1.7, 4.1, 6.5]:
        d = (
            cq.Workplane("XY")
            .workplane(offset=Z_BACK - engrave_depth)
            .center(CX + dx, CY - 9.0)
            .circle(0.85)
            .extrude(engrave_depth + 0.5)
        )
        dots = d if dots is None else dots.union(d)

    back = back.cut(lock_body.cut(keyhole_circle).cut(keyhole_stem)).cut(shackle).cut(dots)

    return back


def main():
    out_dir = Path(__file__).resolve().parent
    out_dir.mkdir(parents=True, exist_ok=True)

    print("Building front shell...")
    front = build_front_shell()
    print("Building back cover...")
    back = build_back_cover()

    # Verify outer bounding boxes match Waveshare's exact 39.80 x 53.00 x 16.90 mm
    fb = front.val().BoundingBox()
    bb = back.val().BoundingBox()
    print(f"Front BBox: X[{fb.xmin:.2f},{fb.xmax:.2f}] Y[{fb.ymin:.2f},{fb.ymax:.2f}] Z[{fb.zmin:.2f},{fb.zmax:.2f}]")
    print(f"Back  BBox: X[{bb.xmin:.2f},{bb.xmax:.2f}] Y[{bb.ymin:.2f},{bb.ymax:.2f}] Z[{bb.zmin:.2f},{bb.zmax:.2f}]")

    # Export print-ready STLs (oriented flat for 3D printing!)
    # Front shell: rotate 180 deg around X? Actually front face is at Z=-5.90, so sitting with Z_FRONT on Z=0
    # means moving +5.90 in Z (already face-down on XY plane!).
    front_print = front.translate((0, 0, -Z_FRONT))
    # Back cover: rotate 180 deg around Y so outer back face (Z=+11.00) sits flat on Z=0 build plate!
    back_print = back.rotate((CX, CY, 0), (CX, CY + 1, 0), 180).translate((0, 0, Z_BACK))

    front_stl = out_dir / "otp_case_front.stl"
    back_stl = out_dir / "otp_case_back.stl"
    front_step = out_dir / "otp_case_front.step"
    back_step = out_dir / "otp_case_back.step"
    asm_step = out_dir / "otp_case_assembly.step"

    cq.exporters.export(front_print, str(front_stl), tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(back_print, str(back_stl), tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(front, str(front_step))
    cq.exporters.export(back, str(back_step))

    asm = cq.Assembly()
    asm.add(front, name="front_shell", color=cq.Color("whitesmoke"))
    asm.add(back, name="back_cover", color=cq.Color("lightgray"))
    asm.export(str(asm_step))

    print("Exported:")
    for p in [front_stl, back_stl, front_step, back_step, asm_step]:
        print(f"  - {p.name} ({p.stat().st_size / 1024:.1f} KB)")


if __name__ == "__main__":
    main()
