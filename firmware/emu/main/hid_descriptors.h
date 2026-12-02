/*
 * hid_descriptors.h — USB descriptors for the emulator's composite HID device.
 *
 * Three HID interfaces, no report IDs anywhere:
 *   interface 0 — boot-protocol keyboard (8-byte report)
 *   interface 1 — mouse, report protocol (5-byte report with pan)
 *   interface 2 — consumer control, media keys (2-byte bitmap)
 */
#pragma once

#include <stdint.h>

enum {
    ITF_KEYBOARD = 0,
    ITF_MOUSE,
    ITF_CONSUMER,
    ITF_COUNT,
};

#define EP_KEYBOARD_IN 0x81
#define EP_MOUSE_IN 0x82
#define EP_CONSUMER_IN 0x83

/* Full configuration descriptor (config + 3x HID + 3x endpoint). */
extern const uint8_t hid_config_desc[];
extern const uint16_t hid_config_desc_len;
