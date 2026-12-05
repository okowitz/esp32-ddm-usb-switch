/*
 * hid_parse.c — pure HID report-descriptor parsing and report conversion.
 * See hid_parse.h. No ESP-IDF / FreeRTOS / USB dependencies.
 */
#include "hid_parse.h"

#include <string.h>

/* Consumer usages, in the emulator bitmap's bit order (see frame.h). */
static const uint16_t k_consumer_usages[7] = {0xE2, 0xE9, 0xEA, 0xCD,
                                              0xB7, 0xB5, 0xB6};

void hid_layout_init(hid_layout_t *lay)
{
    memset(lay, 0, sizeof(*lay));
    lay->btn_off = -1;
    lay->x_off = -1;
    lay->y_off = -1;
    lay->w_off = -1;
    lay->pan_off = -1;
    for (int i = 0; i < 7; i++) {
        lay->cons_bit_off[i] = -1;
    }
    lay->kbd_off = -1;
    lay->kbd_mod_off = -1;
}

int hid_consumer_bit_index(uint16_t usage)
{
    for (int i = 0; i < 7; i++) {
        if (k_consumer_usages[i] == usage) {
            return i;
        }
    }
    return -1;
}

bool hid_desc_has_usage(const uint8_t *desc, size_t len, uint16_t page,
                        uint16_t usage)
{
    uint16_t cur_page = 0;
    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return false;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return false;
        }
        uint32_t value = 0;
        for (uint8_t k = 0; k < size; k++) {
            value |= ((uint32_t)desc[i + 1 + k]) << (8 * k);
        }
        if (type == 1 && tag == 0) { /* Global item: Usage Page */
            cur_page = (uint16_t)value;
        } else if (type == 2 && tag == 0) { /* Local item: Usage */
            if (cur_page == page && value == usage) {
                return true;
            }
        }
        i += 1 + size;
    }
    return false;
}

bool hid_desc_has_report_id(const uint8_t *desc, size_t len)
{
    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return false;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return false;
        }
        if (type == 1 && tag == 8) { /* Global item: Report ID */
            return true;
        }
        i += 1 + size;
    }
    return false;
}

/* Record one parsed Input field in the layout. */
static void layout_assign_field(hid_layout_t *lay, uint16_t page,
                                uint32_t usage, uint16_t off, uint8_t size,
                                bool is_signed)
{
    if (page == 0x09 && usage >= 1 && usage <= 8) { /* buttons */
        if (lay->btn_off < 0) {
            lay->btn_off = (int16_t)off;
        }
        lay->btn_count++;
        return;
    }
    if (page == 0x01) { /* Generic Desktop */
        switch (usage) {
        case 0x30: /* X */
            lay->x_off = (int16_t)off;
            lay->x_size = size;
            lay->x_signed = is_signed;
            return;
        case 0x31: /* Y */
            lay->y_off = (int16_t)off;
            lay->y_size = size;
            lay->y_signed = is_signed;
            return;
        case 0x38: /* Wheel */
            lay->w_off = (int16_t)off;
            lay->w_size = size;
            lay->w_signed = is_signed;
            return;
        default:
            return;
        }
    }
    if (page == 0x0C) { /* Consumer */
        if (usage == 0x0238) { /* AC Pan */
            lay->pan_off = (int16_t)off;
            lay->pan_size = size;
            lay->pan_signed = is_signed;
            return;
        }
        int idx = hid_consumer_bit_index((uint16_t)usage);
        if (idx >= 0) {
            lay->cons_bit_off[idx] = (int16_t)off;
            lay->cons_bitmap = true;
        }
    }
    if (page == 0x07) { /* Keyboard/Keypad (Variable inputs only;
                           array-form key reports never reach here) */
        if (usage >= 0xE0 && usage <= 0xE7) { /* modifier bit */
            if (lay->kbd_mod_off < 0) {
                lay->kbd_mod_off = (int16_t)off;
            }
            return;
        }
        /* Any other keyboard usage in a Variable input is one bit of an
         * NKRO key bitmap: bit index == usage, counting from the
         * bitmap's first bit. */
        if (lay->kbd_off < 0) {
            lay->kbd_off = (int16_t)off;
            lay->kbd_first_usage = (uint8_t)usage;
        }
        lay->kbd_bitmap = true;
        lay->kbd_count++;
    }
}

void hid_parse_report_layout(const uint8_t *desc, size_t len,
                             hid_layout_t *lay)
{
    hid_layout_init(lay);

    uint16_t cur_page = 0;
    int32_t logical_min = 0;
    uint8_t report_size = 0;
    uint8_t report_count = 0;
    uint32_t bit_off = 0;

    uint32_t usages[16];
    uint8_t n_usages = 0;
    bool has_range = false;
    uint32_t range_min = 0, range_max = 0;

    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return;
        }
        uint32_t value = 0;
        for (uint8_t k = 0; k < size; k++) {
            value |= ((uint32_t)desc[i + 1 + k]) << (8 * k);
        }
        i += 1 + size;

        if (type == 1) { /* Global */
            switch (tag) {
            case 0: /* Usage Page */
                cur_page = (uint16_t)value;
                break;
            case 1: /* Logical Minimum (sign depends on item size) */
                if (size == 1) {
                    logical_min = (int8_t)value;
                } else if (size == 2) {
                    logical_min = (int16_t)value;
                } else {
                    logical_min = (int32_t)value;
                }
                break;
            case 7: /* Report Size */
                report_size = (uint8_t)value;
                break;
            case 9: /* Report Count */
                report_count = (uint8_t)value;
                break;
            default:
                break;
            }
        } else if (type == 2) { /* Local */
            switch (tag) {
            case 0: /* Usage */
                if (n_usages < 16) {
                    usages[n_usages++] = value;
                }
                break;
            case 1: /* Usage Minimum */
                range_min = value;
                has_range = true;
                break;
            case 2: /* Usage Maximum */
                range_max = value;
                if (has_range && range_max >= range_min &&
                    (range_max - range_min) < 16) {
                    /* Small range (e.g. buttons 1..5): expand it. */
                    n_usages = 0;
                    for (uint32_t u = range_min; u <= range_max; u++) {
                        usages[n_usages++] = u;
                    }
                    has_range = false;
                }
                break;
            default:
                break;
            }
        } else if (type == 0) { /* Main */
            if (tag == 8) { /* Input */
                bool is_const = (value & 0x01) != 0;
                bool is_array = (value & 0x02) == 0;
                if (!is_const) {
                    if (is_array) {
                        /* Array-form report: each field holds a usage
                         * value (the consumer case on most keyboards). */
                        lay->cons_array = true;
                        lay->cons_array_size = report_size;
                        lay->cons_array_count = report_count;
                        lay->cons_array_off = (uint16_t)bit_off;
                    } else {
                        for (uint8_t f = 0; f < report_count; f++) {
                            uint32_t u = 0;
                            bool have_u = false;
                            if (has_range) {
                                u = range_min + f;
                                have_u = true;
                            } else if (f < n_usages) {
                                u = usages[f];
                                have_u = true;
                            }
                            if (!have_u) {
                                continue; /* padding field */
                            }
                            layout_assign_field(
                                lay, cur_page, u,
                                (uint16_t)(bit_off +
                                           (uint32_t)f * report_size),
                                report_size, logical_min < 0);
                        }
                    }
                }
                bit_off += (uint32_t)report_size * report_count;
            }
            /* Local usages apply to one Main item only. */
            n_usages = 0;
            has_range = false;
        }
    }
}

uint32_t hid_get_bits(const uint8_t *rep, size_t len, uint16_t off,
                      uint8_t size)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < size && i < 32; i++) {
        size_t bit = (size_t)off + i;
        if (bit / 8 >= len) {
            break;
        }
        if (rep[bit / 8] & (uint8_t)(1u << (bit % 8))) {
            v |= (1u << i);
        }
    }
    return v;
}

int32_t hid_get_signed_bits(const uint8_t *rep, size_t len, uint16_t off,
                            uint8_t size, bool is_signed)
{
    uint32_t v = hid_get_bits(rep, len, off, size);
    if (is_signed && size > 0 && size < 32 && (v & (1u << (size - 1)))) {
        v |= (~0u << size);
    }
    return (int32_t)v;
}

int8_t hid_clamp127(int32_t v)
{
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return (int8_t)v;
}

void hid_kbd_convert(const uint8_t *rep, size_t len, uint8_t fwd[8],
                     bool *pause_pressed)
{
    *pause_pressed = false;
    if (len < 8) {
        return;
    }
    /*
     * Single-press Pause/Break = switch. Pause never reaches either
     * PC: the triggering report is swallowed, and the key is stripped
     * from any other forwarded report (some keyboards leave Pause
     * stuck in the report array with no clean key-up, and the new
     * side must not see a phantom Pause press).
     */
    memcpy(fwd, rep, 8);
    for (int i = 2; i < 8; i++) {
        if (fwd[i] == HID_KEY_PAUSE_BREAK) {
            *pause_pressed = true;
            fwd[i] = 0; /* strip Pause; 0 = empty slot */
        }
    }
}

bool hid_report_has_lock_key(const uint8_t rep[8])
{
    for (int i = 2; i < 8; i++) {
        if (rep[i] == HID_KEY_CAPS_LOCK || rep[i] == HID_KEY_NUM_LOCK ||
            rep[i] == HID_KEY_SCROLL_LOCK) {
            return true;
        }
    }
    return false;
}

void hid_nkro_convert(const uint8_t *rep, size_t len,
                      const hid_layout_t *lay, uint8_t out[8],
                      bool *pause_pressed)
{
    *pause_pressed = false;
    if (!lay->kbd_bitmap || lay->kbd_off < 0) {
        return;
    }
    memset(out, 0, 8);
    if (lay->kbd_mod_off >= 0) {
        out[0] = (uint8_t)hid_get_bits(rep, len,
                                       (uint16_t)lay->kbd_mod_off, 8);
    }
    uint8_t n = 0;
    bool rollover = false;
    for (uint16_t i = 0; i < lay->kbd_count; i++) {
        if (!hid_get_bits(rep, len, (uint16_t)(lay->kbd_off + i), 1)) {
            continue;
        }
        uint16_t usage = (uint16_t)lay->kbd_first_usage + i;
        if (usage == HID_KEY_PAUSE_BREAK) {
            *pause_pressed = true; /* stripped, like hid_kbd_convert */
            continue;
        }
        if (usage == 0) {
            continue; /* NoEvent bit: nothing pressed */
        }
        if (rollover) {
            continue;
        }
        if (n < 6) {
            out[2 + n++] = (uint8_t)usage;
        } else {
            /* Seventh simultaneous key: standard ErrorRollOver — all
             * six slots read 0x01 until keys are released. */
            memset(&out[2], 0x01, 6);
            rollover = true;
        }
    }
}

void hid_mouse_convert(const uint8_t *rep, size_t len,
                       const hid_layout_t *lay, uint8_t out[5])
{
    if (len < 1) {
        return;
    }
    /* Normalise to the emulator's fixed 5-byte report: buttons, dx, dy,
     * wheel, AC Pan. Axes are read at the bit offsets the mouse's own
     * descriptor declares (12- and 16-bit deltas included) and clamped
     * to [-127, 127]. */
    memset(out, 0, 5);
    if (lay->btn_off < 0 && lay->x_off < 0 && lay->y_off < 0 &&
        lay->w_off < 0 && lay->pan_off < 0) {
        /* No usable layout parsed: fall back to the old 5-byte copy. */
        size_t copy = (len < 5) ? len : 5;
        memcpy(out, rep, copy);
    } else {
        if (lay->btn_off >= 0) {
            out[0] = (uint8_t)hid_get_bits(rep, len, (uint16_t)lay->btn_off,
                                           lay->btn_count);
        }
        if (lay->x_off >= 0) {
            out[1] = (uint8_t)hid_clamp127(hid_get_signed_bits(
                         rep, len, (uint16_t)lay->x_off, lay->x_size,
                         lay->x_signed));
        }
        if (lay->y_off >= 0) {
            out[2] = (uint8_t)hid_clamp127(hid_get_signed_bits(
                         rep, len, (uint16_t)lay->y_off, lay->y_size,
                         lay->y_signed));
        }
        if (lay->w_off >= 0) {
            out[3] = (uint8_t)hid_clamp127(hid_get_signed_bits(
                         rep, len, (uint16_t)lay->w_off, lay->w_size,
                         lay->w_signed));
        }
        if (lay->pan_off >= 0) {
            out[4] = (uint8_t)hid_clamp127(hid_get_signed_bits(
                         rep, len, (uint16_t)lay->pan_off, lay->pan_size,
                         lay->pan_signed));
        }
    }
}

uint16_t hid_consumer_convert(const uint8_t *rep, size_t len,
                              const hid_layout_t *lay)
{
    /*
     * Map the real keyboard's consumer report into the emulator's exact
     * 16-bit positional bitmap (bit0 Mute, bit1 Vol Up, bit2 Vol Down,
     * bit3 Play/Pause, bit4 Stop, bit5 Next, bit6 Prev). Most keyboards
     * send an array of usage values (e.g. 0x00E9 for Volume Up); some
     * send a positional bitmap with a different bit order. Either way
     * the parsed descriptor layout decides, so raw bytes are never
     * forwarded. An all-zero report maps to 0x0000 (key release).
     */
    uint16_t bitmap = 0;
    if (lay->cons_array) {
        for (uint8_t i = 0; i < lay->cons_array_count; i++) {
            uint32_t u = hid_get_bits(
                rep, len,
                (uint16_t)(lay->cons_array_off +
                           (uint16_t)i * lay->cons_array_size),
                lay->cons_array_size);
            int idx = hid_consumer_bit_index((uint16_t)u);
            if (idx >= 0) {
                bitmap |= (uint16_t)(1u << idx);
            }
        }
    } else if (lay->cons_bitmap) {
        for (int i = 0; i < 7; i++) {
            if (lay->cons_bit_off[i] >= 0 &&
                hid_get_bits(rep, len, (uint16_t)lay->cons_bit_off[i], 1)) {
                bitmap |= (uint16_t)(1u << i);
            }
        }
    } else {
        /* No layout parsed: assume the common array form — one 16-bit
         * usage value at the start of the report. */
        uint16_t u = 0;
        if (len >= 2) {
            u = (uint16_t)(rep[0] | (rep[1] << 8));
        } else if (len >= 1) {
            u = rep[0];
        }
        int idx = hid_consumer_bit_index(u);
        if (idx >= 0) {
            bitmap |= (uint16_t)(1u << idx);
        }
    }
    return bitmap;
}
