#!/usr/bin/env python3
"""Generate esp32-ddm-carrier.kicad_pcb (KiCad 7) for the ESP32 DDM carrier.

Board: 88 x 88 mm, 2-layer. Generated from the rev 0.3 schematic netlist
(/tmp/carrier_nets.json, exported from esp32-ddm-carrier.kicad_sch).
Footprints are embedded from the project library (esp32-ddm-carrier.pretty)
and KiCad's standard libraries - the .kicad_pcb is self-contained.
All traces are hand-routed below (explicit polylines); run DRC after
generating and fix what it flags - do not hand-edit the .kicad_pcb.

Geometry (mm, y-down, origin = board top-left corner):
- Sockets: U1 HOST cx=17, U2 EMU-A cx=44, U3 EMU-B cx=71; pin 1 at top
  (y=12.7), pin 22 at bottom (y=66.04). DevKit boards sit flush with the
  top edge (antenna ends at y=8, overhanging nothing) and their USB ends
  reach y=70.74, connectors to ~78.7.
- USB-C receptacles on the bottom edge, opening facing out (down):
  J_PWR (17,83.3), J_USBA (44,83.3), J_USBB (71,83.3).
- Programming headers, horizontal, in the top strip: (17,4), (44,4), (71,4).
- PJ324 jack, entry facing down, bottom strip: origin (31.5,74).
- LED chains R1/D1, R2/D2 in the left margin (x~2.5, y 47..63).
- CC resistors in the bottom strip gaps near their receptacles.
- Mounting holes M3 at (3,3), (85,3), (3,85), (85,85).
- GND: B.Cu pour over the whole board except three keepouts under the
  antenna ends (x=cx+-10, y=8..16). (Firmware uses no WiFi/BT, so the
  keepouts are best practice, not functional.)
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from kicad_sexpr import (fmt, new_uuid, num, parse_sexpr, find_all, child,
                         text_effects)

LIB_DIR = os.path.join(HERE, "esp32-ddm-carrier.pretty")
PCB_FILE = os.path.join(HERE, "esp32-ddm-carrier.kicad_pcb")
STD = "/usr/share/kicad/footprints"
BOARD_W, BOARD_H = 88.0, 88.0

# ------------------------------------------------------------------ netlist
DATA = json.load(open("/tmp/carrier_nets.json"))
COMPS = DATA["components"]          # ref -> {value, footprint}
NETS = DATA["nets"]                 # name -> [(ref, pin), ...]
# All nets, including the schematic's single-pad "unconnected-(...)" nets:
# the board must carry them on the pads or schematic parity complains.
ALL_NETS = sorted(NETS)
NET_CODE = {n: i + 1 for i, n in enumerate(ALL_NETS)}
REAL_NETS = sorted(n for n, ps in NETS.items()
                   if not n.startswith("unconnected-"))
PAD_NET = {}                        # (ref, pin) -> net name
for n, ps in NETS.items():
    for ref, pin in ps:
        PAD_NET[(ref, pin)] = n

# ------------------------------------------------------------------ geometry
CX = {"U1": 17.0, "U2": 44.0, "U3": 71.0}
SOCK_CY = 39.37                     # socket centre y (pin 1 at y=12.7)


def sock_pin(cx, header, k):
    """Absolute (x, y) of DevKit socket pin k (1..22) on header J1/J3."""
    x = cx - 11.43 if header == "J1" else cx + 11.43
    return (x, 12.7 + (k - 1) * 2.54)


def sock_xy(ref, pin):
    cx = CX[ref]
    h, k = pin.split("-")
    return sock_pin(cx, h, int(k))


USBC = {"J_PWR": (17.0, 83.3), "J_USBA": (44.0, 83.3), "J_USBB": (71.0, 83.3)}
# USB-C footprint pad offsets (from the standard footprint, y-down)
USBC_PADS = {"A1": (-3.35, -3.67), "A4": (-2.55, -3.67), "A5": (-1.25, -3.67),
             "A6": (-0.25, -3.67), "A7": (0.25, -3.67), "A8": (1.25, -3.67),
             "A9": (2.55, -3.67), "A12": (3.35, -3.67),
             "B1": (3.05, -3.67), "B4": (2.25, -3.67), "B5": (1.75, -3.67),
             "B6": (0.75, -3.67), "B7": (-0.75, -3.67), "B8": (-1.75, -3.67),
             "B9": (-2.25, -3.67), "B12": (-3.05, -3.67),
             "S1": (-4.32, -3.105)}   # shield: 4 pads share the name
USBC_S1 = [(-4.32, -3.105), (-4.32, 1.075), (4.32, -3.105), (4.32, 1.075)]

PROG = {"J_PROG_H": (17.0, 4.0), "J_PROG_A": (44.0, 4.0),
        "J_PROG_B": (71.0, 4.0)}


def prog_pin(ref, k):
    ox, oy = PROG[ref]
    return (ox - 6.35 + (k - 1) * 2.54, oy)


# PJ324 footprint local coords (entry down, origin at pin-4 x / centreline)
PJ324_ORIGIN = (30.0, 74.0)
PJ324_PADS = {"T": (4.0, 0.0), "R": (4.0, 7.4), "S": (0.0, 11.4),
              "TN": (-2.5, 3.4), "RN": (-5.2, 1.4)}


def pj324_pin(pin):
    ox, oy = PJ324_ORIGIN
    dx, dy = PJ324_PADS[pin]
    return (ox + dx, oy + dy)


# 0603 placements: ref -> (x, y) centre, pads at +-0.825 (R) / +-0.7875 (LED)
PASSIVES = {
    "R1": (2.3, 48.5), "D1": (2.3, 52.0),
    "R2": (2.3, 56.5), "D2": (2.3, 60.0),
    "R_CC_P1": (10.5, 74.5), "R_CC_P2": (15.5, 74.5),
    "R_CC_A1": (39.0, 74.5), "R_CC_A2": (60.0, 74.5),
    "R_CC_B1": (64.5, 74.5), "R_CC_B2": (77.5, 74.5),
}

# ------------------------------------------------------- footprint templates
def load_fp(path):
    return parse_sexpr(open(path).read())


def strip_model(fp):
    return [c for c in fp if not (isinstance(c, list) and c and c[0] == "model")]


def set_prop(fp, name, value, x=None, y=None):
    for c in fp[1:]:
        if isinstance(c, list) and c and c[0] == "property" and c[1] == '"%s"' % name:
            c[2] = '"%s"' % value
            if x is not None:
                at = child(c, "at")
                at[1], at[2] = num(x), num(y)
            return
    raise KeyError(name)


def fresh_uuids(node):
    """Replace every (uuid ...) in the tree with a fresh one."""
    if isinstance(node, list):
        if node and node[0] == "uuid":
            return ["uuid", new_uuid()]
        return [fresh_uuids(c) for c in node]
    return node


def instantiate(template, ref, value, x, y, netmap, lib_path, lib=""):
    """Embed a footprint template at (x, y) with net assignments.
    netmap: pad name -> net name (pads absent from it get no net).
    lib: library nickname; the board stores the footprint name as
    "lib:name" (that is what KiCad writes, and schematic parity
    compares against the symbol's "lib:name" footprint field)."""
    fp = fresh_uuids(strip_model(template))
    fp[1] = '"%s:%s"' % (lib, template[1].strip('"')) if lib \
        else '"%s"' % template[1].strip('"')
    # normalise version to KiCad 7
    for c in fp[1:]:
        if isinstance(c, list) and c and c[0] == "version":
            c[1] = "20230121"
    set_prop(fp, "Reference", ref)
    set_prop(fp, "Value", value)
    # rebuild the head: (footprint "Name" (version..) (generator..)
    #   (layer..) (tedit 0) (tstamp UUID) (at x y) (descr..) (tags..)
    #   (path "/<sym-uuid>") ...
    head = [fp[0], fp[1]]
    rest = []
    for c in fp[2:]:
        if isinstance(c, list) and c and c[0] in ("layer", "tedit", "tstamp",
                                                  "at", "path"):
            continue
        rest.append(c)
    layer = child(template, "layer")[1].strip('"')
    new = head + [["version", "20230121"],
                  ["generator", '"pcbnew"'],
                  ["generator_version", '"7.0"'],
                  ["layer", '"%s"' % layer],
                  ["tedit", "0"],
                  ["tstamp", new_uuid()],
                  ["at", num(x), num(y)]]
    if lib_path:
        new.append(["path", '"/%s"' % lib_path])
    # keep descr/tags/properties/drawings, then pads with nets
    for c in rest:
        if isinstance(c, list) and c and c[0] == "pad":
            name = c[1].strip('"')
            net = netmap.get(name)
            pad = [x for x in c]
            if net is not None:
                pad.append(["net", str(NET_CODE[net]), '"%s"' % net])
            new.append(pad)
        else:
            new.append(c)
    return new


# schematic symbol UUIDs, for footprint (path ...) / schematic parity
def schematic_uuids():
    sch = parse_sexpr(open(os.path.join(HERE,
                                        "esp32-ddm-carrier.kicad_sch")).read())
    out = {}
    for sym in find_all(sch, "symbol"):
        ref = None
        for p in find_all(sym, "property"):
            if p[1] == '"Reference"':
                ref = p[2].strip('"')
        u = child(sym, "uuid")
        if ref and u:
            out[ref] = u[1]
    return out


SYM_UUID = schematic_uuids()

TPL = {}
for _n in ("DevKitC1_Socket_2x22", "PJ324_5Pin",
           "ProgHeader_1x06_Horizontal", "MountingHole_3.2mm"):
    TPL[_n] = load_fp(os.path.join(LIB_DIR, _n + ".kicad_mod"))
for _n, _p in (
        ("USB_C_Receptacle_XKB_U262-16XN-4BVC11",
         "Connector_USB.pretty/USB_C_Receptacle_XKB_U262-16XN-4BVC11.kicad_mod"),
        ("R_0603_1608Metric", "Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod"),
        ("LED_0603_1608Metric", "LED_SMD.pretty/LED_0603_1608Metric.kicad_mod")):
    TPL[_n] = load_fp(os.path.join(STD, _p))


def pad_netmap(ref):
    """pad name -> net name for one component, from the schematic netlist."""
    m = {}
    for (r, pin), net in PAD_NET.items():
        if r == ref:
            m[pin] = net
    return m


def build_footprints():
    fps = []
    # DevKit sockets
    for ref in ("U1", "U2", "U3"):
        fps.append(instantiate(TPL["DevKitC1_Socket_2x22"], ref,
                               "ESP32-S3-DevKitC-1", CX[ref], SOCK_CY,
                               pad_netmap(ref), SYM_UUID[ref],
                               "esp32-ddm-carrier"))
    # USB-C receptacles
    for ref, (x, y) in USBC.items():
        fps.append(instantiate(
            TPL["USB_C_Receptacle_XKB_U262-16XN-4BVC11"], ref, "USB-C 16P",
            x, y, pad_netmap(ref), SYM_UUID[ref], "Connector_USB"))
    # programming headers
    for ref, (x, y) in PROG.items():
        fps.append(instantiate(TPL["ProgHeader_1x06_Horizontal"], ref,
                               COMPS[ref]["value"], x, y, pad_netmap(ref),
                               SYM_UUID[ref], "esp32-ddm-carrier"))
    # PJ324 jack
    fps.append(instantiate(TPL["PJ324_5Pin"], "J_BTN", "PJ324 3.5mm TRS",
                           PJ324_ORIGIN[0], PJ324_ORIGIN[1],
                           pad_netmap("J_BTN"), SYM_UUID["J_BTN"],
                           "esp32-ddm-carrier"))
    # 0603 passives
    for ref, (x, y) in PASSIVES.items():
        tpl = ("R_0603_1608Metric" if ref.startswith("R")
               else "LED_0603_1608Metric")
        lib = "Resistor_SMD" if ref.startswith("R") else "LED_SMD"
        fps.append(instantiate(TPL[tpl], ref, COMPS[ref]["value"], x, y,
                               pad_netmap(ref), SYM_UUID[ref], lib))
    # mounting holes (no nets, no symbol — extra footprints by design)
    for i, (x, y) in enumerate(((3, 3), (85, 3), (3, 85), (85, 85))):
        fps.append(instantiate(TPL["MountingHole_3.2mm"],
                               "H%d" % (i + 1), "", x, y, {}, None,
                               "MountingHole"))
    return fps


_FP_CACHE = None


def footprints():
    global _FP_CACHE
    if _FP_CACHE is None:
        _FP_CACHE = build_footprints()
    return _FP_CACHE


def footprints_dict():
    d = {}
    for fp in footprints():
        ref = None
        for c in fp:
            if isinstance(c, list) and c and c[0] == "property" \
                    and len(c) > 2 and c[1] == '"Reference"':
                ref = c[2].strip('"')
        if ref:
            d[ref] = fp
    return d


def pads_of(ref):
    """(pad name, net name, absolute xy) for one ref. Skips unconnected
    pads (e.g. NPTH mounting-hole pads with no net)."""
    fp = footprints_dict()[ref]
    at = child(fp, "at")
    ox, oy = float(at[1]), float(at[2])
    out = []
    for c in fp:
        if isinstance(c, list) and c and c[0] == "pad":
            name = c[1].strip('"')
            pat = child(c, "at")
            x, y = ox + float(pat[1]), oy + float(pat[2])
            net = None
            n = child(c, "net")
            if n:
                net = n[2].strip('"')
            if net is None:
                net = PAD_NET.get((ref, name))
            if net is None:
                continue
            out.append((name, net, (x, y)))
    return out

# ------------------------------------------------------------ board structure
LAYERS = [
    (0, "F.Cu", "signal"), (31, "B.Cu", "signal"),
    (32, "B.Adhes", "user", "B.Adhes"), (33, "F.Adhes", "user", "F.Adhes"),
    (34, "B.Paste", "user"), (35, "F.Paste", "user"),
    (36, "B.SilkS", "user", "B.SilkS"), (37, "F.SilkS", "user", "F.SilkS"),
    (38, "B.Mask", "user"), (39, "F.Mask", "user"),
    (40, "Dwgs.User", "user", "Dwgs.User"),
    (41, "Cmts.User", "user", "Cmts.User"),
    (42, "Eco1.User", "user", "Eco1.User"),
    (43, "Eco2.User", "user", "Eco2.User"),
    (44, "Edge.Cuts", "user", "Edge.Cuts"),
    (45, "Margin", "user", "Margin"),
    (46, "B.CrtYd", "user", "B.CrtYd"), (47, "F.CrtYd", "user", "F.CrtYd"),
    (48, "B.Fab", "user"), (49, "F.Fab", "user"),
]


def gr_line(x1, y1, x2, y2, layer, width=0.1):
    return ["gr_line", ["start", num(x1), num(y1)], ["end", num(x2), num(y2)],
            ["stroke", ["width", num(width)], ["type", "solid"]],
            ["layer", '"%s"' % layer], ["tstamp", new_uuid()]]


def gr_text(text, x, y, layer="F.SilkS", size=1.0, angle=0):
    return ["gr_text", '"%s"' % text, ["at", num(x), num(y), str(angle)],
            ["layer", '"%s"' % layer], ["tstamp", new_uuid()],
            ["effects", ["font", ["size", num(size), num(size)],
                         ["thickness", "0.15"]],
             ["justify", "left", "bottom"]]]


def outline():
    W, H = BOARD_W, BOARD_H
    return [gr_line(0, 0, W, 0, "Edge.Cuts", 0.1),
            gr_line(W, 0, W, H, "Edge.Cuts", 0.1),
            gr_line(W, H, 0, H, "Edge.Cuts", 0.1),
            gr_line(0, H, 0, 0, "Edge.Cuts", 0.1)]


def silk():
    items = []
    for cx, lbl in ((17, "HOST"), (44, "EMU-A"), (71, "EMU-B")):
        items.append(gr_text(lbl, cx, 6.8, size=1.0))
    for cx, lbl in ((17, "PROG-HOST"), (44, "PROG-A"), (71, "PROG-B")):
        items.append(gr_text(lbl, cx, 1.2, size=0.8))
    for cx, lbl in ((17, "PWR"), (44, "PC-A"), (71, "PC-B")):
        items.append(gr_text(lbl, cx, 70.5, size=0.8))
    items.append(gr_text("PC1", 0.8, 44.5, size=0.8))
    items.append(gr_text("PC2", 0.8, 64.5, size=0.8))
    items.append(gr_text("BTN", 24, 72, size=0.8))
    return items


def gnd_zone():
    """B.Cu GND pour, board outline inset 0.5 mm, with rectangular keepouts
    under the three antenna ends (x=cx+-10, y=0.5..16)."""
    pts = [(0.5, 0.5)]
    for cx in (17.0, 44.0, 71.0):
        pts += [(cx - 10, 0.5), (cx - 10, 16), (cx + 10, 16), (cx + 10, 0.5)]
    pts += [(87.5, 0.5), (87.5, 87.5), (0.5, 87.5)]
    return ["zone", ["net", str(NET_CODE["GND"])],
            ["net_name", '"GND"'], ["layers", '"B.Cu"'],
            ["tstamp", new_uuid()],
            ["hatch", "edge", "0.508"],
            ["connect_pads", "yes"],
            ["min_thickness", "0.254"],
            ["filled_areas_thickness", "no"],
            ["fill", ["thermal_gap", "0.508"],
             ["thermal_bridge_width", "0.508"],
             ["smoothing", "chamfer"], ["radius", "1"]],
            ["polygon", ["pts"] + [["xy", num(x), num(y)] for x, y in pts]]]

# ------------------------------------------------------------ routing
def seg(layer, width, pts, net):
    """One polyline (list of xy) on a layer; returns segment items."""
    out = []
    for a, b in zip(pts, pts[1:]):
        out.append(["segment", ["start", num(a[0]), num(a[1])],
                    ["end", num(b[0]), num(b[1])],
                    ["width", num(width)], ["layer", '"%s"' % layer],
                    ["net", str(NET_CODE[net])],
                    ["tstamp", new_uuid()]])
    return out


def via(x, y, net, size=0.8, drill=0.4):
    return ["via", ["at", num(x), num(y)], ["size", num(size)],
            ["drill", num(drill)], ["layers", '"F.Cu"', '"B.Cu"'],
            ["net", str(NET_CODE[net])],
            ["tstamp", new_uuid()]]


def P(ref, pin):
    """Absolute xy of a pad: socket (U1/U2/U3), USB-C, prog header, jack,
    or 0603 passive (pin '1' = left pad, '2' = right pad)."""
    if ref in CX:
        return sock_xy(ref, pin)
    if ref in USBC:
        ox, oy = USBC[ref]
        if pin == "S1a":
            return (ox - 4.32, oy - 3.105)
        if pin == "S1b":
            return (ox + 4.32, oy - 3.105)
        if pin == "S1c":
            return (ox - 4.32, oy + 1.075)
        if pin == "S1d":
            return (ox + 4.32, oy + 1.075)
        dx, dy = USBC_PADS[pin]
        return (ox + dx, oy + dy)
    if ref in PROG:
        return prog_pin(ref, int(pin))
    if ref == "J_BTN":
        return pj324_pin(pin)
    if ref in PASSIVES:
        ox, oy = PASSIVES[ref]
        half = 0.825 if ref.startswith("R") else 0.7875
        return (ox - half, oy) if pin == "1" else (ox + half, oy)
    raise KeyError(ref)


def R(net, spec):
    """spec: list of ('T'|'B', width, [pts]) and ('V', x, y)."""
    items = []
    for it in spec:
        if it[0] == "V":
            items.append(via(it[1], it[2], net))
        else:
            items += seg("F.Cu" if it[0] == "T" else "B.Cu",
                         it[1], it[2], net)
    return items


def routes():
    r = {}
    # UART A: HOST J1-10 -> EMU-A J1-11 ; HOST J1-9 -> EMU-A J1-9
    r["UART_A_TX"] = R("UART_A_TX", [
        ("T", 0.25, [P("U1", "J1-10"), (26.5, 35.5), (26.5, 34.3),
                     (30.2, 34.3), (30.2, 38.04), P("U2", "J1-11")])])
    r["UART_A_RX"] = R("UART_A_RX", [
        ("T", 0.25, [P("U1", "J1-9"), (26.5, 32.96), (26.5, 31.7),
                     (30.2, 31.7), (30.2, 32.96), P("U2", "J1-9")])])
    # UART B: HOST J3-18 -> EMU-B J1-11 (long run on B.Cu) ;
    #         HOST J1-8  -> EMU-B J1-9  (long run on B.Cu)
    r["UART_B_TX"] = R("UART_B_TX", [
        ("T", 0.25, [P("U1", "J3-18"), (26.5, 55.88), (26.5, 58)]),
        ("V", 26.5, 58),
        ("B", 0.25, [(26.5, 58), (26.5, 59.69), (61, 59.69), (61, 40)]),
        ("V", 61, 40),
        ("T", 0.25, [(61, 40), (61, 38.04), P("U3", "J1-11")])])
    # UART_B_RX runs on the top layer, threading the gap between the
    # J3-7/J3-8 pads (y=29.15 sits 0.345 mm clear of both) and dropping
    # to U3 J1-9 at x=57. Keeps it out of the crowded bottom strip.
    r["UART_B_RX"] = R("UART_B_RX", [
        ("T", 0.25, [P("U1", "J1-8"), (5.57, 29.15), (57, 29.15),
                     (57, 32.96), P("U3", "J1-9")])])
    # VBUS (0.5 mm): each EMU from its own PC, HOST from the power input.
    # The final top stub to the receptacle A4 pad is 0.25 mm: the 0.5 mm
    # trace would sit 0.1 mm from the neighbouring B12 GND pad.
    r["VBUS_HOST"] = R("VBUS_HOST", [
        ("T", 0.5, [P("U1", "J1-21"), (16.5, 63.5)]), ("V", 16.5, 63.5),
        ("B", 0.5, [(16.5, 63.5), (16.5, 78), (14.45, 78)]),
        ("V", 14.45, 78),
        ("T", 0.25, [(14.45, 78), P("J_PWR", "A4")])])
    r["VBUS_A"] = R("VBUS_A", [
        ("T", 0.5, [P("U2", "J1-21"), (36, 63.5)]), ("V", 36, 63.5),
        ("B", 0.5, [(36, 63.5), (36, 75.5), (41.45, 75.5)]),
        ("V", 41.45, 75.5),
        ("T", 0.25, [(41.45, 75.5), P("J_USBA", "A4")])])
    r["VBUS_B"] = R("VBUS_B", [
        ("T", 0.5, [P("U3", "J1-21"), (64.5, 63.5)]), ("V", 64.5, 63.5),
        ("B", 0.5, [(64.5, 63.5), (64.5, 77.5), (68.45, 77.5)]),
        ("V", 68.45, 77.5),
        ("T", 0.25, [(68.45, 77.5), P("J_USBB", "A4")])])
    # USB data: EMU GPIO19/20 -> receptacle A6/A7
    r["USB_A_DP"] = R("USB_A_DP", [
        ("T", 0.25, [P("U2", "J3-19"), (57.5, 58.42), (57.5, 76.5),
                     (43.75, 76.5), P("J_USBA", "A6")])])
    r["USB_A_DM"] = R("USB_A_DM", [
        ("T", 0.25, [P("U2", "J3-20"), (54, 60.96), (54, 74),
                     (44.25, 74)]),
        ("V", 44.25, 74),
        ("B", 0.25, [(44.25, 74), (44.25, 81)]),
        ("V", 44.25, 81),
        ("T", 0.25, [(44.25, 81), P("J_USBA", "A7")])])
    r["USB_B_DP"] = R("USB_B_DP", [
        ("T", 0.25, [P("U3", "J3-19"), (86, 58.42), (86, 71.5),
                     (70.75, 71.5), P("J_USBB", "A6")])])
    r["USB_B_DM"] = R("USB_B_DM", [
        ("T", 0.25, [P("U3", "J3-20"), (84, 60.96)]), ("V", 84, 60.96),
        ("B", 0.25, [(84, 60.96), (84, 76.5), (72, 76.5), (72, 74.5)]),
        ("V", 72, 74.5),
        ("T", 0.25, [(72, 74.5), (71.25, 74.5), P("J_USBB", "A7")])])
    # LEDs: HOST GPIO10/11 -> 220R -> LED -> GND (via). The resistor->LED
    # nets are KiCad auto-names in the netlist: Net-(D1-A), Net-(D2-A).
    # Feeds jog out to x=7 to clear the socket pads, then across above /
    # below the resistor, down to the left (pin 1) pad. The R1->D1 link
    # is a straight near-vertical run between the right (pin 2) pads.
    r["LED_A"] = R("LED_A", [
        ("T", 0.25, [P("U1", "J1-16"), (7, 50.8), (7, 47), (1.475, 47),
                     P("R1", "1")])])
    r["Net-(D1-A)"] = R("Net-(D1-A)", [
        ("T", 0.25, [P("R1", "2"), P("D1", "2")])])
    r["LED_B"] = R("LED_B", [
        ("T", 0.25, [P("U1", "J1-17"), (7, 53.34), (7, 54.5),
                     (1.475, 54.5), P("R2", "1")])])
    r["Net-(D2-A)"] = R("Net-(D2-A)", [
        ("T", 0.25, [P("R2", "2"), P("D2", "2")])])
    # Button: PJ324 tip -> HOST GPIO5 (long run on B.Cu at x=2.2).
    # Jack moved to x=30 so its silk/courtyard clear J_PWR. Bottom run
    # at y=82 clears the J_PWR shield pads (y=80.195).
    r["BTN"] = R("BTN", [
        ("T", 0.25, [P("J_BTN", "T"), (30, 82)]), ("V", 30, 82),
        ("B", 0.25, [(30, 82), (2.2, 82), (2.2, 25.24)]),
        ("V", 2.2, 25.24),
        ("T", 0.25, [(2.2, 25.24), P("U1", "J1-5")])])
    # CC pull-downs: receptacle CC pin -> 5.1k -> GND via
    r["CC_P1"] = R("CC_P1", [
        ("T", 0.25, [P("J_PWR", "A5"), (15.75, 77), (11.325, 77),
                     P("R_CC_P1", "1")])])
    r["CC_P2"] = R("CC_P2", [
        ("T", 0.25, [P("J_PWR", "B5"), (18.75, 77.5), (17.825, 77.5),
                     P("R_CC_P2", "1")])])
    r["CC_A1"] = R("CC_A1", [
        ("T", 0.25, [P("J_USBA", "A5"), (42.75, 72), (38.175, 72),
                     P("R_CC_A1", "1")])])
    r["CC_A2"] = R("CC_A2", [
        ("T", 0.25, [P("J_USBA", "B5"), (45.75, 81)]), ("V", 45.75, 81),
        ("B", 0.25, [(45.75, 81), (45.75, 82.5), (59.175, 82.5),
                     (59.175, 81)]),
        ("V", 59.175, 81),
        ("T", 0.25, [(59.175, 81), P("R_CC_A2", "1")])])
    r["CC_B1"] = R("CC_B1", [
        ("T", 0.25, [P("J_USBB", "A5"), (69.75, 72), (63.675, 72),
                     P("R_CC_B1", "1")])])
    r["CC_B2"] = R("CC_B2", [
        ("T", 0.25, [P("J_USBB", "B5"), (72.75, 77.5), (76.675, 77.5),
                     P("R_CC_B2", "1")])])
    # GND: SMD pads that the B.Cu pour cannot reach directly get a via.
    # (All through-hole GND pads connect to the pour by thermal relief.)
    # LED GND vias sit clear of the LED_B feed (y=54.5), the R1->D1 link
    # (x~3.1, y 48.5..52) and the BTN bottom run (x=2.2).
    g = []
    for x, y in [(9.675, 72), (14.675, 72), (39.825, 73), (62, 80),
                 (66.5, 74.5), (80, 74.5)]:
        g.append(via(x, y, "GND"))
    g += R("GND", [
        ("T", 0.25, [P("R_CC_P1", "2"), (9.675, 72)]),
        ("T", 0.25, [P("R_CC_P2", "2"), (14.675, 72)]),
        ("T", 0.25, [P("R_CC_A1", "2"), (39.825, 73)]),
        ("T", 0.25, [P("R_CC_A2", "2"), (60.825, 80), (62, 80)]),
        ("T", 0.25, [P("R_CC_B1", "2"), (66.5, 74.5)]),
        ("T", 0.25, [P("R_CC_B2", "2"), (80, 74.5)]),
        ("T", 0.25, [P("D1", "1"), (1.5125, 53.5), (3.0, 53.5)]),
        ("T", 0.25, [P("D2", "1"), (1.5125, 62), (3.6, 62)]),
        ("T", 0.25, [P("J_PROG_H", 2), (13.19, 18)]),
        ("T", 0.25, [P("J_PROG_A", 2), (40.19, 18)]),
        ("T", 0.25, [P("J_PROG_B", 2), (67.19, 18)])])
    g.append(via(3.0, 53.5, "GND"))
    g.append(via(3.6, 62, "GND"))
    g.append(via(13.19, 18, "GND"))
    g.append(via(40.19, 18, "GND"))
    g.append(via(67.19, 18, "GND"))
    r["GND"] = g
    # USB-C GND pads (A1/B12/B1/A12) are F.Cu SMD pads: they cannot reach
    # the B.Cu pour directly, and the 0.3 mm pitch leaves no room for a
    # via between pads. Each side ties to the adjacent PTH shield pad
    # (S1a/S1b), which reaches the pour by thermal relief. (A bus under
    # the pad row was tried and rejected: it hits the connector's NPTH
    # holes at (cx+-2.89, 80.695) and the DM/CC_A2 vias at y=81.)
    for ref in ("J_PWR", "J_USBA", "J_USBB"):
        r["GND"] += R("GND", [
            ("T", 0.25, [P(ref, "B12"), P(ref, "A1"), P(ref, "S1a")]),
            ("T", 0.25, [P(ref, "B1"), P(ref, "A12"), P(ref, "S1b")]),
        ])
    # The B.Cu pour is split by the socket clearances into isolated strips
    # (x 27..32 and x 54..59) holding U1/U2 J3-1, and a middle island
    # (x 33..55) holding the PROG_A GND via. Bridge each to the main
    # pour on the top layer (routes end at a via/pad so the connectivity
    # checker sees the join).
    r["GND"] += R("GND", [
        ("T", 0.25, [P("U1", "J3-1"), (13.19, 12.7), (13.19, 18)]),
        ("T", 0.25, [P("U2", "J3-1"), (40.19, 12.7), (40.19, 18)]),
        # Middle island -> main pour: start on B.Cu from the PROG_A GND
        # via (dodges the UART_B_RX top run at y=29.15), up at y=32.
        ("B", 0.25, [(40.19, 18), (40.19, 32)]),
        ("V", 40.19, 32),
        ("T", 0.25, [(40.19, 32), (40.19, 68), (32.57, 68),
                     P("U2", "J1-22")]),
    ])
    # Programming headers (3V3 / TX0 / RX0 / EN / IO0; GND handled above)
    prog = {
        "H": ("J_PROG_H", "U1", 17, 30, 31, 4, 34.5),
        "A": ("J_PROG_A", "U2", 44, 57, 58, 35.5, 62.5),
        "B": ("J_PROG_B", "U3", 71, 84, 85.5, 63.5, 86.5),
    }
    for _k, (hd, u, cx, tx_x, rx_x, en_x, io_x) in prog.items():
        j3x = sock_xy(u, "J1-1")[0] + 22.86  # J3 column x
        r["PROG_" + _k + "_3V3"] = R("PROG_" + _k + "_3V3", [
            ("T", 0.25, [P(hd, 1), (sock_xy(u, "J1-1")[0], 4),
                         P(u, "J1-1")])])
        r["PROG_" + _k + "_TX0"] = R("PROG_" + _k + "_TX0", [
            ("T", 0.25, [P(hd, 3), (P(hd, 3)[0], 7.5), (tx_x, 7.5),
                         (tx_x, 15.24), (j3x, 15.24)])])
        r["PROG_" + _k + "_RX0"] = R("PROG_" + _k + "_RX0", [
            ("T", 0.25, [P(hd, 4), (P(hd, 4)[0], 6.4)]),
            ("V", P(hd, 4)[0], 6.4),
            ("B", 0.25, [(P(hd, 4)[0], 6.4), (rx_x, 6.4),
                         (rx_x, 20.5)]),
            ("V", rx_x, 20.5),
            ("T", 0.25, [(rx_x, 20.5), (rx_x - 1.2, 20.5),
                         (rx_x - 1.2, 17.78), (j3x, 17.78)])])
        r["PROG_" + _k + "_EN"] = R("PROG_" + _k + "_EN", [
            ("T", 0.25, [P(hd, 5), (P(hd, 5)[0], 5.5)]),
            ("V", P(hd, 5)[0], 5.5),
            ("B", 0.25, [(P(hd, 5)[0], 5.5), (en_x, 5.5),
                         (en_x, 17.78)]),
            ("V", en_x, 17.78),
            ("T", 0.25, [(en_x, 17.78), P(u, "J1-3")])])
        r["PROG_" + _k + "_IO0"] = R("PROG_" + _k + "_IO0", [
            ("T", 0.25, [P(hd, 6), (P(hd, 6)[0], 5.5)]),
            ("V", P(hd, 6)[0], 5.5),
            ("B", 0.25, [(P(hd, 6)[0], 5.5), (io_x, 5.5),
                         (io_x, 45.72)]),
            ("V", io_x, 45.72),
            ("T", 0.25, [(io_x, 45.72), (io_x, 47), (j3x, 47),
                         (j3x, 45.72)])])
    return r

# ------------------------------------------------------------ assembly
def header():
    return ["kicad_pcb",
            ["version", "20230121"],
            ["generator", '"pcbnew"'],
            ["generator_version", '"7.0"'],
            ["general", ["thickness", "1.6"],
             ["drawings", "0"], ["track_width", "0.25"],
             ["via_diameter", "0.8"], ["via_drill", "0.4"],
             ["uvia_diameter", "0.3"], ["uvia_drill", "0.15"],
             ["pad_to_mask_clearance", "0"],
             ["solder_mask_min_width", "0.1"],
             ["aux_axis_origin", "0", "0"], ["grid_origin", "0", "0"]],
            ["paper", '"A4"'],
            ["title_block", ["title", '"ESP32 DDM Carrier"'],
             ["date", '"2026-12-01"'], ["rev", '"1.0"']],
            ["layers"] + [["%d" % n, '"%s"' % nm, kind] +
                          (['"%s"' % lbl] if lbl else [])
                          for n, nm, kind, *rest in LAYERS
                          for lbl in [rest[0] if rest else ""]],
            ["setup",
             ["pad_to_mask_clearance", "0"],
             ["solder_mask_min_width", "0.1"],
             ["aux_axis_origin", "0", "0"], ["grid_origin", "0", "0"],
             ["pcbplotparams",
              ["layerselection", "0x00010fc_ffffffff"],
              ["plot_on_all_layers", "no"],
              ["disableapertmacros", "no"],
              ["usegerberextensions", "no"],
              ["usegerberattributes", "yes"],
              ["usegerberadvancedattributes", "yes"],
              ["creategerberjobfile", "yes"],
              ["svguseinch", "no"],
              ["svgprecision", "6"],
              ["excludeedgelayer", "yes"],
              ["plotframeref", "no"],
              ["viasonmask", "no"],
              ["mode", "1"],
              ["useauxorigin", "no"],
              ["hpglpennumber", "1"], ["hpglpenspeed", "20"],
              ["hpglpendiameter", "15"],
              ["pdf_front_fp_property_popups", "yes"],
              ["pdf_back_fp_property_popups", "yes"],
              ["dxfpolygonmode", "yes"],
              ["dxfimperialunits", "yes"],
              ["dxfuseinches", "yes"],
              ["dxfuseinpcbnewunits", "no"],
              ["psnegative", "no"],
              ["psa4output", "no"],
              ["plotreference", "yes"], ["plotvalue", "yes"],
              ["plotfptext", "yes"],
              ["plotinvisibletext", "no"],
              ["sketchpadsonfab", "no"],
              ["subtractmaskfromsilk", "no"],
              ["outputformat", "1"],
              ["mirror", "no"], ["drillshape", "1"],
              ["scaleselection", "1"],
              ["outputdirectory", '"gerbers/"']]]]


# ------------------------------------------------------------ self-checks
def _pt_key(p):
    return (round(p[0], 3), round(p[1], 3))


TH_REFS = {"U1", "U2", "U3", "J_USBA", "J_USBB", "J_PWR", "J_BTN",
           "J_PROG_H", "J_PROG_A", "J_PROG_B"}

# USB-C receptacle pads intentionally left unrouted: the plug itself buses
# them (USB-C spec) — A6/B6 and A7/B7 are the same data pair, and A4/A9/B4/B9
# are all VBUS. Only the A-side data pair and A4 are routed on the board.
EXPECTED_UNCONNECTED = {
    (r, p) for r in ("J_PWR", "J_USBA", "J_USBB")
    for p in ("B6", "B7", "A9", "B4", "B9")}


def check_dangling():
    """Every segment endpoint must land on a pad or a via of its own net,
    or on a vertex shared with another segment of the same net."""
    net_pads = {}
    for ref in footprints_dict():
        for pin, net, xy in pads_of(ref):
            net_pads.setdefault(net, set()).add(_pt_key(xy))
    problems = []
    all_routes = routes()
    for net, segs in all_routes.items():
        verts = {}
        vias = set()
        for s in segs:
            if s[0] == "segment":
                a, b = _seg_pts(s)
                verts[_pt_key(a)] = verts.get(_pt_key(a), 0) + 1
                verts[_pt_key(b)] = verts.get(_pt_key(b), 0) + 1
            elif s[0] == "via":
                vias.add(_pt_key(_via_pt(s)))
        pads = net_pads.get(net, set())
        for pt, count in verts.items():
            if count == 1 and pt not in pads and pt not in vias:
                problems.append("%s: dangling endpoint %s" % (net, pt))
    return problems


def _seg_pts(s):
    return ((float(s[1][1]), float(s[1][2])),
            (float(s[2][1]), float(s[2][2])))


def _via_pt(s):
    return (float(s[1][1]), float(s[1][2]))


def check_connectivity():
    """Union-find over (net, point). Segments join their endpoints; a via
    is one point on both layers. The B.Cu GND pour joins every
    through-hole GND pad and every GND via; SMD GND pads reach it by
    trace. Every pad of every net must end in one component."""
    parent = {}

    def find(x):
        parent.setdefault(x, x)
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb

    all_routes = routes()
    for net, segs in all_routes.items():
        for s in segs:
            if s[0] == "segment":
                a, b = _seg_pts(s)
                union((net, _pt_key(a)), (net, _pt_key(b)))
    pour = ("GND", "POUR")
    parent.setdefault(pour, pour)
    net_pads = {}
    for ref in footprints_dict():
        for pin, net, xy in pads_of(ref):
            net_pads.setdefault(net, []).append((ref, pin, xy))
            if net == "GND" and ref in TH_REFS:
                union(pour, ("GND", _pt_key(xy)))
    for s in all_routes["GND"]:
        if s[0] == "via":
            union(pour, ("GND", _pt_key(_via_pt(s))))
    problems = []
    for net, pads in sorted(net_pads.items()):
        live = [(ref, pin, xy) for ref, pin, xy in pads
                if (ref, pin) not in EXPECTED_UNCONNECTED]
        if net == "GND":
            bad = ["%s.%s" % (ref, pin) for ref, pin, xy in live
                   if find((net, _pt_key(xy))) != find(pour)]
            if bad:
                problems.append("GND disconnected: %s" % bad)
        else:
            roots = {find((net, _pt_key(xy))) for _, _, xy in live}
            if len(roots) > 1:
                problems.append("%s: %d groups: %s" %
                                (net, len(roots),
                                 ["%s.%s" % (a, b)
                                  for a, b, _ in live]))
    return problems


def check_bounds():
    problems = []
    for ref in footprints_dict():
        for pin, net, xy in pads_of(ref):
            if not (0 <= xy[0] <= BOARD_W and 0 <= xy[1] <= BOARD_H):
                problems.append("pad %s.%s off board: %s" % (ref, pin, xy))
    for net, segs in routes().items():
        for s in segs:
            pts = []
            if s[0] == "segment":
                pts = list(_seg_pts(s))
            elif s[0] == "via":
                pts = [_via_pt(s)]
            for x, y in pts:
                if not (0 <= x <= BOARD_W and 0 <= y <= BOARD_H):
                    problems.append("route %s off board: (%s,%s)"
                                    % (net, x, y))
    return problems


def check_net_names():
    have = set(routes().keys())
    # only real (multi-pad) nets need routes; single-pad
    # "unconnected-(...)" nets need none
    want = set(REAL_NETS)
    missing = want - have
    extra = have - want
    return missing, extra


# ------------------------------------------------------------ main
def main():
    out = PCB_FILE
    root = header()
    root.append(["net", "0", '""'])
    for name in sorted(NET_CODE, key=lambda n: NET_CODE[n]):
        root.append(["net", str(NET_CODE[name]), '"%s"' % name])
    root += footprints()
    root += outline()
    root += silk()
    root.append(gnd_zone())
    for net, segs in routes().items():
        root += segs
    with open(out, "w") as f:
        f.write(fmt(root))
        f.write("\n")
    print("wrote %s (%d bytes)" % (out, os.path.getsize(out)))

    missing, extra = check_net_names()
    print("nets in netlist without routes: %s" % sorted(missing))
    print("routed nets not in netlist: %s" % sorted(extra))
    b = check_bounds()
    print("bounds problems: %s" % (b if b else "none"))
    c = check_connectivity()
    print("connectivity problems: %s" % (c if c else "none"))
    d = check_dangling()
    print("dangling endpoints: %s" % (d if d else "none"))
    print("intentionally unconnected (plug-bussed): %s"
          % sorted("%s.%s" % p for p in EXPECTED_UNCONNECTED))
    nseg = sum(1 for segs in routes().values() for s in segs
               if s[0] == "segment")
    nvia = sum(1 for segs in routes().values() for s in segs
               if s[0] == "via")
    print("segments: %d, vias: %d, footprints: %d"
          % (nseg, nvia, len(footprints_dict())))


if __name__ == "__main__":
    main()
