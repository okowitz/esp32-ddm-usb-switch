/*
 * emu_mouse.c — mouse-report folding for the emulator. See emu_mouse.h.
 * Moved out of emu_main.c unchanged (Dec 3, 2026) so the folding logic
 * can be tested on the development machine.
 */
#include "emu_mouse.h"

static int8_t clamp127(int16_t v)
{
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return (int8_t)v;
}

void emu_mouse_fold(uint8_t pending[5], const uint8_t incoming[5])
{
    int16_t dx = (int16_t)(int8_t)pending[1] + (int16_t)(int8_t)incoming[1];
    int16_t dy = (int16_t)(int8_t)pending[2] + (int16_t)(int8_t)incoming[2];
    int16_t wh = (int16_t)(int8_t)pending[3] + (int16_t)(int8_t)incoming[3];
    int16_t pn = (int16_t)(int8_t)pending[4] + (int16_t)(int8_t)incoming[4];
    pending[0] = incoming[0];
    pending[1] = (uint8_t)clamp127(dx);
    pending[2] = (uint8_t)clamp127(dy);
    pending[3] = (uint8_t)clamp127(wh);
    pending[4] = (uint8_t)clamp127(pn);
}
