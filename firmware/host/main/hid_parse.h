/*
 * hid_parse.h — pure HID report-descriptor parsing and report conversion.
 *
 * No ESP-IDF, FreeRTOS or USB-stack dependencies: plain C over byte
 * buffers, so the exact code the HOST firmware runs can be unit-tested
 * on the development machine (see tests/ at the repo root).
 *
 * Covers the audit fixes from Dec 2, 2026:
 *  - descriptor-driven mouse axes (12- and 16-bit deltas normalised to
 *    the emulator's 8-bit fields, clamped to [-127, 127])
 *  - consumer (media-key) reports mapped by usage value into the
 *    emulator's positional bitmap — raw bytes are never forwarded
 *  - Pause/Break stripped from forwarded keyboard reports
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* HID Keyboard usage for Pause/Break (the hotkey), 0x48. */
#define HID_KEY_PAUSE_BREAK 0x48

/* HID Keyboard usages for the lock keys (page 0x07). */
#define HID_KEY_CAPS_LOCK 0x39
#define HID_KEY_NUM_LOCK 0x53
#define HID_KEY_SCROLL_LOCK 0x47

/*
 * Parsed input-report layout of one HID interface. Bit offsets are
 * relative to the report payload (after any report-ID byte is stripped).
 * -1 = field absent.
 *
 * Mouse fields come from the interface's report descriptor: X/Y/Wheel/AC
 * Pan bit offsets and sizes, so 12- and 16-bit deltas can be normalised
 * to the emulator's 8-bit fields instead of being copied blindly.
 * Consumer fields cover both report styles: an array of usage values
 * (most commercial keyboards) or a positional bitmap.
 */
typedef struct {
    int16_t btn_off; /* bit offset of the button bitmap */
    uint8_t btn_count; /* number of button bits */
    int16_t x_off, y_off, w_off, pan_off;
    uint8_t x_size, y_size, w_size, pan_size;
    bool x_signed, y_signed, w_signed, pan_signed;
    bool cons_array; /* report holds usage values, not a bitmap */
    uint8_t cons_array_size; /* bits per usage value (8 or 16) */
    uint8_t cons_array_count; /* usage values per report */
    uint16_t cons_array_off; /* bit offset of the first usage value */
    bool cons_bitmap; /* positional bitmap form present */
    int16_t cons_bit_off[7]; /* bitmap bit offset per known usage */
    /*
     * Keyboard key field (page 0x07, Variable inputs only). A boot
     * keyboard has no key bitmap — its keys arrive as an 8-byte array
     * report, and only the modifiers are recorded here. An NKRO
     * keyboard reports its keys as a bitmap: kbd_bitmap is true and
     * the bits run from kbd_off, one bit per usage starting at
     * kbd_first_usage (0x00 on the K70R: 112 bits, usages 0x00-0x6F).
     */
    bool kbd_bitmap;
    int16_t kbd_off; /* bit offset of the first key bit, -1 if none */
    uint16_t kbd_count; /* number of key bits in the bitmap */
    uint8_t kbd_first_usage; /* usage value of the first key bit */
    int16_t kbd_mod_off; /* bit offset of the 8 modifier bits */
} hid_layout_t;

/* Set a layout to "nothing parsed" (-1 offsets, zero counts). */
void hid_layout_init(hid_layout_t *lay);

/* Index of a consumer usage in the emulator bitmap's bit order, or -1.
 * Bit order (see frame.h): Mute 0xE2, Vol Up 0xE9, Vol Down 0xEA,
 * Play/Pause 0xCD, Stop 0xB7, Next 0xB5, Prev 0xB6. */
int hid_consumer_bit_index(uint16_t usage);

/* Walk a HID report descriptor's items. Returns true if a single Usage
 * item with the given (page, usage) exists. (Usage Min/Max ranges are
 * ignored: the collection-level usages we need — Keyboard, Mouse,
 * Consumer Control — are plain Usage items.) */
bool hid_desc_has_usage(const uint8_t *desc, size_t len, uint16_t page,
                        uint16_t usage);

/* True if the descriptor contains a Report ID global item. */
bool hid_desc_has_report_id(const uint8_t *desc, size_t len);

/*
 * Parse an interface's report descriptor into a hid_layout_t: bit offset
 * and size of each mouse axis, and the consumer report's form (array of
 * usage values vs positional bitmap) with its field offsets.
 * Local usages apply to the next Main item only; Push/Pop are not used by
 * any real keyboard/mouse descriptor seen and are ignored.
 */
void hid_parse_report_layout(const uint8_t *desc, size_t len,
                             hid_layout_t *lay);

/* Read `size` bits at bit offset `off` (LSB-first packing). */
uint32_t hid_get_bits(const uint8_t *rep, size_t len, uint16_t off,
                      uint8_t size);

/* As hid_get_bits, with sign extension when `is_signed` is true. */
int32_t hid_get_signed_bits(const uint8_t *rep, size_t len, uint16_t off,
                            uint8_t size, bool is_signed);

/* Clamp to the emulator's 8-bit axis range [-127, 127]. */
int8_t hid_clamp127(int32_t v);

/*
 * Convert an 8-byte boot keyboard report into the form forwarded to the
 * emulator: Pause/Break is stripped from the report (0 = empty slot).
 * Sets *pause_pressed when Pause was present. Caller decides whether
 * that means switching sides. `fwd` is left untouched when len < 8.
 */
void hid_kbd_convert(const uint8_t *rep, size_t len, uint8_t fwd[8],
                     bool *pause_pressed);

/*
 * True when an 8-byte boot-format keyboard report has a lock key
 * (Caps Lock, Num Lock or Scroll Lock) in one of its six key slots
 * (bytes 2-7). The HOST uses this to mirror lock-key reports to both
 * emulators, so both PCs keep the same lock state. Runs on the
 * converted report, after Pause has been stripped.
 */
bool hid_report_has_lock_key(const uint8_t rep[8]);

/*
 * Convert an NKRO bitmap keyboard report into the emulator's 8-byte
 * boot-format report: modifiers copied, pressed usages collected in
 * ascending usage order into the six key slots. Pause/Break sets
 * *pause_pressed and is stripped, exactly as in hid_kbd_convert. More
 * than six simultaneous keys yields ErrorRollOver (0x01 in all six
 * slots), the standard HID behaviour; usage 0x00 (NoEvent) is skipped.
 * Requires a layout with kbd_bitmap set (see hid_parse_report_layout);
 * with any other layout `out` is left untouched. The layout's
 * kbd_first_usage is the usage value of the bitmap's first bit.
 */
void hid_nkro_convert(const uint8_t *rep, size_t len,
                      const hid_layout_t *lay, uint8_t out[8],
                      bool *pause_pressed);

/*
 * Normalise a mouse report to the emulator's fixed 5-byte report:
 * buttons, dx, dy, wheel, AC Pan. Axes are read at the bit offsets the
 * mouse's own descriptor declares (12- and 16-bit deltas included) and
 * clamped to [-127, 127]. With no usable layout parsed, falls back to a
 * plain 5-byte copy. `out` is left untouched when len < 1.
 */
void hid_mouse_convert(const uint8_t *rep, size_t len,
                       const hid_layout_t *lay, uint8_t out[5]);

/*
 * Map a consumer (media-key) report into the emulator's 16-bit
 * positional bitmap (bit0 Mute, bit1 Vol Up, bit2 Vol Down,
 * bit3 Play/Pause, bit4 Stop, bit5 Next, bit6 Prev). Array form and
 * bitmap form are both handled from the parsed layout; with no layout,
 * assumes the common array form — one 16-bit usage value at the start
 * of the report. An all-zero report maps to 0x0000 (key release).
 */
uint16_t hid_consumer_convert(const uint8_t *rep, size_t len,
                              const hid_layout_t *lay);
