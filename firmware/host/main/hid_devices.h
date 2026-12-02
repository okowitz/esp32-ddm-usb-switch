/*
 * hid_devices.h — attached HID devices (host side).
 *
 * Owns the table of claimed HID interfaces (one entry per USB interface:
 * the real keyboard's boot interface, the mouse interface, and the
 * consumer/media-key interface), the driver/interface event callbacks,
 * and the keyboard LED state (one byte per side, restored on switch).
 */
#pragma once

#include <stdint.h>

#include "usb/hid_host.h"
#include "usb/usb_host.h"

/* HID driver event callback (registered with hid_host_install). */
void hid_host_device_event(hid_host_device_handle_t hid_device_handle,
                           const hid_host_driver_event_t event, void *arg);

/* Create the device-table mutex and the LED worker task. Call once from
 * app_main before switch_init() / hid_host_install(). */
void hid_devices_init(void);

/* Send the remembered LED state for `side` to the real keyboard. */
void hid_apply_led(uint8_t side);

/*
 * Record LED state received from an emulator for `side` (0 = EMU-A,
 * 1 = EMU-B). Applies it to the real keyboard immediately if that side
 * is currently active. The actual USB control transfer runs on a worker
 * task, so this never blocks the caller.
 */
void hid_note_led(uint8_t side, uint8_t led);
