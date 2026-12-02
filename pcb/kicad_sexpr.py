#!/usr/bin/env python3
"""Minimal S-expression helpers for KiCad 7 files (shared by gen_footprints.py
and gen_pcb.py). Coordinates are millimetres, formatted to 3 decimals."""

import uuid


def new_uuid():
    return str(uuid.uuid4())


def num(v):
    """Format a float the way KiCad does (shortest round-trip)."""
    if isinstance(v, int):
        return str(v)
    s = ("%.3f" % v).rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def fmt(node, ind=0):
    """Render a nested list as KiCad S-expression text."""
    pad = "  " * ind
    if isinstance(node, str):
        return node
    if not node:
        return pad + "()"
    head = node[0]
    if all(not isinstance(c, list) for c in node[1:]):
        return pad + "(" + " ".join(str(c) for c in node) + ")"
    lines = [pad + "(" + str(head)]
    for c in node[1:]:
        if isinstance(c, list):
            lines.append(fmt(c, ind + 1))
        else:
            lines[-1] += " " + str(c)
    lines[-1] += ")"
    return "\n".join(lines)


def tokenize(s):
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace():
            i += 1
        elif c == "(":
            out.append("(")
            i += 1
        elif c == ")":
            out.append(")")
            i += 1
        elif c == '"':
            j = s.index('"', i + 1)
            out.append(s[i:j + 1])
            i = j + 1
        else:
            j = i
            while j < n and not s[j].isspace() and s[j] not in "()":
                j += 1
            out.append(s[i:j])
            i = j
    return out


def parse_all(s):
    toks = tokenize(s)
    pos = [0]

    def parse():
        t = toks[pos[0]]
        pos[0] += 1
        if t == "(":
            node = []
            while toks[pos[0]] != ")":
                node.append(parse())
            pos[0] += 1
            return node
        return t

    nodes = []
    while pos[0] < len(toks):
        nodes.append(parse())
    return nodes


def parse_sexpr(s):
    return parse_all(s)[0]


def find_all(node, key):
    """All direct children of node whose head is key."""
    return [c for c in node[1:] if isinstance(c, list) and c and c[0] == key]


def child(node, key, default=None):
    for c in node[1:]:
        if isinstance(c, list) and c and c[0] == key:
            return c
    return default


def text_effects(size=1.0, thickness=0.15):
    return ["effects", ["font", ["size", num(size), num(size)],
                        ["thickness", num(thickness)]]]


def prop(name, value, x, y, layer="F.SilkS", size=1.0, hide=False):
    eff = text_effects(size)
    if hide:
        eff.append("hide")
    return ["property", '"%s"' % name, '"%s"' % value,
            ["at", num(x), num(y), "0"], ["layer", '"%s"' % layer],
            ["uuid", new_uuid()], eff]


def fp_line(x1, y1, x2, y2, layer, width=0.1):
    return ["fp_line", ["start", num(x1), num(y1)], ["end", num(x2), num(y2)],
            ["stroke", ["width", num(width)], ["type", "solid"]],
            ["layer", '"%s"' % layer], ["uuid", new_uuid()]]


def fp_rect(x1, y1, x2, y2, layer, width=0.1):
    return [fp_line(x1, y1, x2, y1, layer, width),
            fp_line(x2, y1, x2, y2, layer, width),
            fp_line(x2, y2, x1, y2, layer, width),
            fp_line(x1, y2, x1, y1, layer, width)]
