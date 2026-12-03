/*
 * hid_descriptors.c — USB descriptors for the emulator's composite HID device.
 *
 * Three HID interfaces, no report IDs in any descriptor:
 *   interface 0 — boot-protocol keyboard, 8-byte report
 *   interface 1 — mouse, report protocol, 5-byte report [buttons, dx, dy,
 *                 wheel, pan]
 *   interface 2 — consumer control (media keys), 2-byte bitmap
 *
 * The consumer descriptor lists its usages in exactly the order of the
 * bitmap bits defined in frame.h: Mute, Vol Up, Vol Down, Play/Pause,
 * Stop, Next, Prev. Descriptor and firmware must stay in sync.
 */
#include "hid_descriptors.h"

#include "tusb.h"
#include "uart_link.h"

/* ------------------------------------------------------------------ */
/* Report descriptors                                                  */
/* ------------------------------------------------------------------ */

/* Standard 8-byte boot keyboard report, no report ID. */
static const uint8_t desc_hid_report_keyboard[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(),
};

/*
 * 5-byte mouse report: buttons(1) + dx(1) + dy(1) + wheel(1) + pan(1).
 * The stock TUD_HID_REPORT_DESC_MOUSE() is 4 bytes (no pan); this is the
 * same layout with a Consumer "AC Pan" usage appended for horizontal scroll.
 * AC Pan (usage 0x0238) needs a 2-byte Usage item, emitted as raw bytes
 * 0x0A, 0x38, 0x02.
 */
static const uint8_t desc_hid_report_mouse[] = {
    HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
    HID_USAGE(HID_USAGE_DESKTOP_MOUSE),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_USAGE(HID_USAGE_DESKTOP_POINTER),
    HID_COLLECTION(HID_COLLECTION_PHYSICAL),
    HID_USAGE_PAGE(HID_USAGE_PAGE_BUTTON),
    HID_USAGE_MIN(1),
    HID_USAGE_MAX(5),
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX(1),
    HID_REPORT_COUNT(5),
    HID_REPORT_SIZE(1),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_REPORT_COUNT(1),
    HID_REPORT_SIZE(3),
    HID_INPUT(HID_CONSTANT),
    HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
    HID_USAGE(HID_USAGE_DESKTOP_X),
    HID_USAGE(HID_USAGE_DESKTOP_Y),
    HID_USAGE(HID_USAGE_DESKTOP_WHEEL),
    HID_LOGICAL_MIN(-127),
    HID_LOGICAL_MAX(127),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(3),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_RELATIVE),
    HID_USAGE_PAGE(HID_USAGE_PAGE_CONSUMER),
    0x0A, 0x38, 0x02, /* Usage (AC Pan) */
    HID_LOGICAL_MIN(-127),
    HID_LOGICAL_MAX(127),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(1),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_RELATIVE),
    HID_COLLECTION_END,
    HID_COLLECTION_END,
};

/*
 * 2-byte consumer bitmap. Bit order == usage-list order (see frame.h):
 *   bit0 Mute 0xE2, bit1 Vol Up 0xE9, bit2 Vol Down 0xEA,
 *   bit3 Play/Pause 0xCD, bit4 Stop 0xB7, bit5 Next 0xB5, bit6 Prev 0xB6.
 */
static const uint8_t desc_hid_report_consumer[] = {
    HID_USAGE_PAGE(HID_USAGE_PAGE_CONSUMER),
    HID_USAGE(0x01), /* Consumer Control */
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_USAGE(0xE2), /* Mute */
    HID_USAGE(0xE9), /* Volume Increment */
    HID_USAGE(0xEA), /* Volume Decrement */
    HID_USAGE(0xCD), /* Play/Pause */
    HID_USAGE(0xB7), /* Stop */
    HID_USAGE(0xB5), /* Scan Next Track */
    HID_USAGE(0xB6), /* Scan Previous Track */
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX(1),
    HID_REPORT_SIZE(1),
    HID_REPORT_COUNT(16),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_COLLECTION_END,
};

/* ------------------------------------------------------------------ */
/* Configuration descriptor                                            */
/* ------------------------------------------------------------------ */

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + 3 * TUD_HID_DESC_LEN)

const uint8_t hid_config_desc[] = {
    TUD_CONFIG_DESCRIPTOR(CONFIG_TOTAL_LEN, ITF_COUNT, 0, CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(ITF_KEYBOARD, 0,
                       HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(desc_hid_report_keyboard),
                       EP_KEYBOARD_IN, 8, 1),
    TUD_HID_DESCRIPTOR(ITF_MOUSE, 0,
                       HID_ITF_PROTOCOL_NONE,
                       sizeof(desc_hid_report_mouse),
                       EP_MOUSE_IN, 5, 1),
    /* Consumer stays at 10 ms: media keys have no latency need. The
     * keyboard is 1 ms so a keypress reaches the PC in ~2 ms total,
     * the same as a keyboard plugged in directly (Dec 3, 2026). */
    TUD_HID_DESCRIPTOR(ITF_CONSUMER, 0,
                       HID_ITF_PROTOCOL_NONE,
                       sizeof(desc_hid_report_consumer),
                       EP_CONSUMER_IN, 2, 10),
};

const uint16_t hid_config_desc_len = sizeof(hid_config_desc);

/* ------------------------------------------------------------------ */
/* TinyUSB HID callbacks                                               */
/* ------------------------------------------------------------------ */

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    switch (instance) {
    case ITF_KEYBOARD:
        return desc_hid_report_keyboard;
    case ITF_MOUSE:
        return desc_hid_report_mouse;
    case ITF_CONSUMER:
        return desc_hid_report_consumer;
    default:
        return NULL;
    }
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type, uint8_t *buffer,
                               uint16_t reqlen)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    /* The host never needs to GET a report from this device. */
    return 0;
}

/*
 * The PC sends its keyboard LED state here (Output report, 1 byte:
 * bit0 Num Lock, bit1 Caps Lock, bit2 Scroll Lock). Forward it upstream
 * to the HOST board so the real keyboard's LEDs match this PC.
 */
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)report_id;
    if (instance == ITF_KEYBOARD && report_type == HID_REPORT_TYPE_OUTPUT &&
        bufsize >= 1) {
        uart_link_send_led(buffer[0]);
    }
}
