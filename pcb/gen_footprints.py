#!/usr/bin/env python3
"""Generate the project-local footprint library esp32-ddm-carrier.pretty.

Sources (verified Dec 1, 2026):
- DevKitC1_Socket_2x22: Espressif ESP32-S3-DevKitC-1 docs (user guide v1.1 +
  official DXF): board 25.40 x 62.74 mm; J1/J3 are 1x22, 2.54 mm pitch,
  22.86 mm row spacing, 1.27 mm from pin centres to the board edge.
  J1 = left header, J3 = right, pin 1 at the antenna (top) end, pin 22 at
  the USB end. Socket pads: 1.0 mm drill, 1.6 mm round (female headers).
  1.6 mm (not 1.8) so 0.25 mm traces fit between adjacent pads with
  0.2 mm clearance to spare.
- PJ324_5Pin: SOFNG PJ-324M datasheet (L17.70 x W11.50 x H6.30 mm, 5-pin
  DIP, lateral entry). Pin geometry from the "CIRCUIT BOARD SIZE (Vertical
  view)" drawing: plug enters from the right; pin 1 (sleeve) nearest the
  entry, pin 4 (tip) deepest, pin 5 (ring) middle. T/R assignment is
  INFERRED from the drawing (the datasheet does not label the contacts) -
  verify with a multimeter on the real jack before soldering.
  Pins 2/3 are the tip/ring switch (normal) contacts, unconnected here.
- ProgHeader_1x06_Horizontal: 1x06, 2.54 mm, pins 1..6 left to right
  (1=3V3, 2=GND, 3=TX0, 4=RX0, 5=EN, 6=IO0) - same part as the standard
  PinHeader_1x06_P2.54mm_Vertical, laid flat so it fits the top edge strip.
- MountingHole_3.2mm: plain NPTH M3 hole.
"""
import os
from kicad_sexpr import (fmt, new_uuid, num, prop, fp_line, fp_rect,
                         text_effects)

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.path.join(HERE, "esp32-ddm-carrier.pretty")


def footprint(name, descr, tags, items, layer="F.Cu"):
    fp = ["footprint", '"%s"' % name,
          ["version", "20230121"],
          ["generator", '"pcbnew"'],
          ["generator_version", '"7.0"'],
          ["layer", '"%s"' % layer],
          ["descr", '"%s"' % descr],
          ["tags", '"%s"' % tags],
          prop("Reference", "REF**", 0, -5, "F.SilkS"),
          prop("Value", name, 0, 5, "F.Fab"),
          prop("Footprint", "", 0, 0, "F.Fab", hide=True),
          prop("Datasheet", "", 0, 0, "F.Fab", hide=True),
          ]
    fp += items
    return fp


def th_pad(number, x, y, shape="circle", size=1.6, drill=1.0):
    layers = ["F.Cu", "B.Cu", "*.Mask"]
    return ["pad", '"%s"' % number, "thru_hole", shape,
            ["at", num(x), num(y)], ["size", num(size), num(size)],
            ["drill", num(drill)], ["layers"] + ['"%s"' % l for l in layers],
            ["uuid", new_uuid()]]


def th_pad_oval(number, x, y, sx, sy, drill=1.0):
    return ["pad", '"%s"' % number, "thru_hole", "oval",
            ["at", num(x), num(y)], ["size", num(sx), num(sy)],
            ["drill", num(drill)],
            ["layers", '"F.Cu"', '"B.Cu"', '"*.Mask"'],
            ["uuid", new_uuid()]]


def devkit_socket():
    """2x22 female-header sockets for one ESP32-S3-DevKitC-1.
    Origin = socket centre. J1 left (x=-11.43), J3 right (x=+11.43),
    pin 1 at top (y=-26.67), pin 22 at bottom (y=+26.67)."""
    items = []
    # Fab outline = the DevKit board itself (25.40 x 62.74)
    items += fp_rect(-12.7, -31.37, 12.7, 31.37, "F.Fab", 0.1)
    # Courtyard a little larger
    items += fp_rect(-13.2, -31.87, 13.2, 31.87, "F.CrtYd", 0.05)
    # Silkscreen: board outline (J1-1 has a square pad as the pin-1 marker)
    items += fp_rect(-12.7, -31.37, 12.7, 31.37, "F.SilkS", 0.12)
    for k in range(1, 23):
        y = -26.67 + (k - 1) * 2.54
        items.append(th_pad("J1-%d" % k, -11.43, y,
                            shape="rect" if k == 1 else "circle"))
        items.append(th_pad("J3-%d" % k, 11.43, y))
    return footprint("DevKitC1_Socket_2x22",
                     "Socket for ESP32-S3-DevKitC-1: 2x 1x22 female headers, "
                     "2.54 mm pitch, 22.86 mm row spacing",
                     "ESP32-S3 DevKitC-1 socket 2x22", items)

def pj324():
    """SOFNG PJ-324M 3.5 mm TRS jack, 5-pin DIP, lateral entry.
    Footprint is authored with the plug entry facing DOWN (+y), so it can
    sit unrotated on the carrier's bottom edge. Origin = pin 4 (tip)
    x-position on the plug centreline; plug enters from below.
    Drawing coords, rotated 90 deg from the datasheet (entry was +x):
      pin 4 (T)  (4,    0)    pin 5 (R)  (4,    7.4)
      pin 1 (S)  (0,   11.4)   pin 3 (TN) (-2.5, 3.4)
      pin 2 (RN) (-5.2, 1.4)
    Body outline: x -7..+4.5, y 0..13 (11.5 mm wide, 13 mm long).
    NOTE: T/R assignment inferred (see module docstring) - verify on the
    real jack with a multimeter before soldering; TN/RN are unconnected."""
    items = []
    items += fp_rect(-7, 0, 4.5, 13, "F.Fab", 0.1)
    items += fp_rect(-7.5, -0.5, 5, 13.5, "F.CrtYd", 0.05)
    items += fp_rect(-7, 0, 4.5, 13, "F.SilkS", 0.12)
    # plug opening (bottom side) marked on silkscreen
    items.append(fp_line(-7, 13, 4.5, 13, "F.SilkS", 0.12))
    pads = [("T", 4, 0, 1.6, 1.2), ("R", 4, 7.4, 1.6, 1.2),
            ("S", 0, 11.4, 1.6, 1.2), ("TN", -2.5, 3.4, 1.2, 1.6),
            ("RN", -5.2, 1.4, 1.2, 1.6)]
    for name, x, y, sx, sy in pads:
        items.append(th_pad_oval(name, x, y, sx, sy, drill=1.0))
    return footprint("PJ324_5Pin",
                     "3.5 mm TRS jack, SOFNG PJ-324M, 5-pin DIP, entry down",
                     "PJ324 audio jack 3.5mm", items)


def prog_header():
    """1x06 programming header, laid flat (pins 1..6 left to right).
    Same part as PinHeader_1x06_P2.54mm_Vertical, horizontal orientation.
    Pin 1 (3V3) is square."""
    items = []
    items += fp_rect(-7.2, -1.27, 7.2, 1.27, "F.Fab", 0.1)
    items += fp_rect(-7.7, -1.77, 7.7, 1.77, "F.CrtYd", 0.05)
    items += fp_rect(-7.2, -1.27, 7.2, 1.27, "F.SilkS", 0.12)
    for k in range(1, 7):
        x = -6.35 + (k - 1) * 2.54
        items.append(th_pad(str(k), x, 0,
                            shape="rect" if k == 1 else "circle",
                            size=1.7, drill=1.0))
    return footprint("ProgHeader_1x06_Horizontal",
                     "Programming header 1x06, 2.54 mm, horizontal "
                     "(1=3V3 2=GND 3=TX0 4=RX0 5=EN 6=IO0)",
                     "programming header 1x06", items)


def mounting_hole():
    items = []
    items.append(["pad", '""', "np_thru_hole", "circle",
                  ["at", "0", "0"], ["size", "3.2", "3.2"],
                  ["drill", "3.2"],
                  ["layers", '"*.Cu"', '"*.Mask"'],
                  ["uuid", new_uuid()]])
    items += fp_rect(-3.2, -3.2, 3.2, 3.2, "F.CrtYd", 0.05)
    return footprint("MountingHole_3.2mm", "Mounting hole, M3, NPTH",
                     "mounting hole M3", items)


def main():
    os.makedirs(LIB, exist_ok=True)
    for fp in (devkit_socket(), pj324(), prog_header(), mounting_hole()):
        name = fp[1].strip('"')
        path = os.path.join(LIB, name + ".kicad_mod")
        with open(path, "w") as f:
            f.write(fmt(fp) + "\n")
        print("wrote", path)
    # sanity: every pad name unique per footprint
    from kicad_sexpr import parse_sexpr
    for fn in sorted(os.listdir(LIB)):
        fp = parse_sexpr(open(os.path.join(LIB, fn)).read())
        pads = [c for c in fp[1:] if isinstance(c, list) and c[0] == "pad"]
        names = [p[1].strip('"') for p in pads]
        assert len(names) == len(set(names)), (fn, names)
        print(fn, "pads:", names)


if __name__ == "__main__":
    main()
