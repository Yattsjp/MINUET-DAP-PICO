"""Writes the project library: bd34353_dac.kicad_sym and bd34353_dac.pretty/."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.dirname(HERE)
STOCK_FP = '/usr/share/kicad/footprints'


def pin(num, name, etype, x, y, ang, hide=False):
    h = ' hide' if hide else ''
    return (f'      (pin {etype} line (at {x:g} {y:g} {ang}) (length 2.54){h}\n'
            f'        (name "{name}" (effects (font (size 1.27 1.27))))\n'
            f'        (number "{num}" (effects (font (size 1.27 1.27)))))\n')


def symbol(name, ref, value, fp, desc, w, top, bottom, left, right):
    """left/right: lists of (num, name, type) from top to bottom; None = gap."""
    rows = max(len(left), len(right))
    h = (rows + 1) * 2.54
    x0, y0 = -w / 2, h / 2
    s = f'  (symbol "{name}" (in_bom yes) (on_board yes)\n'
    s += f'    (property "Reference" "{ref}" (at {x0:g} {y0 + 1.27:g} 0) (effects (font (size 1.27 1.27)) (justify left)))\n'
    s += f'    (property "Value" "{value}" (at {x0:g} {-y0 - 1.27:g} 0) (effects (font (size 1.27 1.27)) (justify left)))\n'
    s += f'    (property "Footprint" "{fp}" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n'
    s += f'    (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n'
    s += f'    (property "ki_description" "{desc}" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n'
    s += f'    (symbol "{name}_0_1"\n      (rectangle (start {x0:g} {y0:g}) (end {-x0:g} {-y0:g}) (stroke (width 0.254) (type default)) (fill (type background))))\n'
    s += f'    (symbol "{name}_1_1"\n'
    for side, lst in ((0, left), (1, right)):
        for i, p in enumerate(lst):
            if p is None:
                continue
            y = y0 - 2.54 * (i + 1)
            if side == 0:
                s += pin(p[0], p[1], p[2], x0 - 2.54, y, 0, len(p) > 3)
            else:
                s += pin(p[0], p[1], p[2], -x0 + 2.54, y, 180, len(p) > 3)
    s += '    )\n  )\n'
    return s


def bd34353():
    P, I, O, B, N = 'power_in', 'input', 'output', 'bidirectional', 'passive'
    left = [
        (10, 'DVDDIO1', P), (53, 'DVDDIO2', P), (6, 'DVDD1', P), (16, 'DVDD1', P), (55, 'DVDD1', P),
        (54, 'DVDD2', P), None,
        (52, 'MCLK', I), (11, 'BCLK/DSDCLK', I), (12, 'LRCLK/DSD2', I), (13, 'DIN1/DSD1', I),
        (15, 'DIN2', I), None, (2, 'SDA', B), (3, 'SCL', I), (4, 'ADDR1', I), (5, 'ADDR2', I),
        (56, 'RESETB', I), None,
        (7, 'TEST1', N), (9, 'TEST2', N), (17, 'TEST3', N), (18, 'TEST4', N), (19, 'TEST5', N),
        (20, 'TEST6', N), None,
        (1, 'DGND1', P), (8, 'DGND1', P), (14, 'DGND1', P), (51, 'DGND2', P)]
    right = [
        (39, 'AVCC_L', P), (40, 'AVCC_L', P), (41, 'AVCC_L', P), (42, 'AVCC_L', P),
        (43, 'AVCC1_L', P), (48, 'AVCC2_L', P), (49, 'AVCC3_L', P),
        (45, 'IOUT_LP', O), (46, 'IOUT_LN', O), (38, 'VREF_L', N), (36, 'EXT_RES_L', N),
        (37, 'AVCC', P), (34, 'AGND', P),
        (35, 'EXT_RES_R', N), (33, 'VREF_R', N), (26, 'IOUT_RP', O), (25, 'IOUT_RN', O),
        (28, 'AVCC1_R', P), (23, 'AVCC2_R', P), (22, 'AVCC3_R', P),
        (29, 'AVCC_R', P), (30, 'AVCC_R', P), (31, 'AVCC_R', P), (32, 'AVCC_R', P),
        (44, 'AGND1_L', P), (47, 'AGND2_L', P), (50, 'AGND3_L', P),
        (27, 'AGND1_R', P), (24, 'AGND2_R', P), (21, 'AGND3_R', P), (57, 'EP (AGND)', P)]
    return symbol('BD34353MWV', 'U', 'BD34353MWV', 'bd34353_dac:ROHM_UQFN056V7070',
                  'ROHM 32-bit stereo current-output audio DAC, UQFN056V7070', 30.48, [], [], left, right)


def module():
    P, O, N = 'power_in', 'power_out', 'passive'
    left = [(1, 'VIN', P), (2, 'EN', N), (3, 'GND', P)]
    right = [(4, 'VPOS', O), (5, 'VPOS', N), (6, 'GND', N), (7, 'GND', N), (8, 'VNEG', O), (9, 'VNEG', N)]
    return symbol('TPS65131_Module', 'U', 'TPS65131 module', 'bd34353_dac:TPS65131_Module',
                  'TPS65131 +-12 V boost/inverter module (9 pins, 24.1 x 20.1 mm)', 15.24, [], [], left, right)


def jack():
    N = 'passive'
    left = [(4, 'L (tip)', N), (3, 'R (ring)', N), (1, 'SLEEVE', N), (2, 'SLEEVE', N), (5, 'SW5', N), (6, 'SW6', N)]
    return symbol('PJ-3420-A-SMT', 'J', 'PJ-3420-A-SMT', 'bd34353_dac:PJ-3420-A-SMT',
                  '3.5 mm stereo jack, SMT (CUI PJ-3420-A-SMT)', 12.7, [], [], left, [])


def write_symbols():
    s = '(kicad_symbol_lib (version 20220914) (generator bd34353_dac_gen)\n'
    s += bd34353() + module() + jack() + ')\n'
    open(os.path.join(OUT, 'bd34353_dac.kicad_sym'), 'w').write(s)


# ---------------------------------------------------------------- footprints
def fp_qfn():
    src = open(f'{STOCK_FP}/Package_DFN_QFN.pretty/QFN-56-1EP_7x7mm_P0.4mm_EP4x4mm_ThermalVias.kicad_mod').read()
    name = 'ROHM_UQFN056V7070'
    src = src.replace('QFN-56-1EP_7x7mm_P0.4mm_EP4x4mm_ThermalVias', name, 2)
    src = re.sub(r'\(descr "[^"]*"\)', '(descr "ROHM UQFN056V7070, 7x7 mm, 0.4 mm pitch, exposed pad 4.7x4.7 mm '
                 '(BD34353MWV datasheet p.61). Pin 1 at the top of the left side: place at 90 deg for the '
                 'datasheet top view.")', src)
    # drop the old exposed pad, its vias and paste, then add a 4.7 mm pad
    src = re.sub(r'\n  \(pad 57 [^\n]*(\n    \(zone_connect 2\)\))?', '', src)
    src = re.sub(r'\n  \(pad "" smd roundrect[^\n]*', '', src)
    ep = '\n  (pad 57 smd rect (at 0 0) (size 4.7 4.7) (property pad_prop_heatsink) (layers F.Cu F.Mask) (zone_connect 2))'
    ep += '\n  (pad 57 smd rect (at 0 0) (size 4.7 4.7) (property pad_prop_heatsink) (layers B.Cu) (zone_connect 2))'
    for x in (-1.6, 0, 1.6):
        for y in (-1.6, 0, 1.6):
            ep += f'\n  (pad 57 thru_hole circle (at {x:g} {y:g}) (size 0.6 0.6) (drill 0.3) (property pad_prop_heatsink) (layers *.Cu))'
    for x in (-1.175, 1.175):
        for y in (-1.175, 1.175):
            ep += f'\n  (pad "" smd roundrect (at {x:g} {y:g}) (size 1.9 1.9) (layers F.Paste) (roundrect_rratio 0.13))'
    i = src.rfind('\n  (model')
    if i < 0:
        i = src.rstrip().rfind(')')
    src = src[:i] + ep + src[i:]
    return name, src


def fp_module():
    # from "TPS65131モジュール.kicad_pcb": U1 at (155.448, 121.126), outline 143.4..167.5 x 109.1..129.2
    ox, oy = 155.448, 121.126
    x1, x2, y1, y2 = 143.4 - ox, 167.5 - ox, 109.1 - oy, 129.2 - oy
    pads = [(1, -10.16, 0), (2, -10.16, 2.54), (3, -10.16, 5.08), (4, 10.16, -7.62), (5, 10.16, -5.08),
            (6, 10.16, -2.54), (7, 10.16, 0), (8, 10.16, 2.54), (9, 10.16, 5.08)]
    s = '(footprint "TPS65131_Module" (version 20221018) (generator bd34353_dac_gen)\n  (layer "F.Cu")\n'
    s += '  (descr "TPS65131 +-12 V module, 24.1 x 20.1 mm. 1 VIN, 2 EN, 3 GND / 4-5 VPOS, 6-7 GND, 8-9 VNEG")\n'
    s += '  (attr through_hole)\n'
    s += f'  (fp_text reference "REF**" (at 0 {y1 - 1.2:.3f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))\n'
    s += '  (fp_text value "TPS65131_Module" (at 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))\n'
    for lay, w, d in (('F.SilkS', 0.12, 0.11), ('F.Fab', 0.1, 0), ('F.CrtYd', 0.05, 0.25)):
        a, b, c, e = x1 - d, y1 - d, x2 + d, y2 + d
        s += f'  (fp_rect (start {a:.3f} {b:.3f}) (end {c:.3f} {e:.3f}) (stroke (width {w}) (type solid)) (fill none) (layer "{lay}"))\n'
    s += '  (fp_text user "VIN" (at -10.16 -1.6) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))\n'
    for n, x, y in pads:
        shape = 'rect' if n == 1 else 'circle'
        s += f'  (pad "{n}" thru_hole {shape} (at {x:g} {y:g}) (size 1.8 1.8) (drill 1.1) (layers "*.Cu" "*.Mask"))\n'
    s += ')\n'
    return 'TPS65131_Module', s


def fp_jack():
    # from the AK4493 XIAO DAC board (SamacSys PJ3420ASMT); the plug enters from -x
    s = '(footprint "PJ-3420-A-SMT" (version 20221018) (generator bd34353_dac_gen)\n  (layer "F.Cu")\n'
    s += '  (descr "CUI PJ-3420-A-SMT 3.5 mm jack. Plug opening at -x. 1/2 sleeve, 3 ring, 4 tip, 5/6 switches")\n'
    s += '  (attr smd)\n'
    s += '  (fp_text reference "REF**" (at 0 -6.3) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))\n'
    s += '  (fp_text value "PJ-3420-A-SMT" (at 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))\n'
    s += '  (fp_rect (start -6 -3.15) (end 6 3.15) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))\n'
    s += '  (fp_rect (start -8 -2.5) (end -6 2.5) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))\n'
    s += '  (fp_rect (start -8 -2.5) (end -6 2.5) (stroke (width 0.12) (type solid)) (fill none) (layer "F.SilkS"))\n'
    s += '  (fp_line (start -2 -3.15) (end 2 -3.15) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))\n'
    s += '  (fp_line (start 0.8 3.15) (end 3.7 3.15) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))\n'
    s += '  (fp_line (start 6 -1.75) (end 6 2) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))\n'
    s += '  (fp_rect (start -9 -5.5) (end 7.25 7.15) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))\n'
    s += '  (pad "" np_thru_hole circle (at -3.5 0) (size 1.5 1.5) (drill 1.5) (layers "*.Cu" "*.Mask"))\n'
    s += '  (pad "" np_thru_hole circle (at 3.5 0) (size 1.5 1.5) (drill 1.5) (layers "*.Cu" "*.Mask"))\n'
    for n, x, y in ((1, -3.9, 3.5), (2, -3.9, -3.5), (3, -0.5, 3.5), (4, 3.3, -3.5), (5, 5.5, -3.5), (6, 5, 3.5)):
        s += f'  (pad "{n}" smd rect (at {x:g} {y:g}) (size 1.5 2) (layers "F.Cu" "F.Paste" "F.Mask"))\n'
    s += ')\n'
    return 'PJ-3420-A-SMT', s


def write_footprints():
    d = os.path.join(OUT, 'bd34353_dac.pretty')
    os.makedirs(d, exist_ok=True)
    for name, src in (fp_qfn(), fp_module(), fp_jack()):
        open(os.path.join(d, name + '.kicad_mod'), 'w').write(src)


if __name__ == '__main__':
    write_symbols()
    write_footprints()
    print('library written')
