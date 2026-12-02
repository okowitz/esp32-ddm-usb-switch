#!/usr/bin/env python3
"""Generate esp32-ddm-carrier.kicad_sch (KiCad 7) for the ESP32 DDM carrier board.

Stage 1: schematic only (no layout, no Gerbers yet).
Run:  python3 gen_schematic.py
Outputs (in this directory):
  esp32-ddm-carrier.kicad_sch   - the schematic
  esp32-ddm-carrier.kicad_pro   - minimal KiCad project file

Method: standard-library symbols are extracted verbatim from the installed
KiCad 7 symbol libraries; the DevKitC-1 socket symbol is built from the
verified Espressif header pinout (see DEVKIT_J1 / DEVKIT_J3 below).
All geometry is computed from the parsed symbol pin positions, so wires
always land exactly on pins. No rotations are used anywhere.
"""
import json
import re
import uuid
from pathlib import Path

HERE = Path(__file__).resolve().parent
SYM_DIR = Path("/usr/share/kicad/symbols")
OUT_SCH = HERE / "esp32-ddm-carrier.kicad_sch"
OUT_PRO = HERE / "esp32-ddm-carrier.kicad_pro"

ROOT_UUID = str(uuid.uuid4())


def new_uuid():
    return str(uuid.uuid4())


def num(v):
    """Format a coordinate the way KiCad does (2 decimals, no trailing junk)."""
    s = f"{v:.2f}"
    if "." in s:
        s = s.rstrip("0").rstrip(".")
    if s in ("-0", ""):
        s = "0"
    return s


# ---------------------------------------------------------------- S-expressions
def tokenize(s):
    toks = []
    i, n = 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace():
            i += 1
            continue
        if c in "()":
            toks.append(c)
            i += 1
            continue
        if c == '"':
            j = i + 1
            buf = []
            while j < n:
                if s[j] == "\\" and j + 1 < n:
                    buf.append(s[j])
                    buf.append(s[j + 1])
                    j += 2
                    continue
                if s[j] == '"':
                    break
                buf.append(s[j])
                j += 1
            toks.append('"' + "".join(buf) + '"')
            i = j + 1
            continue
        j = i
        while j < n and not s[j].isspace() and s[j] not in '()"':
            j += 1
        toks.append(s[i:j])
        i = j
    return toks


def parse_all(s):
    """All top-level S-expression forms in the text (a .kicad_sch has one)."""
    toks = tokenize(s)
    stack = [[]]
    for t in toks:
        if t == "(":
            stack.append([])
        elif t == ")":
            node = stack.pop()
            stack[-1].append(node)
        else:
            stack[-1].append(t)
    if len(stack) != 1:
        raise ValueError("unbalanced parentheses")
    return stack[0]


def parse_sexpr(s):
    return parse_all(s)[0]


def fmt(node, ind=0):
    """Pretty-print an S-expression tree (KiCad-style, 2-space indent)."""
    pad = "  " * ind
    if isinstance(node, str):
        return pad + node
    if isinstance(node, (int, float)):
        return pad + str(node)
    if not node:
        return pad + "()"
    head = node[0]
    head_s = head if isinstance(head, str) else fmt(head, 0).strip()
    if all(isinstance(c, str) for c in node[1:]):
        return pad + "(" + " ".join([head_s] + node[1:]) + ")"
    out = [pad + "(" + head_s]
    for c in node[1:]:
        out.append(fmt(c, ind + 1))
    out.append(pad + ")")
    return "\n".join(out)


def extract_symbol(lib_file, name):
    """Return the raw text of one base symbol block from an installed library."""
    txt = (SYM_DIR / lib_file).read_text(encoding="utf-8", errors="replace")
    i = txt.find('(symbol "' + name + '"')
    if i < 0:
        raise KeyError((lib_file, name))
    depth, j = 0, i
    while True:
        c = txt[j]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                break
        j += 1
    return txt[i:j + 1]


def symbol_pins(block_text):
    """Pin map {number: (x, y, angle, name)} for the unit-1 sub-symbol.

    Coordinates are returned in SCHEMATIC space: KiCad library symbols are
    authored Y-up, so the stored y is negated on load. The stored pin angle
    is already screen-convention (direction from the connection point into
    the symbol body) and is kept as-is.
    """
    tree = parse_sexpr(block_text)
    pins = {}
    # walk to nested (symbol "<name>_1_1" ...) blocks
    def walk(node):
        if isinstance(node, list) and node and node[0] == "symbol":
            for child in node[1:]:
                if isinstance(child, list) and child and child[0] == "symbol":
                    sub = child[1] if len(child) > 1 else ""
                    if isinstance(sub, str) and (
                            sub.strip('"').endswith("_0_1")
                            or sub.strip('"').endswith("_1_1")):
                        for item in child[2:]:
                            if isinstance(item, list) and item and item[0] == "pin":
                                at = next(c for c in item if isinstance(c, list) and c and c[0] == "at")
                                nm = next(c for c in item if isinstance(c, list) and c and c[0] == "name")
                                nb = next(c for c in item if isinstance(c, list) and c and c[0] == "number")
                                pins[nb[1].strip('"')] = (
                                    float(at[1]), -float(at[2]), int(at[3]),
                                    nm[1].strip('"'),
                                )
                walk(child)
    walk(tree)
    return pins


# ------------------------------------------------- DevKitC-1 verified pinout
# Source: Espressif ESP32-S3-DevKitC-1 User Guide, "Header Block" (J1/J3),
# cross-checked against espboards.dev (drawn from ESP32-S3 Series Datasheet
# v2.2). J1 = left header, J3 = right header, both 1x22, 2.54 mm pitch.
# Note: J3-21 and J3-22 are BOTH GND on this board; 5V exists only on J1-21.
# 5V pin is a sanctioned power input ("5V and G (GND) pins" power option).
DEVKIT_J1 = ["3V3", "3V3", "RST", "IO4", "IO5", "IO6", "IO7", "IO15", "IO16",
             "IO17", "IO18", "IO8", "IO3", "IO46", "IO9", "IO10", "IO11",
             "IO12", "IO13", "IO14", "5V", "GND"]
DEVKIT_J3 = ["GND", "IO43", "IO44", "IO1", "IO2", "IO42", "IO41", "IO40",
             "IO39", "IO38", "IO37", "IO36", "IO35", "IO0", "IO45", "IO48",
             "IO47", "IO21", "IO20", "IO19", "GND", "GND"]
DEVKIT_DOC = ("https://www.mouser.kr/pdfDocs/"
              "Espressif-ESP32-S3-User-Guide-devkitc-1-26-22.pdf")


def devkit_symbol_block():
    """Build the custom ESP32-S3-DevKitC-1 socket symbol (44 pins)."""
    pins = []
    # lib symbols are authored Y-up: pin k sits at y = +26.67 - k*2.54 in
    # the library, which KiCad flips to schematic Y-down on load, putting
    # J1-1 / J3-1 at the TOP of the symbol (see devkit_pins()).
    for k, name in enumerate(DEVKIT_J1):
        y = 26.67 - k * 2.54
        pins.append(("J1-%d" % (k + 1), name, -22.86, y, 0))
    for k, name in enumerate(DEVKIT_J3):
        y = 26.67 - k * 2.54
        pins.append(("J3-%d" % (k + 1), name, 22.86, y, 180))

    def fx(sz=1.27):
        return ["effects", ["font", ["size", num(sz), num(sz)]]]

    pin_items = []
    for number, name, x, y, ang in pins:
        pin_items.append([
            "pin", "passive", "line",
            ["at", num(x), num(y), str(ang)], ["length", "2.54"],
            ["name", '"%s"' % name, fx()],
            ["number", '"%s"' % number, fx()],
        ])
    block = [
        "symbol", '"esp32-ddm:ESP32-S3-DevKitC-1"',
        ["pin_names", ["offset", "1.016"]],
        ["pin_numbers", "hide"],
        ["property", '"Reference"', '"U"', ["id", "0"],
         ["at", "0", "-33.02", "0"], fx()],
        ["property", '"Value"', '"ESP32-S3-DevKitC-1"', ["id", "1"],
         ["at", "0", "33.02", "0"], fx()],
        ["property", '"Footprint"', '""', ["id", "2"],
         ["at", "0", "0", "0"], ["effects", ["font", ["size", "1.27", "1.27"]], "hide"]],
        ["property", '"Datasheet"', '"%s"' % DEVKIT_DOC, ["id", "3"],
         ["at", "0", "0", "0"], ["effects", ["font", ["size", "1.27", "1.27"]], "hide"]],
        ["property", '"ki_keywords"', '"ESP32-S3 DevKitC-1"', ["id", "4"],
         ["at", "0", "0", "0"], ["effects", ["font", ["size", "1.27", "1.27"]], "hide"]],
        ["property", '"ki_description"',
         '"ESP32-S3-DevKitC-1 dev board, 2x22 header sockets"', ["id", "5"],
         ["at", "0", "0", "0"], ["effects", ["font", ["size", "1.27", "1.27"]], "hide"]],
        ["symbol", '"ESP32-S3-DevKitC-1_0_1"',
         ["rectangle", ["start", "-20.32", "-29.21"], ["end", "20.32", "29.21"],
          ["stroke", ["width", "0.254"], ["type", "default"]],
          ["fill", ["type", "background"]]]],
        ["symbol", '"ESP32-S3-DevKitC-1_1_1"'] + pin_items,
    ]
    return block


def devkit_pins():
    """Pin map {number: (x, y, angle, name)} for the custom DevKit symbol."""
    pins = {}
    for k, name in enumerate(DEVKIT_J1):
        pins["J1-%d" % (k + 1)] = (-22.86, -26.67 + k * 2.54, 0, name)
    for k, name in enumerate(DEVKIT_J3):
        pins["J3-%d" % (k + 1)] = (22.86, -26.67 + k * 2.54, 180, name)
    return pins


# ---------------------------------------------------------------- emitters
def fx(sz=1.27, justify=None):
    eff = ["effects", ["font", ["size", num(sz), num(sz)]]]
    if justify:
        eff.append(["justify"] + justify.split())
    return eff


def prop(name, value, pid, x, y, angle=0, hide=False):
    p = ["property", '"%s"' % name, '"%s"' % value, ["id", str(pid)],
         ["at", num(x), num(y), str(angle)], fx()]
    if hide:
        p[-1].append("hide")
    return p


class Schematic:
    def __init__(self):
        self.lib_blocks = []      # raw text blocks for lib_symbols
        self.items = []           # top-level schematic items (nested lists)
        self.instances = {}       # ref -> dict(lib_id, x, y, pins)
        self.lib_pins = {}        # lib_id -> pin map
        self.nets = {}            # net name -> list of (ref, pin) for checking

    def add_lib(self, lib_file, name):
        # .kicad_sym stores bare names; a .kicad_sch lib_symbols entry is
        # named by its full lib_id ("Connector:USB_C_..."), so rewrite the
        # top-level symbol name on extract (nested _0_1/_1_1 names untouched).
        lib = lib_file[:-len(".kicad_sym")]
        raw = extract_symbol(lib_file, name)
        raw = raw.replace('(symbol "%s"' % name,
                          '(symbol "%s:%s"' % (lib, name), 1)
        self.lib_blocks.append(raw)
        self.lib_pins["%s:%s" % (lib, name)] = symbol_pins(raw)
        return self.lib_blocks[-1]

    def add_custom_lib(self, block):
        self.lib_blocks.append(fmt(block))
        name = block[1].strip('"')
        self.lib_pins[name] = devkit_pins()
        return name

    def place(self, lib_id, ref, value, x, y, footprint="", datasheet="",
              angle=0, unit=1, ref_off=(-20.32, -33.02),
              val_off=(-20.32, 33.02)):
        pins = self.lib_pins[lib_id]
        inst = ["symbol",
                ["lib_id", '"%s"' % lib_id],
                ["at", num(x), num(y), str(angle)],
                ["unit", str(unit)],
                ["in_bom", "yes"],
                ["on_board", "yes"],
                ["dnp", "no"],
                ["uuid", new_uuid()],
                prop("Reference", ref, 0, x + ref_off[0], y + ref_off[1]),
                prop("Value", value, 1, x + val_off[0], y + val_off[1]),
                prop("Footprint", footprint, 2, x, y, hide=True),
                prop("Datasheet", datasheet, 3, x, y, hide=True),
                ] + [["pin", '"%s"' % pin, ["uuid", new_uuid()]]
                     for pin in pins] + [
                ["instances", ["project", '"esp32-ddm-carrier"',
                               ["path", '"/%s"' % ROOT_UUID,
                                ["reference", '"%s"' % ref],
                                ["unit", str(unit)]]]],
                ]
        self.items.append(inst)
        self.instances[ref] = {"lib_id": lib_id, "x": x, "y": y,
                                "angle": angle, "pins": pins}
        return inst

    def pin_at(self, ref, pin_number):
        inst = self.instances[ref]
        px, py, ang, _name = inst["pins"][pin_number]
        # angle is always 0 for every instance in this design
        assert inst["angle"] == 0
        return (inst["x"] + px, inst["y"] + py, ang)

    def wire(self, pts):
        # this kicad-cli build rejects wires with >2 points: split any
        # polyline into consecutive two-point segments.
        for a, b in zip(pts, pts[1:]):
            self.items.append([
                "wire",
                ["pts", ["xy", num(a[0]), num(a[1])],
                        ["xy", num(b[0]), num(b[1])]],
                ["stroke", ["width", "0"], ["type", "solid"]],
                ["uuid", new_uuid()],
            ])

    def glabel(self, name, x, y, angle, shape="bidirectional"):
        self.items.append([
            "global_label", '"%s"' % name,
            ["shape", shape],
            ["at", num(x), num(y), str(angle)],
            fx(justify="left"),
            ["uuid", new_uuid()],
            prop("Intersheet References", "", 0, x, y, hide=True),
        ])

    def text(self, s, x, y, size=1.27):
        self.items.append([
            "text", '"%s"' % s,
            ["at", num(x), num(y), "0"],
            fx(size, justify="left bottom"),
            ["uuid", new_uuid()],
        ])

    def no_connect(self, x, y):
        self.items.append([
            "no_connect", ["at", num(x), num(y)], ["uuid", new_uuid()],
        ])

    # -- connection helpers -------------------------------------------------
    def stub_label(self, ref, pin_number, net, shape="bidirectional",
                   length=5.08):
        """Short wire out of a pin ending in a global label with `net`."""
        x, y, ang = self.pin_at(ref, pin_number)
        # outward direction is opposite the pin's into-symbol angle
        # (angle = direction from the connection point into the body,
        # screen convention: 0=right, 90=up, 180=left, 270=down)
        dx, dy = {0: (-1, 0), 90: (0, 1), 180: (1, 0), 270: (0, -1)}[ang]
        x2, y2 = x + dx * length, y + dy * length
        self.wire([(x, y), (x2, y2)])
        lab_ang = (ang + 180) % 360
        self.glabel(net, x2, y2, lab_ang, shape)
        self.nets.setdefault(net, []).append((ref, pin_number))

    def stub_gnd(self, ref, pin_number, length=5.08):
        self.stub_label(ref, pin_number, "GND", shape="passive",
                        length=length)

    def no_connect_pin(self, ref, pin_number):
        x, y, _ang = self.pin_at(ref, pin_number)
        self.no_connect(x, y)


# ------------------------------------------------------------------- layout
# A3 sheet, 420 x 297 mm. All instances unrotated (angle 0).
DEVKIT_LIB = "esp32-ddm:ESP32-S3-DevKitC-1"
USBC_LIB = "Connector:USB_C_Receptacle_USB2.0_16P"
USBC_FP = "Connector_USB:USB_C_Receptacle_XKB_U262-16XN-4BVC11"
PROG_LIB = "Connector:Conn_01x06_Pin"
PROG_FP = "esp32-ddm-carrier:ProgHeader_1x06_Horizontal"  # rev 0.3: same 1x06 part, laid flat for the top-edge strip
DEVKIT_FP = "esp32-ddm-carrier:DevKitC1_Socket_2x22"
JACK_FP = "esp32-ddm-carrier:PJ324_5Pin"
JACK_LIB = "Connector_Audio:AudioJack3"
R_LIB = "Device:R"
LED_LIB = "Device:LED"
GND_LIB = "power:GND"

USBC_DOC = "https://www.lcsc.com/product-detail/_XUNPU-_C2835315.html"


def build():
    sch = Schematic()
    sch.add_lib("Connector.kicad_sym", "USB_C_Receptacle_USB2.0_16P")
    sch.add_lib("Connector.kicad_sym", "Conn_01x06_Pin")
    sch.add_lib("Connector_Audio.kicad_sym", "AudioJack3")
    sch.add_lib("Device.kicad_sym", "R")
    sch.add_lib("Device.kicad_sym", "LED")
    sch.add_lib("power.kicad_sym", "GND")
    sch.add_custom_lib(devkit_symbol_block())

    # --- DevKit boards ------------------------------------------------------
    sch.place(DEVKIT_LIB, "U1", "ESP32-S3-DevKitC-1", 75, 148,
              footprint=DEVKIT_FP, datasheet=DEVKIT_DOC)
    sch.place(DEVKIT_LIB, "U2", "ESP32-S3-DevKitC-1", 215, 72,
              footprint=DEVKIT_FP, datasheet=DEVKIT_DOC)
    sch.place(DEVKIT_LIB, "U3", "ESP32-S3-DevKitC-1", 215, 222,
              footprint=DEVKIT_FP, datasheet=DEVKIT_DOC)

    # --- USB-C receptacles --------------------------------------------------
    # J_USBA top, J_USBB middle, J_PWR low — but clear of the A3 title block
    # (top edge ~y=251) and of each other's CC-resistor columns.
    # Footprint is the XKB U262-16XN-4BVC11: the exact footprint the
    # Twisted-Fields Cm4 motherboard uses for this same part (TYPEC-304J-
    # BCP16, LCSC C2835315). Verify it against the physical part on arrival
    # (Dec 10-16) before ordering boards.
    sch.place(USBC_LIB, "J_USBA", "USB-C 16P", 340, 60,
              footprint=USBC_FP, datasheet=USBC_DOC,
              ref_off=(-25, -24), val_off=(-25, 24))
    sch.place(USBC_LIB, "J_USBB", "USB-C 16P", 340, 130,
              footprint=USBC_FP, datasheet=USBC_DOC,
              ref_off=(-25, -24), val_off=(-25, 24))
    sch.place(USBC_LIB, "J_PWR", "USB-C 16P", 340, 200,
              footprint=USBC_FP, datasheet=USBC_DOC,
              ref_off=(-25, -24), val_off=(-25, 24))

    # --- Programming headers (one 6-pin header per board) ------------------
    # Pin order (header pin 1 at the top of the symbol): 1: 3V3, 2: GND,
    # 3: TX0 (GPIO43), 4: RX0 (GPIO44), 5: EN (RST), 6: IO0 (BOOT).
    # An external USB-serial adapter plugs here to flash a board without
    # pulling it from its socket or opening the box. Each board's 3V3 is
    # its own net (never tie the three 3V3 rails together); GND is common.
    sch.place(PROG_LIB, "J_PROG_A", "PROG-A 1x06", 30, 70,
              footprint=PROG_FP, ref_off=(-8, -12), val_off=(-8, 12))
    sch.place(PROG_LIB, "J_PROG_H", "PROG-HOST 1x06", 30, 140,
              footprint=PROG_FP, ref_off=(-8, -12), val_off=(-8, 12))
    sch.place(PROG_LIB, "J_PROG_B", "PROG-B 1x06", 30, 210,
              footprint=PROG_FP, ref_off=(-8, -12), val_off=(-8, 12))

    # --- CC resistors (5.1k, 0603) ------------------------------------------
    # x=388 keeps their Reference text clear of the receptacles' D+/D- labels.
    for ref, y in [("R_CC_A1", 70.16), ("R_CC_A2", 98.0),
                   ("R_CC_B1", 140.16), ("R_CC_B2", 168.0),
                   ("R_CC_P1", 210.16), ("R_CC_P2", 238.0)]:
        sch.place(R_LIB, ref, "5.1k", 388, y,
                  footprint="Resistor_SMD:R_0603_1608Metric",
                  ref_off=(-8, -7), val_off=(-8, 7))

    # --- LED resistors + LEDs -----------------------------------------------
    sch.place(R_LIB, "R1", "220", 60, 200,
              footprint="Resistor_SMD:R_0603_1608Metric",
              ref_off=(-8, -7), val_off=(-8, 7))
    sch.place(R_LIB, "R2", "220", 60, 236,
              footprint="Resistor_SMD:R_0603_1608Metric",
              ref_off=(-8, -7), val_off=(-8, 7))
    sch.place(LED_LIB, "D1", "LED red 0603", 45, 214,
              footprint="LED_SMD:LED_0603_1608Metric",
              ref_off=(-8, -7), val_off=(-8, 7))
    sch.place(LED_LIB, "D2", "LED red 0603", 45, 250,
              footprint="LED_SMD:LED_0603_1608Metric",
              ref_off=(-8, -7), val_off=(-8, 7))

    # --- 3.5 mm jack ---------------------------------------------------------
    sch.place(JACK_LIB, "J_BTN", "PJ324 3.5mm TRS", 75, 252,
              footprint=JACK_FP, ref_off=(-8, -7), val_off=(-8, 10))

    # --- single GND anchor symbol -------------------------------------------
    gnd = sch.place(GND_LIB, "#PWR01", "GND", 210, 282)
    # power-symbol texts are hidden in the library; hide them here too
    # (match by name, not index, so the code survives place() edits)
    for item in gnd:
        if (isinstance(item, list) and item and item[0] == "property"
                and item[1] in ('"Reference"', '"Value"')):
            item[5].append("hide")
    # global label on the same point anchors the GND net
    sch.glabel("GND", 210, 282, 0, shape="passive")
    sch.nets.setdefault("GND", []).append(("#PWR01", "1"))

    return sch


# ------------------------------------------------------------------- wiring
# Net table. Each entry: (net, [(ref, pin), ...]) — every pin listed here
# gets a short stub + global label. Pins NOT listed get no-connect markers.
# Verified against firmware/host/main/{uart_link,switch}.h and
# firmware/emu/main/uart_link.h (Dec 1, 2026).
NETS = [
    # UART links, 1 Mbps 8N1, crossed: HOST TX -> EMU RX, EMU TX -> HOST RX
    ("UART_A_TX", [("U1", "J1-10"), ("U2", "J1-11")]),   # HOST IO17 -> EMU-A IO18
    ("UART_A_RX", [("U2", "J1-9"), ("U1", "J1-9")]),     # EMU-A IO16 -> HOST IO16
    ("UART_B_TX", [("U1", "J3-18"), ("U3", "J1-11")]),   # HOST IO21 -> EMU-B IO18
    ("UART_B_RX", [("U3", "J1-9"), ("U1", "J1-8")]),     # EMU-B IO16 -> HOST IO15
    # button + LEDs (HOST)
    ("BTN", [("U1", "J1-5"), ("J_BTN", "T")]),               # HOST IO5 -> jack TIP
    ("LED_A", [("U1", "J1-16"), ("R1", "1")]),            # HOST IO10 -> R1
    ("LED_B", [("U1", "J1-17"), ("R2", "1")]),            # HOST IO11 -> R2
    # separate 5V rails (GND is the ONLY shared net)
    ("VBUS_A", [("U2", "J1-21"), ("J_USBA", "A4")]),
    ("VBUS_B", [("U3", "J1-21"), ("J_USBB", "A4")]),
    ("VBUS_HOST", [("U1", "J1-21"), ("J_PWR", "A4")]),
    # USB data: carrier receptacle -> EMU native-USB pins (IO20=D+, IO19=D-)
    ("USB_A_DP", [("U2", "J3-19"), ("J_USBA", "A6"), ("J_USBA", "B6")]),
    ("USB_A_DM", [("U2", "J3-20"), ("J_USBA", "A7"), ("J_USBA", "B7")]),
    ("USB_B_DP", [("U3", "J3-19"), ("J_USBB", "A6"), ("J_USBB", "B6")]),
    ("USB_B_DM", [("U3", "J3-20"), ("J_USBB", "A7"), ("J_USBB", "B7")]),
    # USB-C CC termination: 5.1k pull-downs so the PC / charger sees a device
    ("CC_A1", [("J_USBA", "A5"), ("R_CC_A1", "1")]),
    ("CC_A2", [("J_USBA", "B5"), ("R_CC_A2", "1")]),
    ("CC_B1", [("J_USBB", "A5"), ("R_CC_B1", "1")]),
    ("CC_B2", [("J_USBB", "B5"), ("R_CC_B2", "1")]),
    ("CC_P1", [("J_PWR", "A5"), ("R_CC_P1", "1")]),
    ("CC_P2", [("J_PWR", "B5"), ("R_CC_P2", "1")]),
    # Programming headers: UART0 + EN + BOOT + 3V3 per board.
    # Header pins: 1: 3V3, 2: GND, 3: TX0 (GPIO43), 4: RX0 (GPIO44),
    # 5: EN (RST), 6: IO0 (BOOT). 3V3 is a separate net per board.
    ("PROG_A_3V3", [("U2", "J1-1"), ("J_PROG_A", "1")]),
    ("PROG_A_TX0", [("U2", "J3-2"), ("J_PROG_A", "3")]),
    ("PROG_A_RX0", [("U2", "J3-3"), ("J_PROG_A", "4")]),
    ("PROG_A_EN", [("U2", "J1-3"), ("J_PROG_A", "5")]),
    ("PROG_A_IO0", [("U2", "J3-14"), ("J_PROG_A", "6")]),
    ("PROG_H_3V3", [("U1", "J1-1"), ("J_PROG_H", "1")]),
    ("PROG_H_TX0", [("U1", "J3-2"), ("J_PROG_H", "3")]),
    ("PROG_H_RX0", [("U1", "J3-3"), ("J_PROG_H", "4")]),
    ("PROG_H_EN", [("U1", "J1-3"), ("J_PROG_H", "5")]),
    ("PROG_H_IO0", [("U1", "J3-14"), ("J_PROG_H", "6")]),
    ("PROG_B_3V3", [("U3", "J1-1"), ("J_PROG_B", "1")]),
    ("PROG_B_TX0", [("U3", "J3-2"), ("J_PROG_B", "3")]),
    ("PROG_B_RX0", [("U3", "J3-3"), ("J_PROG_B", "4")]),
    ("PROG_B_EN", [("U3", "J1-3"), ("J_PROG_B", "5")]),
    ("PROG_B_IO0", [("U3", "J3-14"), ("J_PROG_B", "6")]),
]

# GND pins: stub + "GND" global label (one GND power symbol anchors the net).
GND_PINS = [
    ("U1", "J1-22"), ("U1", "J3-1"), ("U1", "J3-21"), ("U1", "J3-22"),
    ("U2", "J1-22"), ("U2", "J3-1"), ("U2", "J3-21"), ("U2", "J3-22"),
    ("U3", "J1-22"), ("U3", "J3-1"), ("U3", "J3-21"), ("U3", "J3-22"),
    ("J_USBA", "A1"), ("J_USBA", "S1"),
    ("J_USBB", "A1"), ("J_USBB", "S1"),
    ("J_PWR", "A1"), ("J_PWR", "S1"),
    ("R_CC_A1", "2"), ("R_CC_A2", "2"),
    ("R_CC_B1", "2"), ("R_CC_B2", "2"),
    ("R_CC_P1", "2"), ("R_CC_P2", "2"),
    ("J_BTN", "S"),  # jack sleeve -> GND (wired below, not a stub)
    ("J_PROG_A", "2"), ("J_PROG_H", "2"), ("J_PROG_B", "2"),  # header GND
]
# stacked duplicate pins sharing one connection point with a listed pin
STACKED = {
    ("J_USBA", "A4"): [("J_USBA", "A9"), ("J_USBA", "B4"), ("J_USBA", "B9")],
    ("J_USBB", "A4"): [("J_USBB", "A9"), ("J_USBB", "B4"), ("J_USBB", "B9")],
    ("J_PWR", "A4"): [("J_PWR", "A9"), ("J_PWR", "B4"), ("J_PWR", "B9")],
    ("J_USBA", "A1"): [("J_USBA", "A12"), ("J_USBA", "B1"), ("J_USBA", "B12")],
    ("J_USBB", "A1"): [("J_USBB", "A12"), ("J_USBB", "B1"), ("J_USBB", "B12")],
    ("J_PWR", "A1"): [("J_PWR", "A12"), ("J_PWR", "B1"), ("J_PWR", "B12")],
}

# pins deliberately left unconnected (no-connect markers)
NC_PINS = [
    ("J_USBA", "A8"), ("J_USBA", "B8"), ("J_USBB", "A8"), ("J_USBB", "B8"),
    ("J_PWR", "A6"), ("J_PWR", "A7"), ("J_PWR", "A8"),
    ("J_PWR", "B6"), ("J_PWR", "B7"), ("J_PWR", "B8"),
    ("J_BTN", "R"),  # jack ring: only used if the button is wired to it
]


def wire_nets(sch):
    # global-label nets. DevKit stubs are 10.16 mm so the label text clears
    # the pin names drawn inside the socket bodies; everything else 5.08.
    def L(ref):
        return 10.16 if ref in ("U1", "U2", "U3") else 5.08
    for net, pins in NETS:
        shape = "passive" if net.startswith("VBUS") else "bidirectional"
        for ref, pin in pins:
            sch.stub_label(ref, pin, net, shape=shape, length=L(ref))
            for extra in STACKED.get((ref, pin), []):
                sch.nets.setdefault(net, []).append(extra)
    # ground
    for ref, pin in GND_PINS:
        if (ref, pin) == ("J_BTN", "S"):
            continue  # wired directly below
        sch.stub_gnd(ref, pin, length=L(ref))
        for extra in STACKED.get((ref, pin), []):
            sch.nets.setdefault("GND", []).append(extra)
    # no-connects (explicit list + every unused DevKit pin)
    for ref, pin in NC_PINS:
        sch.no_connect_pin(ref, pin)
    for ref in ("U1", "U2", "U3"):
        used = {pin for _net, pins in NETS for r, pin in pins if r == ref}
        used |= {pin for r, pin in GND_PINS if r == ref}
        for pin in sch.instances[ref]["pins"]:
            if pin not in used:
                sch.no_connect_pin(ref, pin)


def wire_local(sch):
    # LED chains: R bottom -> LED anode -> LED cathode -> GND label
    for r_ref, d_ref in [("R1", "D1"), ("R2", "D2")]:
        rx, ry, _ = sch.pin_at(r_ref, "2")          # resistor bottom pin
        ax, ay, _ = sch.pin_at(d_ref, "2")          # LED anode (right pin)
        kx, ky, _ = sch.pin_at(d_ref, "1")          # LED cathode (left pin)
        sch.wire([(rx, ry), (rx, ay), (ax, ay)])
        sch.wire([(kx, ky), (kx - 9.19, ky), (kx - 9.19, ky + 5.08)])
        sch.glabel("GND", kx - 9.19, ky + 5.08, 270, shape="passive")
        sch.nets.setdefault("GND", []).extend(
            [(r_ref, "2"), (d_ref, "2"), (d_ref, "1")])
    # jack sleeve -> GND (direct wire, routed clear of the BTN label)
    sx, sy, _ = sch.pin_at("J_BTN", "S")
    sch.wire([(sx, sy), (sx + 17.92, sy), (sx + 17.92, sy + 10.54)])
    sch.glabel("GND", sx + 17.92, sy + 10.54, 270, shape="passive")
    sch.nets.setdefault("GND", []).append(("J_BTN", "S"))


def add_texts(sch):
    sch.text("ESP32 DDM USB Switch \u2014 Carrier Board", 20, 20, size=2.54)
    sch.text("Stage 2: footprints assigned, programming headers added, layout + Gerbers in pcb/.",
             20, 26)
    sch.text("Sockets: female headers, 2x 1x22 per board (2.54 mm). "
             "Boards plug in, removable for flashing.", 20, 32)
    sch.text("HOST native USB (GPIO19/20) goes to the powered hub by cable "
             "\u2014 not on this board.", 125, 130)
    sch.text("UART links: 1 Mbps, 8N1, crossed (HOST TX -> EMU RX, "
             "EMU TX -> HOST RX).", 125, 175)
    sch.text("EMU boards' own USB-C ports go unused \u2014", 290, 95)
    sch.text("PCs plug into J_USBA / J_USBB instead.", 290, 99)
    sch.text("J_PWR is power only (no data). A 5V wall", 290, 190)
    sch.text("adapter here powers the HOST board.", 290, 194)
    sch.text("J_USBA / J_USBB / J_PWR: XUNPU TYPEC-304J-BCP16 (LCSC C2835315), 16P SMD.",
             20, 272)
    sch.text("Footprint: XKB U262-16XN-4BVC11 (as used for this part on the Twisted-Fields Cm4 board).",
             20, 276)
    sch.text("PROG-A / PROG-HOST / PROG-B: 1x06 headers, pin 1 = 3V3 (top), 2 = GND, 3 = TX0, 4 = RX0, 5 = EN, 6 = IO0.",
             20, 266)
    sch.text("PJ324 TRS jack: TIP -> GPIO5, SLEEVE -> GND.", 105, 258)
    sch.text("If the button is wired to RING, move GPIO5 to the RING contact.",
             105, 262)
    sch.text("WARNING: VBUS_A / VBUS_B / VBUS_HOST are three separate 5V rails. "
             "GND is the only shared net. Do NOT order boards until the "
             "jumper-wire bench build is proven on hardware.", 20, 283)


# ------------------------------------------------------------------ assembly
def assemble(sch):
    header = [
        ["version", "20230121"],
        ["generator", '"eeschema"'],
        ["uuid", ROOT_UUID],
        ["paper", '"A3"'],
        ["title_block",
         ["title", '"ESP32 DDM USB Switch - Carrier Board"'],
         ["date", '"2026-12-01"'],
         ["rev", '"0.3 - prog headers horizontal (stage 2 layout)"'],
         ["company", '"okowitz/testing"'],
         ["comment", 1, '"Stage 2: footprints assigned, layout + Gerbers in pcb/"'],
         ["comment", 2, '"Do NOT order until the jumper bench build is proven"']],
    ]
    lib_tree = ["lib_symbols"] + [parse_sexpr(b) for b in sch.lib_blocks]
    sheet_inst = ["sheet_instances", ["path", '"/"', ["page", '"1"']]]
    tree = (["kicad_sch"] + header + [lib_tree] + sch.items +
            [sheet_inst])
    return fmt(tree) + "\n"


def write_project():
    pro = {
        "board": {
            "design_settings": {
                "defaults": {},
                "diff_pair_dimensions": [],
                "rules": {
                    "allow_blind_buried_vias": False,
                    "allow_microvias": False,
                    "max_error": 0.005,
                    "min_clearance": 0.0,
                    "min_copper_edge_clearance": 0.0,
                    "min_hole_clearance": 0.0,
                    "min_hole_to_hole": 0.0,
                    "min_microvia_diameter": 0.0,
                    "min_microvia_drill": 0.0,
                    "min_resolved_spokes": 0,
                    "min_silk_clearance": 0.0,
                    "min_text_height": 0.0,
                    "min_text_thickness": 0.0,
                    "min_through_hole_diameter": 0.0,
                    "min_track_width": 0.0,
                    "min_via_annular_width": 0.0,
                    "min_via_diameter": 0.0,
                    "solder_mask_clearance": 0.0,
                    "solder_mask_min_width": 0.0,
                    "thermal_spoke_width": 0.0,
                    "use_height_for_length_calcs": False,
                },
                "layer_presets": [],
                "viewports": [],
            },
            "layer": {},
            "net_settings": {
                "classes": [{
                    "bus_width": 12, "clearance": 0.2, "diff_pair_gap": 0.25,
                    "diff_pair_via_gap": 0.25, "diff_pair_width": 0.2,
                    "line_style": 0, "microvia_diameter": 0.3,
                    "microvia_drill": 0.15, "name": "Default",
                    "pcb_color": "rgba(0, 0, 0, 0.000)",
                    "schematic_color": "rgba(0, 0, 0, 0.000)",
                    "track_width": 0.25, "via_diameter": 0.8,
                    "via_drill": 0.4, "wire_width": 0.0,
                }],
                "meta": {"version": 1},
                "net_colors": None,
                "netclass_assignments": None,
                "netclass_pattern_assignments": None,
            },
        },
        "boards": [],
        "cvpcb": {"equivalence_files": []},
        "erc": {"erc_exclusions": [], "meta": {"version": 0}, "pin_map": []},
        "libraries": {"pinned_footprint_libs": [], "pinned_symbol_libs": []},
        "meta": {"filename": "esp32-ddm-carrier.kicad_sch", "version": 1},
        "netlist": {"legacy": False},
        "pcbnew": {
            "last_paths": {"gencad": "", "idf": "", "netlist": "",
                           "specctra": "", "step": "", "vrml": ""},
            "page_layout_descr_file": "",
        },
        "schematic": {
            "annotate": {"domain": "whole-schematic", "mode": "append",
                         "sort": True},
            "drawing": {
                "default_line_thickness": 6.0,
                "default_text_size": 50.0,
                "field_names": [],
                "intersheet_refs": {"prefix": "", "suffix": ""},
                "junction_size": "dot",
                "label_size_ratio": 0.375,
                "pin_number_size": 50.0,
                "pin_symbol_size": 25.0,
                "text_offset_ratio": 0.08,
            },
            "legacy_lib_id": False,
            "meta": {"version": 1},
            "net_format_name": "",
            "page_layout_descr_file": "",
            "plot_directory": "",
            "spice_adjust_passive_values": False,
            "spice_current_sheet": "",
            "spice_external_command": "spice",
            "spice_model_current_sheet": "",
            "spice_save_all_currents": False,
            "spice_save_all_dissipations": False,
            "spice_save_all_voltages": False,
        },
        "sheets": [[ROOT_UUID, ""]],
    }
    OUT_PRO.write_text(json.dumps(pro, indent=2) + "\n", encoding="utf-8")


# -------------------------------------------------------------------- checks
def self_check(sch, text):
    forms = parse_all(text)  # the file must be exactly ONE top-level form
    assert len(forms) == 1, "file has %d top-level forms" % len(forms)
    tree = forms[0]
    assert tree[0] == "kicad_sch", "top node is not kicad_sch"
    assert len(tree) > 20, "schematic tree suspiciously small: %d children" % len(tree)
    # every instance lib_id exists in lib_symbols
    lib_ids = set()
    for blk in sch.lib_blocks:
        t = parse_sexpr(blk)
        lib_ids.add(t[1].strip('"'))
    for ref, inst in sch.instances.items():
        assert inst["lib_id"] in lib_ids, (ref, inst["lib_id"])
    # every net pin exists on its symbol
    for net, pins in sch.nets.items():
        assert len(pins) >= 2, (net, pins)
        for ref, pin in pins:
            assert pin in sch.instances[ref]["pins"], (net, ref, pin)
    # every pin of every instance is accounted for (net / no-connect / wire)
    accounted = set()
    for pins in sch.nets.values():
        accounted.update(pins)
    for item in sch.items:
        if isinstance(item, list) and item and item[0] == "no_connect":
            at = item[1]
            x, y = float(at[1]), float(at[2])
            for ref, inst in sch.instances.items():
                for pin, (px, py, _a, _n) in inst["pins"].items():
                    if abs(inst["x"] + px - x) < 0.01 and abs(inst["y"] + py - y) < 0.01:
                        accounted.add((ref, pin))
    for ref, inst in sch.instances.items():
        for pin in inst["pins"]:
            assert (ref, pin) in accounted, ("unaccounted pin", ref, pin)
    # UUIDs unique
    uuids = re.findall(r'\(uuid\s+([0-9a-f-]{36})\)', text)
    assert len(uuids) == len(set(uuids)), "duplicate UUID"
    assert len(uuids) > 100, "too few UUIDs: %d" % len(uuids)
    return len(uuids)


def main():
    sch = build()
    wire_nets(sch)
    wire_local(sch)
    add_texts(sch)
    text = assemble(sch)
    n_uuid = self_check(sch, text)
    OUT_SCH.write_text(text, encoding="utf-8")
    write_project()
    print("wrote %s (%d bytes, %d UUIDs)" % (OUT_SCH, OUT_SCH.stat().st_size, n_uuid))
    print("wrote %s (%d bytes)" % (OUT_PRO, OUT_PRO.stat().st_size))
    print("nets:")
    for net in sorted(sch.nets):
        print("  %-10s %s" % (net, ", ".join("%s:%s" % p for p in sch.nets[net])))


if __name__ == "__main__":
    main()
