/*
 * switch.h — active-side state, switching, button, hotkey, status LEDs.
 *
 * Switching: button on GPIO5 (active low, internal pull-up) or a
 * single press of Pause/Break in the keyboard stream. On every switch
 * the old side gets a release-all frame first so no key can stick.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SWITCH_BUTTON_GPIO 5
#define SWITCH_LED_A_GPIO 10 /* PC1 (EMU-A) active */
#define SWITCH_LED_B_GPIO 11 /* PC2 (EMU-B) active */

void switch_init(void);

/* 0 = EMU-A / PC1, 1 = EMU-B / PC2. */
uint8_t switch_get_active(void);

/* Perform a switch to the other side. Safe to call from any task. */
void switch_side(void);

/*
 * Feed the current Pause/Break key state from every keyboard report.
 * Returns true when a Pause press should switch (and the caller should
 * NOT forward that report). Pause is almost never hit by accident, so
 * one press is enough — no double-tap. Some keyboards report Pause
 * press-only with no clean key-up, so the check re-arms on time as
 * well as on release: a Pause report more than 500 ms after the last
 * switch counts as a new press even if the key never left the report.
 */
bool switch_check_pause(bool pressed);
