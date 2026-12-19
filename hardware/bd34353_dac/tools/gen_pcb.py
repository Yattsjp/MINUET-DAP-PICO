"""Writes bd34353_dac.kicad_pcb from design.py with KiCad's pcbnew module.

Board origin and coordinates follow the MINUET DAP PICO board file
(outline 100..130 x 60..125 mm), so the two can be laid over each other.
Fixed: outline, holes, J1 (under the DAP's J4), the TPS65131 module (under
the DAP's battery connector), the jack (bottom side, top edge) and the DAC.
The other parts are packed into rough areas by function; parts that do not
fit are left beside the board, grouped, for placing by hand. No tracks.
"""
import os
import sys
import uuid

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import design  # noqa: E402

OUT = os.path.dirname(HERE)
STOCK = '/usr/share/kicad/footprints'
NS = uuid.UUID('6b1d1b0e-4d2b-4b8a-9a3e-0d3453530000')

X0, Y0, X1, Y1, RC = 100.0, 60.0, 130.0, 125.0, 3.5
mm = pcbnew.FromMM


def V(x, y):
    return pcbnew.VECTOR2I(mm(x), mm(y))


def uid(*k):
    return str(uuid.uuid5(NS, '/'.join(map(str, k))))


def load_fp(fpid):
    lib, name = fpid.split(':')
    path = os.path.join(OUT, 'bd34353_dac.pretty') if lib == 'bd34353_dac' else f'{STOCK}/{lib}.pretty'
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        raise SystemExit(f'footprint not found: {fpid}')
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def outline(b):
    def seg(a, c):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(V(*a)); s.SetEnd(V(*c)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.05))
        b.Add(s)

    def arc(st, mid, en):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_ARC)
        s.SetArcGeometry(V(*st), V(*mid), V(*en)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.05))
        b.Add(s)
    k = RC * (1 - 0.70710678)
    seg((X0 + RC, Y0), (X1 - RC, Y0)); seg((X1, Y0 + RC), (X1, Y1 - RC))
    seg((X1 - RC, Y1), (X0 + RC, Y1)); seg((X0, Y1 - RC), (X0, Y0 + RC))
    arc((X1 - RC, Y0), (X1 - k, Y0 + k), (X1, Y0 + RC))
    arc((X1, Y1 - RC), (X1 - k, Y1 - k), (X1 - RC, Y1))
    arc((X0 + RC, Y1), (X0 + k, Y1 - k), (X0, Y1 - RC))
    arc((X0, Y0 + RC), (X0 + k, Y0 + k), (X0 + RC, Y0))


def text(b, s, x, y, layer=pcbnew.Cmts_User, size=1.0):
    t = pcbnew.PCB_TEXT(b)
    t.SetText(s); t.SetPosition(V(x, y)); t.SetLayer(layer)
    t.SetTextSize(V(size, size)); t.SetTextThickness(mm(0.12))
    b.Add(t)


# fixed placements: ref -> (x, y, orientation, bottom side)
FIXED = {
    'J1': (104.77, 68.37, 0, False),      # pin 1 under the DAP's J4 pin 1
    'H1': (103.5, 63.5, 0, False),
    'H2': (103.5, 121.5, 0, False),
    'H3': (126.5, 121.5, 0, False),        # the top-right hole is left out (module)
    'U1': (115.574, 73.05, -90, False),    # outline 107.5..127.6 x 61..85.1, VIN pins at the top
    'J2': (122.0, 66.0, -90, True),        # bottom side, plug at the top edge; clear of the module's VIN pins
    'U10': (118.0, 104.0, 90, False),      # 90 deg = datasheet top view: L outputs left, R right
}

# rough areas by function: (bottom side?, x0, y0, x1, y1)
ZONES = {
    'pwr_in': [(False, 107.0, 85.6, 129.5, 91.0), (True, 117.0, 61.0, 129.5, 72.0)],
    'pwr_ana': [(True, 101.0, 64.5, 117.0, 97.0), (True, 117.0, 76.0, 129.5, 97.0), (False, 107.0, 85.6, 129.5, 96.0)],
    'pwr_dig': [(True, 101.0, 64.5, 117.0, 97.0), (True, 117.0, 76.0, 129.5, 97.0)],
    'out': [(True, 114.0, 61.0, 129.5, 80.0), (True, 101.0, 61.0, 129.5, 97.0)],
    'iv_L': [(False, 106.6, 91.0, 114.4, 116.0), (True, 106.6, 97.0, 118.0, 112.0)],
    'iv_R': [(False, 121.6, 91.0, 129.5, 116.0), (True, 118.0, 97.0, 129.5, 112.0)],
    'dac_ref': [(False, 106.6, 96.0, 129.5, 112.0), (True, 106.6, 96.0, 129.5, 112.0)],
    'dac_dec': [(False, 106.6, 96.0, 129.5, 112.0), (True, 106.6, 96.0, 129.5, 112.0)],
    'dac_if': [(False, 106.6, 108.0, 124.0, 124.5)],
    'diff': [(True, 101.0, 97.0, 129.5, 124.5)],
    'mute': [(False, 106.6, 110.0, 129.5, 124.5), (True, 101.0, 97.0, 129.5, 124.5), (True, 101.0, 61.0, 129.5, 97.0),
             (False, 106.6, 85.6, 129.5, 124.5)],
    'mech': [], 'conn': [], 'dac': [],
}
STAGE_X = 140.0
STAGE_ORDER = ['pwr_in', 'pwr_ana', 'pwr_dig', 'dac', 'dac_dec', 'dac_ref', 'dac_if', 'iv_L', 'iv_R', 'diff', 'out', 'mute']


class Packer:
    def __init__(self):
        self.occ = {False: [], True: []}

    def block(self, bottom, box):
        self.occ[bottom].append(box)

    def free(self, bottom, box):
        x0, y0, x1, y1 = box
        if x0 < X0 + 0.4 or y0 < Y0 + 0.4 or x1 > X1 - 0.4 or y1 > Y1 - 0.4:
            return False
        for a in self.occ[bottom]:
            if not (x1 <= a[0] or x0 >= a[2] or y1 <= a[1] or y0 >= a[3]):
                return False
        return True


def bbox(fp, margin=0.25):
    r = fp.GetBoundingBox(False, False)
    return (pcbnew.ToMM(r.GetX()) - margin, pcbnew.ToMM(r.GetY()) - margin,
            pcbnew.ToMM(r.GetRight()) + margin, pcbnew.ToMM(r.GetBottom()) + margin)


def place(fp, x, y, ang, bottom):
    fp.SetPosition(V(x, y))
    if bottom and not fp.IsFlipped():
        fp.Flip(V(x, y), False)
    fp.SetOrientationDegrees(ang)


def main():
    b = pcbnew.BOARD()
    b.SetCopperLayerCount(4)
    ds = b.GetDesignSettings()
    ds.m_CopperEdgeClearance = mm(0.5)
    nets = {}
    for p in design.PARTS:
        for n in p['nets'].values():
            if n and n not in nets:
                nets[n] = pcbnew.NETINFO_ITEM(b, n)
                b.Add(nets[n])
    outline(b)

    pk = Packer()
    fps = {}
    for p in design.PARTS:
        fp = load_fp(p['fp'])
        fp.SetReference(p['ref'])
        fp.SetValue(p['value'])
        fp.SetPath(pcbnew.KIID_PATH('/' + uid('sym', f"{p['ref']}/1")))
        fp.SetProperty('Sheetfile', 'bd34353_dac.kicad_sch')
        fp.SetProperty('Sheetname', '')
        for pad in fp.Pads():
            n = p['nets'].get(pad.GetNumber())
            if n:
                pad.SetNet(nets[n])
        b.Add(fp)
        fps[p['ref']] = (fp, p)

    # fixed parts first; they block both sides where they have through-holes
    for ref, (x, y, a, bot) in FIXED.items():
        fp, p = fps[ref]
        place(fp, x, y, a, bot)
        fp.SetLocked(True)
        bx = bbox(fp, 0.3)
        pk.block(bot, bx)
        if ref in ('J1', 'H1', 'H2', 'H3'):
            pk.block(not bot, bx)
        if ref.startswith('H'):
            hx = (x - 2.8, y - 2.8, x + 2.8, y + 2.8)      # screw head / standoff
            pk.block(False, hx); pk.block(True, hx)
        if ref == 'U10':                                    # exposed pad + thermal vias on the bottom
            pk.block(True, (x - 3.0, y - 3.0, x + 3.0, y + 3.0))
        if ref == 'U1':                                     # its pins on the bottom
            for pad in fp.Pads():
                c = pad.GetPosition()
                cx, cy = pcbnew.ToMM(c.x), pcbnew.ToMM(c.y)
                pk.block(True, (cx - 1.3, cy - 1.3, cx + 1.3, cy + 1.3))

    staged = {}
    for p in design.PARTS:
        ref = p['ref']
        if ref in FIXED:
            continue
        fp, _ = fps[ref]
        done = False
        for bot, zx0, zy0, zx1, zy1 in ZONES[p['group']]:
            for ang in (0, 90):
                place(fp, 0, 0, ang, bot)
                if not bot and fp.IsFlipped():
                    fp.Flip(V(0, 0), False)
                    fp.SetOrientationDegrees(ang)
                bx = bbox(fp)
                w, h = bx[2] - bx[0], bx[3] - bx[1]
                ox, oy = -bx[0], -bx[1]
                y = zy0
                while y + h <= zy1 and not done:
                    x = zx0
                    while x + w <= zx1:
                        cand = (x, y, x + w, y + h)
                        if pk.free(bot, cand):
                            place(fp, x + ox, y + oy, ang, bot)
                            pk.block(bot, cand)
                            done = True
                            break
                        x += 0.25
                    y += 0.25
                if done:
                    break
            if done:
                break
        if not done:
            if fp.IsFlipped():
                fp.Flip(V(0, 0), False)
            fp.SetOrientationDegrees(0)
            staged.setdefault(p['group'], []).append(fp)

    # staging area beside the board
    y = Y0
    for grp in STAGE_ORDER:
        if grp not in staged:
            continue
        text(b, f'{design.GROUP_TITLES[grp]} (to place)', STAGE_X, y, pcbnew.Cmts_User, 1.2)
        y += 2.5
        x, rowh = STAGE_X, 0
        for fp in staged[grp]:
            place(fp, 0, 0, 0, False)
            bx = bbox(fp, 0.5)
            w, h = bx[2] - bx[0], bx[3] - bx[1]
            if x + w > STAGE_X + 60:
                x, y, rowh = STAGE_X, y + rowh, 0
            place(fp, x - bx[0], y - bx[1], 0, False)
            x += w
            rowh = max(rowh, h)
        y += rowh + 4

    # notes on the board (User.Comments)
    notes = [
        'BD34353 DAC for MINUET DAP PICO: 30 x 65 mm, origin as the MINUET board file',
        'J1: socket under the DAP J4 (DAP bottom side). U1: TPS65131 module under the DAP battery XH connector',
        'J2: bottom side, plug at the top edge. Top-right hole left out for the module',
        'U6 (LT3094): exposed pad = IN (-12V), not GND',
    ]
    for i, s in enumerate(notes):
        text(b, s, X0, Y1 + 5 + i * 2.2, pcbnew.Cmts_User, 1.0)

    path = os.path.join(OUT, 'bd34353_dac.kicad_pcb')
    b.Save(path)
    n_staged = sum(len(v) for v in staged.values())
    print(f'board written: {len(design.PARTS)} footprints, {n_staged} beside the board for hand placing')
    for grp, v in staged.items():
        print('  staged', grp, ' '.join(f.GetReference() for f in v))


if __name__ == '__main__':
    main()
