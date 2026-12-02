#!/usr/bin/env python3
"""Fill the GND zone in esp32-ddm-carrier.kicad_pcb with KiCad's own
zone filler and save the board.

Why this exists: kicad-cli never fills zones (neither DRC nor Gerber
export recompute them) -- it only plots the fill stored in the file.
So after (re)generating the board with gen_pcb.py, run this script
before DRC / Gerber export, or the ground pour will be missing and
every GND pad will read as unconnected.

Requires the system pcbnew module (KiCad 8.0.9).
"""
import pcbnew

PATH = "/home/hatch/workspace/github-push/esp32-ddm-usb-switch/pcb/esp32-ddm-carrier.kicad_pcb"

board = pcbnew.LoadBoard(PATH)
filler = pcbnew.ZONE_FILLER(board)
assert filler.Fill(board.Zones()), "zone fill failed"
board.Save(PATH)
print("zone filled and saved")
