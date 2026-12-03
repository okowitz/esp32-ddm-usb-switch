/*
 * test_descriptors.h — canned HID report descriptors shared by the
 * native test suites. Byte sequences follow the HID spec's item
 * encoding (prefix byte: size | type | tag) and match what real
 * keyboards / mice report; the boot-keyboard one is the standard
 * TinyUSB TUD_HID_REPORT_DESC_KEYBOARD() layout.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* Standard 8-byte boot keyboard report, no report ID. */
static const uint8_t desc_boot_keyboard[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x06, /* Usage (Keyboard) */
    0xA1, 0x01, /* Collection (Application) */
    0x05, 0x07, /* Usage Page (Key Codes) */
    0x19, 0xE0, /* Usage Minimum (224) */
    0x29, 0xE7, /* Usage Maximum (231) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x75, 0x01, /* Report Size (1) */
    0x95, 0x08, /* Report Count (8) */
    0x81, 0x02, /* Input (Data, Variable, Absolute) — modifiers */
    0x95, 0x01, /* Report Count (1) */
    0x75, 0x08, /* Report Size (8) */
    0x81, 0x03, /* Input (Constant) — reserved */
    0x95, 0x05, /* Report Count (5) */
    0x75, 0x01, /* Report Size (1) */
    0x05, 0x08, /* Usage Page (LEDs) */
    0x19, 0x01, /* Usage Minimum (1) */
    0x29, 0x05, /* Usage Maximum (5) */
    0x91, 0x02, /* Output (Data, Variable, Absolute) — LEDs */
    0x95, 0x01, /* Report Count (1) */
    0x75, 0x03, /* Report Size (3) */
    0x91, 0x03, /* Output (Constant) — padding */
    0x95, 0x06, /* Report Count (6) */
    0x75, 0x08, /* Report Size (8) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x65, /* Logical Maximum (101) */
    0x05, 0x07, /* Usage Page (Key Codes) */
    0x19, 0x00, /* Usage Minimum (0) */
    0x29, 0x65, /* Usage Maximum (101) */
    0x81, 0x00, /* Input (Data, Array) — keys */
    0xC0, /* End Collection */
};

/* Mouse: 5 buttons, 16-bit signed X/Y, 8-bit wheel. No report ID.
 * Layout: buttons bits 0-4, pad 5-7, X bits 8-23, Y bits 24-39,
 * wheel bits 40-47. */
static const uint8_t desc_mouse_16bit[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x02, /* Usage (Mouse) */
    0xA1, 0x01, /* Collection (Application) */
    0x09, 0x01, /* Usage (Pointer) */
    0xA1, 0x00, /* Collection (Physical) */
    0x05, 0x09, /* Usage Page (Button) */
    0x19, 0x01, /* Usage Minimum (1) */
    0x29, 0x05, /* Usage Maximum (5) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x95, 0x05, /* Report Count (5) */
    0x75, 0x01, /* Report Size (1) */
    0x81, 0x02, /* Input (Data, Variable, Absolute) — buttons */
    0x95, 0x01, /* Report Count (1) */
    0x75, 0x03, /* Report Size (3) */
    0x81, 0x03, /* Input (Constant) — padding */
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x30, /* Usage (X) */
    0x09, 0x31, /* Usage (Y) */
    0x16, 0x00, 0x80, /* Logical Minimum (-32768) */
    0x26, 0xFF, 0x7F, /* Logical Maximum (32767) */
    0x75, 0x10, /* Report Size (16) */
    0x95, 0x02, /* Report Count (2) */
    0x81, 0x06, /* Input (Data, Variable, Relative) — X, Y */
    0x09, 0x38, /* Usage (Wheel) */
    0x15, 0x81, /* Logical Minimum (-127) */
    0x25, 0x7F, /* Logical Maximum (127) */
    0x75, 0x08, /* Report Size (8) */
    0x95, 0x01, /* Report Count (1) */
    0x81, 0x06, /* Input (Data, Variable, Relative) — wheel */
    0xC0, /* End Collection */
    0xC0, /* End Collection */
};

/* Mouse: 5 buttons, 12-bit signed X/Y, 8-bit wheel. No report ID.
 * Layout: buttons bits 0-4, pad 5-7, X bits 8-19, Y bits 20-31,
 * wheel bits 32-39. */
static const uint8_t desc_mouse_12bit[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x02, /* Usage (Mouse) */
    0xA1, 0x01, /* Collection (Application) */
    0x09, 0x01, /* Usage (Pointer) */
    0xA1, 0x00, /* Collection (Physical) */
    0x05, 0x09, /* Usage Page (Button) */
    0x19, 0x01, /* Usage Minimum (1) */
    0x29, 0x05, /* Usage Maximum (5) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x95, 0x05, /* Report Count (5) */
    0x75, 0x01, /* Report Size (1) */
    0x81, 0x02, /* Input (Data, Variable, Absolute) — buttons */
    0x95, 0x01, /* Report Count (1) */
    0x75, 0x03, /* Report Size (3) */
    0x81, 0x03, /* Input (Constant) — padding */
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x30, /* Usage (X) */
    0x09, 0x31, /* Usage (Y) */
    0x16, 0x00, 0xF8, /* Logical Minimum (-2048) */
    0x26, 0xFF, 0x07, /* Logical Maximum (2047) */
    0x75, 0x0C, /* Report Size (12) */
    0x95, 0x02, /* Report Count (2) */
    0x81, 0x06, /* Input (Data, Variable, Relative) — X, Y */
    0x09, 0x38, /* Usage (Wheel) */
    0x15, 0x81, /* Logical Minimum (-127) */
    0x25, 0x7F, /* Logical Maximum (127) */
    0x75, 0x08, /* Report Size (8) */
    0x95, 0x01, /* Report Count (1) */
    0x81, 0x06, /* Input (Data, Variable, Relative) — wheel */
    0xC0, /* End Collection */
    0xC0, /* End Collection */
};

/* Consumer control, array form: two 16-bit usage values per report.
 * The form most commercial keyboards send. */
static const uint8_t desc_consumer_array[] = {
    0x05, 0x0C, /* Usage Page (Consumer) */
    0x09, 0x01, /* Usage (Consumer Control) */
    0xA1, 0x01, /* Collection (Application) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x26, 0xFF, 0x03, /* Logical Maximum (1023) */
    0x75, 0x10, /* Report Size (16) */
    0x95, 0x02, /* Report Count (2) */
    0x81, 0x00, /* Input (Data, Array, Absolute) */
    0xC0, /* End Collection */
};

/* Consumer control, bitmap form: one bit per usage, in the frame.h
 * bit order (Mute, Vol Up, Vol Down, Play/Pause, Stop, Next, Prev).
 * Matches the emulator's own consumer descriptor. */
static const uint8_t desc_consumer_bitmap[] = {
    0x05, 0x0C, /* Usage Page (Consumer) */
    0x09, 0x01, /* Usage (Consumer Control) */
    0xA1, 0x01, /* Collection (Application) */
    0x09, 0xE2, /* Usage (Mute) */
    0x09, 0xE9, /* Usage (Volume Increment) */
    0x09, 0xEA, /* Usage (Volume Decrement) */
    0x09, 0xCD, /* Usage (Play/Pause) */
    0x09, 0xB7, /* Usage (Stop) */
    0x09, 0xB5, /* Usage (Scan Next Track) */
    0x09, 0xB6, /* Usage (Scan Previous Track) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x75, 0x01, /* Report Size (1) */
    0x95, 0x10, /* Report Count (16) */
    0x81, 0x02, /* Input (Data, Variable, Absolute) */
    0xC0, /* End Collection */
};

/* Mouse with a Report ID byte (ID 3) before the first field. */
static const uint8_t desc_mouse_report_id[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x02, /* Usage (Mouse) */
    0xA1, 0x01, /* Collection (Application) */
    0x85, 0x03, /* Report ID (3) */
    0x09, 0x01, /* Usage (Pointer) */
    0xA1, 0x00, /* Collection (Physical) */
    0x05, 0x09, /* Usage Page (Button) */
    0x19, 0x01, /* Usage Minimum (1) */
    0x29, 0x03, /* Usage Maximum (3) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x95, 0x03, /* Report Count (3) */
    0x75, 0x01, /* Report Size (1) */
    0x81, 0x02, /* Input (Data, Variable, Absolute) — buttons */
    0x95, 0x01, /* Report Count (1) */
    0x75, 0x05, /* Report Size (5) */
    0x81, 0x03, /* Input (Constant) — padding */
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x30, /* Usage (X) */
    0x09, 0x31, /* Usage (Y) */
    0x15, 0x81, /* Logical Minimum (-127) */
    0x25, 0x7F, /* Logical Maximum (127) */
    0x75, 0x08, /* Report Size (8) */
    0x95, 0x02, /* Report Count (2) */
    0x81, 0x06, /* Input (Data, Variable, Relative) — X, Y */
    0xC0, /* End Collection */
    0xC0, /* End Collection */
};

/*
 * Real-device fixtures, captured Dec 3, 2026 from Jason's Linux PC
 * with usbhid-dump (~/workspace/user/files/hid-captures.txt).
 * These are the exact descriptors the HOST firmware will see on the
 * bench — the parser and converters are proven against his actual
 * hardware, not just canned descriptors.
 */

/* Corsair Vengeance K70R keyboard (1b1c:1b09), interface 0: the boot
 * keyboard. Standard 8-byte report (modifiers, reserved, 6 key
 * codes), 1-byte LED output. No report ID. */
static const uint8_t desc_k70_boot[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x75, 0x08,
    0x95, 0x01, 0x81, 0x01, 0x05, 0x07, 0x19, 0x00, 0x2A, 0xFF, 0x00, 0x15,
    0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0x05, 0x08,
    0x19, 0x01, 0x29, 0x03, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x91, 0x02,
    0x95, 0x05, 0x91, 0x01, 0xC0,
};

/* Corsair Vengeance K70R keyboard (1b1c:1b09), interface 1: consumer
 * (media keys). Array form: two 16-bit usage values per 4-byte
 * report. No report ID. */
static const uint8_t desc_k70_consumer[] = {
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x05, 0x0C, 0x19, 0x00, 0x2A, 0xFF,
    0x0F, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x00,
    0xC0,
};

/* Corsair Vengeance K70R keyboard (1b1c:1b09), interface 2: the NKRO
 * bitmap keyboard. 8 modifier bits + 112 key bits = 15-byte reports.
 * The HOST firmware deliberately ignores this interface (see
 * hid_devices.c: only boot-protocol keyboards are claimed), so there
 * is no converter test for it — the parse test below only pins down
 * that it is recognised as a keyboard with no report ID. */
static const uint8_t desc_k70_nkro[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x19, 0x00,
    0x29, 0x6F, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x70, 0x81, 0x02,
    0xC0,
};

/* Clearly Superior Technologies CST Laser Trackball (5332:1400),
 * interface 0: 5 buttons, 8-bit signed X/Y/wheel. Layout: buttons
 * bits 0-4, pad 5-7, X bits 8-15, Y bits 16-23, wheel bits 24-31.
 * 4-byte reports, no report ID. */
static const uint8_t desc_cst_trackball[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x95, 0x05, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x03, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0,
};
