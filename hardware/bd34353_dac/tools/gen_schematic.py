"""Writes bd34353_dac.kicad_sch from design.py (KiCad 7 format).

Every pin gets a short wire and a net label, so the drawing is a set of
function blocks connected by name.
"""
import copy
import math
import os
import sys
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from sexp import parse, dump, find, find1, Sym  # noqa: E402
import libs  # noqa: E402
import design  # noqa: E402

OUT = os.path.dirname(HERE)
PROJECT = 'bd34353_dac'
LOCAL_LIB = os.path.join(OUT, 'bd34353_dac.kicad_sym')
NS = uuid.UUID('6b1d1b0e-4d2b-4b8a-9a3e-0d3453530000')
ROOT = str(uuid.uuid5(NS, 'root'))


def uid(*k):
    return str(uuid.uuid5(NS, '/'.join(map(str, k))))


def g(v):          # snap to the 1.27 mm grid
    return round(v / 1.27) * 1.27


def f(v):
    s = ('%.4f' % v).rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


def get_sym(lib, name):
    if lib == 'bd34353_dac':
        return libs.get_symbol(lib, name, LOCAL_LIB)
    return libs.get_symbol(lib, name)


def rot(x, y, r):
    """symbol coords (y up) -> sheet offset (y down), rotated r deg CCW on screen."""
    vx, vy = x, -y
    a = math.radians(r)
    return (vx * math.cos(a) + vy * math.sin(a), -vx * math.sin(a) + vy * math.cos(a))


def outward(ang, r):
    """pin angle (from the pin end towards the body) -> unit vector away from the body."""
    dx, dy = rot(math.cos(math.radians(ang)), math.sin(math.radians(ang)), r)
    return (-round(dx), -round(dy))


LABEL_W = 1.0  # mm per character (font 1.27)


class Sheet:
    def __init__(self):
        self.items = []
        self.lib_symbols = {}

    def add_lib(self, lib, name):
        key = f'{lib}:{name}'
        if key not in self.lib_symbols:
            s = copy.deepcopy(get_sym(lib, name))
            s[1] = key
            self.lib_symbols[key] = s
        return self.lib_symbols[key]

    def label(self, net, x, y, d, key):
        ang = {(1, 0): 0, (-1, 0): 180, (0, -1): 90, (0, 1): 270}[d]
        just = 'left' if ang in (0, 90) else 'right'
        self.items.append(f'  (label "{net}" (at {f(x)} {f(y)} {ang}) (fields_autoplaced)\n'
                          f'    (effects (font (size 1.27 1.27)) (justify {just} bottom))\n'
                          f'    (uuid {uid("lbl", key)}))')

    def wire(self, x1, y1, x2, y2, key):
        self.items.append(f'  (wire (pts (xy {f(x1)} {f(y1)}) (xy {f(x2)} {f(y2)}))\n'
                          f'    (stroke (width 0) (type default)) (uuid {uid("w", key)}))')

    def noconn(self, x, y, key):
        self.items.append(f'  (no_connect (at {f(x)} {f(y)}) (uuid {uid("nc", key)}))')

    def text(self, s, x, y, size=2.54, key=None):
        self.items.append(f'  (text "{s}" (at {f(x)} {f(y)} 0)\n'
                          f'    (effects (font (size {size} {size}) bold) (justify left bottom))\n'
                          f'    (uuid {uid("txt", key or s)}))')

    def symbol(self, p, unit, x, y, r, pins_nets):
        sym = self.add_lib(p['lib'], p['sym'])
        key = f"{p['ref']}/{unit}"
        ref, val = p['ref'], p['value']
        props = {str(i[1]): i for i in find(sym, 'property')}
        hide_val = ''
        if p['lib'] == 'power':
            hide_val = ''
        # reference / value text placement: above and below the body
        pins = [q for q in libs.pins(sym) if q['unit'] in (0, unit)]
        ys = [rot(q['x'], q['y'], r)[1] for q in pins] or [0]
        xs = [rot(q['x'], q['y'], r)[0] for q in pins] or [0]
        top, bot = min(ys), max(ys)
        fa = 0
        if r in (90, 270):
            rx, ry, vx, vy, fa = x, y - 2.2, x, y + 3.4, 90
        else:
            rx, ry, vx, vy = x + 2.0, y + top - 1.5, x + 2.0, y + bot + 2.5
            if p['sym'] in ('R', 'C', 'C_Polarized', 'FerriteBead_Small'):
                rx, ry, vx, vy = x + 2.5, y - 0.8, x + 2.5, y + 1.6
        fp = p['fp'] or ''
        lines = [f'  (symbol (lib_id "{p["lib"]}:{p["sym"]}") (at {f(x)} {f(y)} {r}) (unit {unit})',
                 f'    (in_bom {"yes" if p["lib"] != "Mechanical" else "no"}) (on_board yes) (dnp {"yes" if p["dnp"] else "no"})',
                 f'    (uuid {uid("sym", key)})',
                 f'    (property "Reference" "{ref}" (at {f(rx)} {f(ry)} {fa}) (effects (font (size 1.27 1.27))))',
                 f'    (property "Value" "{val}" (at {f(vx)} {f(vy)} {fa}) (effects (font (size 1.27 1.27))))',
                 f'    (property "Footprint" "{fp}" (at {f(x)} {f(y)} 0) (effects (font (size 1.27 1.27)) hide))',
                 f'    (property "Datasheet" "" (at {f(x)} {f(y)} 0) (effects (font (size 1.27 1.27)) hide))']
        if p.get('note'):
            lines.append(f'    (property "Note" "{p["note"]}" (at {f(x)} {f(y)} 0) (effects (font (size 1.27 1.27)) hide))')
        for q in libs.pins(sym):
            lines.append(f'    (pin "{q["num"]}" (uuid {uid("pin", key, q["num"])}))')
        lines.append(f'    (instances (project "{PROJECT}" (path "/{ROOT}" (reference "{ref}") (unit {unit}))))')
        lines.append('  )')
        self.items.append('\n'.join(lines))
        # wires + labels
        seen = set()
        for q in pins:
            if q['type'] == 'no_connect' or q['hide'] and q['num'] not in pins_nets:
                continue
            ox, oy = rot(q['x'], q['y'], r)
            px, py = x + ox, y + oy
            if (round(px, 2), round(py, 2)) in seen:      # stacked pins drawn once
                continue
            seen.add((round(px, 2), round(py, 2)))
            net = pins_nets.get(q['num'], 'UNLISTED')
            if net is None:
                self.noconn(px, py, (key, q['num']))
                continue
            d = outward(q['a'], r)
            ex, ey = px + d[0] * 2.54, py + d[1] * 2.54
            self.wire(px, py, ex, ey, (key, q['num']))
            self.label(net, ex, ey, d, (key, q['num']))
        return xs, ys

    def write(self, path, title):
        libsyms = '\n'.join('    ' + dump(s, 2) for s in self.lib_symbols.values())
        out = ['(kicad_sch (version 20230121) (generator eeschema)',
               f'  (uuid {ROOT})',
               '  (paper "A1")',
               f'  (title_block (title "{title}") (date "2026-12-19") (rev "0.1") (company "MINUET DAP PICO")',
               '    (comment 1 "BD34353MWV line-out DAC, MINUET DAP PICO size (30 x 65 mm)")',
               '    (comment 2 "Generated by tools/gen_schematic.py from tools/design.py"))',
               '  (lib_symbols', libsyms, '  )']
        out += self.items
        out.append(f'  (sheet_instances (path "/" (page "1")))')
        out.append(')')
        open(path, 'w').write('\n'.join(out) + '\n')


def extent(sym, unit, r):
    """bounding box of pins + labels for packing."""
    pins = [q for q in libs.pins(sym) if q['unit'] in (0, unit)]
    xs = [rot(q['x'], q['y'], r)[0] for q in pins] + [0]
    ys = [rot(q['x'], q['y'], r)[1] for q in pins] + [0]
    return min(xs), max(xs), min(ys), max(ys)


def main():
    sh = Sheet()
    by_group = {}
    for p in design.PARTS:
        by_group.setdefault(p['group'], []).append(p)

    # block layout: four columns on an A1 sheet, blocks stacked in each column
    columns = [
        (15, 190, ['conn', 'pwr_in', 'pwr_dig', 'mech']),
        (220, 200, ['pwr_ana', 'mute']),
        (430, 200, ['dac', 'dac_if', 'dac_ref', 'dac_dec']),
        (640, 190, ['iv_L', 'iv_R', 'diff', 'out']),
    ]
    LBL = 22  # room for labels on each side
    for bx, bw, grps in columns:
        by = 40
        for grp in grps:
            sh.text(design.GROUP_TITLES[grp], bx, by - 4, key=grp)
            cx, cy, rowh = bx, by, 0
            for p in by_group.get(grp, []):
                sym = get_sym(p['lib'], p['sym'])
                two_pin = p['sym'] in ('R', 'C', 'C_Polarized', 'FerriteBead_Small')
                r = 90 if two_pin else 0
                for u in range(1, (p['units'] or 1) + 1):
                    x0, x1, y0, y1 = extent(sym, u, r)
                    w = (x1 - x0) + 2 * LBL + 4
                    h = (y1 - y0) + (16 if not two_pin else 10)
                    if p['sym'] in ('Conn_02x20_Odd_Even', 'BD34353MWV'):
                        h += 6
                    if cx + w > bx + bw and cx > bx:
                        cx, cy, rowh = bx, cy + rowh, 0
                    sh.symbol(p, u, g(cx + LBL - x0), g(cy + 8 - y0), r, p['nets'])
                    cx += w
                    rowh = max(rowh, h)
            by = cy + rowh + 18
    # power flags
    fx = 120
    for i, net in enumerate(design.PWR_FLAGS):
        p = dict(ref=f'#FLG0{i + 1}', lib='power', sym='PWR_FLAG', value='PWR_FLAG', fp='', dnp=False, nets={'1': net})
        sh.symbol(p, 1, g(fx + i * 25), g(25), 0, {'1': net})
    sh.write(os.path.join(OUT, f'{PROJECT}.kicad_sch'), 'BD34353 DAC for MINUET DAP PICO')
    print('schematic written:', len(design.PARTS), 'parts')


if __name__ == '__main__':
    main()
