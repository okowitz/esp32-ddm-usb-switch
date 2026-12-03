/*
 * emu_mouse.h — pure mouse-report folding for the emulator.
 *
 * No ESP-IDF, FreeRTOS or USB-stack dependencies: plain C over byte
 * buffers, so the exact code the emulator firmware runs can be
 * unit-tested on the development machine (see tests/ at the repo
 * root) — the same split as hid_parse.{h,c} on the HOST side.
 *
 * The emulator holds one pending 5-byte mouse report per PC
 * ([buttons, dx, dy, wheel, pan]). When a new mouse frame arrives
 * while the previous report has not gone out yet, the new deltas are
 * folded into the pending report instead of replacing it, so no
 * movement is lost to a busy endpoint.
 */
#pragma once

#include <stdint.h>

/*
 * Fold `incoming` into `pending`: buttons take the newest state
 * (a release in the new report clears a button held in the pending
 * one); X/Y/wheel/pan deltas are summed with a widened (16-bit)
 * accumulator and clamped to [-127, 127], so repeated folding in one
 * direction can never wrap around.
 */
void emu_mouse_fold(uint8_t pending[5], const uint8_t incoming[5]);
