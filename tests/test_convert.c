/*
 * test_convert.c — report conversion (hid_parse.c): keyboard Pause
 * stripping, mouse normalisation/clamping, consumer usage mapping.
 * These are the Dec 2 audit fixes, pinned down so a later edit cannot
 * silently reintroduce them.
 */
#include <string.h>

#include "hid_parse.h"
#include "test_descriptors.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_get_bits_within_byte(void)
{
    uint8_t rep[] = {0xB5, 0x02};
    /* Bits 3..7 of 0xB5 (10110101): 0,1,1,0,1 -> 22. */
    TEST_ASSERT_EQUAL_UINT32(22, hid_get_bits(rep, 2, 3, 5));
    TEST_ASSERT_EQUAL_UINT32(0xB5, hid_get_bits(rep, 2, 0, 8));
}

static void test_get_bits_across_bytes(void)
{
    uint8_t rep[] = {0xB5, 0x02};
    /* Bits 6..11: 0,1,0,1,0,0 -> 10. */
    TEST_ASSERT_EQUAL_UINT32(10, hid_get_bits(rep, 2, 6, 6));
}

static void test_get_bits_past_end_is_zero(void)
{
    uint8_t rep[] = {0xFF};
    TEST_ASSERT_EQUAL_UINT32(0xFF, hid_get_bits(rep, 1, 0, 16));
}

static void test_get_signed_bits_12bit(void)
{
    uint8_t neg1[] = {0xFF, 0x0F}; /* 0xFFF */
    uint8_t min[] = {0x00, 0x08}; /* 0x800 */
    uint8_t max[] = {0xFF, 0x07}; /* 0x7FF */
    TEST_ASSERT_EQUAL_INT32(-1, hid_get_signed_bits(neg1, 2, 0, 12, true));
    TEST_ASSERT_EQUAL_INT32(-2048,
                            hid_get_signed_bits(min, 2, 0, 12, true));
    TEST_ASSERT_EQUAL_INT32(2047,
                            hid_get_signed_bits(max, 2, 0, 12, true));
    /* Unsigned read of the same bits: no sign extension. */
    TEST_ASSERT_EQUAL_INT32(4095,
                            hid_get_signed_bits(neg1, 2, 0, 12, false));
}

static void test_clamp127(void)
{
    TEST_ASSERT_EQUAL_INT8(127, hid_clamp127(300));
    TEST_ASSERT_EQUAL_INT8(-127, hid_clamp127(-300));
    TEST_ASSERT_EQUAL_INT8(127, hid_clamp127(127));
    TEST_ASSERT_EQUAL_INT8(-127, hid_clamp127(-127));
    TEST_ASSERT_EQUAL_INT8(127, hid_clamp127(128));
    TEST_ASSERT_EQUAL_INT8(-127, hid_clamp127(-128));
    TEST_ASSERT_EQUAL_INT8(0, hid_clamp127(0));
    TEST_ASSERT_EQUAL_INT8(42, hid_clamp127(42));
}

static void test_mouse_16bit_clamps(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_16bit, sizeof(desc_mouse_16bit),
                            &lay);
    /* Buttons 0b101, X +300, Y -300, wheel +5. */
    uint8_t rep[] = {0x05, 0x2C, 0x01, 0xD4, 0xFE, 0x05};
    uint8_t out[5] = {0};
    hid_mouse_convert(rep, sizeof(rep), &lay, out);
    uint8_t expect[] = {0x05, 0x7F, 0x81, 0x05, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
}

static void test_mouse_16bit_small_deltas_pass_through(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_16bit, sizeof(desc_mouse_16bit),
                            &lay);
    /* X -1, Y +127, wheel 0. */
    uint8_t rep[] = {0x00, 0xFF, 0xFF, 0x7F, 0x00, 0x00};
    uint8_t out[5] = {0};
    hid_mouse_convert(rep, sizeof(rep), &lay, out);
    uint8_t expect[] = {0x00, 0xFF, 0x7F, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
}

static void test_mouse_12bit_sign_extension(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_12bit, sizeof(desc_mouse_12bit),
                            &lay);
    /* X -1 (0xFFF), Y +100 (0x064), wheel +1.
     * Bits: buttons 0-4, pad 5-7, X 8-19, Y 20-31, wheel 32-39. */
    uint8_t rep[] = {0x00, 0xFF, 0x4F, 0x06, 0x01};
    uint8_t out[5] = {0};
    hid_mouse_convert(rep, sizeof(rep), &lay, out);
    uint8_t expect[] = {0x00, 0xFF, 0x64, 0x01, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
}

static void test_mouse_no_layout_falls_back_to_copy(void)
{
    hid_layout_t lay;
    hid_layout_init(&lay);
    uint8_t rep[] = {0x03, 0x10, 0xF0, 0x02, 0x00};
    uint8_t out[5] = {0};
    hid_mouse_convert(rep, sizeof(rep), &lay, out);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rep, out, 5);
    /* Short report: only what fits is copied, the rest stays zero. */
    uint8_t short_rep[] = {0x03, 0x10};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(short_rep, sizeof(short_rep), &lay, out);
    uint8_t expect[] = {0x03, 0x10, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
}

static void test_mouse_empty_report_untouched(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_16bit, sizeof(desc_mouse_16bit),
                            &lay);
    uint8_t out[5] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
    hid_mouse_convert(NULL, 0, &lay, out);
    uint8_t expect[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
}

static void test_consumer_array_mapping(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_consumer_array,
                            sizeof(desc_consumer_array), &lay);
    /* Vol Up (0xE9, bit1) + Play/Pause (0xCD, bit3). */
    uint8_t rep[] = {0xE9, 0x00, 0xCD, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x000A,
                             hid_consumer_convert(rep, sizeof(rep), &lay));
    /* Mute alone. */
    uint8_t mute[] = {0xE2, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0001,
                             hid_consumer_convert(mute, sizeof(mute), &lay));
    /* All-zero report = release. */
    uint8_t zero[] = {0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0000,
                             hid_consumer_convert(zero, sizeof(zero), &lay));
    /* Unknown usage is ignored. */
    uint8_t unknown[] = {0x34, 0x12, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(
        0x0000, hid_consumer_convert(unknown, sizeof(unknown), &lay));
}

static void test_consumer_bitmap_mapping(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_consumer_bitmap,
                            sizeof(desc_consumer_bitmap), &lay);
    /* Bit 2 of the report = Vol Down = bitmap bit 2. */
    uint8_t rep[] = {0x04, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0004,
                             hid_consumer_convert(rep, sizeof(rep), &lay));
    /* Every known bit set. */
    uint8_t all[] = {0xFF, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x007F,
                             hid_consumer_convert(all, sizeof(all), &lay));
    /* Bit 8 is outside the known usages: ignored. */
    uint8_t beyond[] = {0x00, 0x01};
    TEST_ASSERT_EQUAL_UINT16(
        0x0000, hid_consumer_convert(beyond, sizeof(beyond), &lay));
}

static void test_consumer_no_layout_fallback(void)
{
    hid_layout_t lay;
    hid_layout_init(&lay);
    /* One 16-bit usage value at the start of the report. */
    uint8_t rep[] = {0xE9, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0002,
                             hid_consumer_convert(rep, sizeof(rep), &lay));
    uint8_t one_byte[] = {0xE2};
    TEST_ASSERT_EQUAL_UINT16(
        0x0001, hid_consumer_convert(one_byte, sizeof(one_byte), &lay));
    TEST_ASSERT_EQUAL_UINT16(0x0000,
                             hid_consumer_convert(NULL, 0, &lay));
}

static void test_keyboard_passthrough(void)
{
    uint8_t rep[] = {0x00, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00};
    uint8_t fwd[8] = {0};
    bool pause = true; /* sentinel: must be cleared */
    hid_kbd_convert(rep, sizeof(rep), fwd, &pause);
    TEST_ASSERT_FALSE(pause);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rep, fwd, 8);
}

static void test_keyboard_pause_stripped(void)
{
    uint8_t rep[] = {0x02, 0x00, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t fwd[8] = {0};
    bool pause = false;
    hid_kbd_convert(rep, sizeof(rep), fwd, &pause);
    TEST_ASSERT_TRUE(pause);
    TEST_ASSERT_EQUAL_UINT8(0x02, fwd[0]); /* modifier kept */
    TEST_ASSERT_EQUAL_UINT8(0x00, fwd[2]); /* Pause slot cleared */
    /* Pause in two slots: both stripped. */
    uint8_t rep2[] = {0x00, 0x00, 0x48, 0x48, 0x00, 0x00, 0x00, 0x00};
    memset(fwd, 0, sizeof(fwd));
    pause = false;
    hid_kbd_convert(rep2, sizeof(rep2), fwd, &pause);
    TEST_ASSERT_TRUE(pause);
    TEST_ASSERT_EQUAL_UINT8(0x00, fwd[2]);
    TEST_ASSERT_EQUAL_UINT8(0x00, fwd[3]);
}

static void test_keyboard_short_report_untouched(void)
{
    uint8_t rep[] = {0x00, 0x00, 0x04, 0x05, 0x00};
    uint8_t fwd[8];
    memset(fwd, 0xAA, sizeof(fwd));
    bool pause = true;
    hid_kbd_convert(rep, sizeof(rep), fwd, &pause);
    TEST_ASSERT_FALSE(pause);
    for (int i = 0; i < 8; i++) {
        TEST_ASSERT_EQUAL_UINT8(0xAA, fwd[i]);
    }
}

/*
 * Real-device fixtures (captured Dec 3, 2026): reports in the exact
 * shapes Jason's K70R and CST trackball send.
 */
static void test_k70_consumer_report(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_consumer, sizeof(desc_k70_consumer),
                            &lay);
    /* Vol Up (0xE9) in the first slot -> bitmap bit 1. */
    uint8_t vol_up[] = {0xE9, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(
        0x0002, hid_consumer_convert(vol_up, sizeof(vol_up), &lay));
    /* Mute (0xE2) + Play/Pause (0xCD) together -> bits 0 and 3. */
    uint8_t two[] = {0xE2, 0x00, 0xCD, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0009,
                             hid_consumer_convert(two, sizeof(two), &lay));
    /* All-zero report = release. */
    uint8_t zero[] = {0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(0x0000,
                             hid_consumer_convert(zero, sizeof(zero), &lay));
}

static void test_cst_trackball_report(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_cst_trackball,
                            sizeof(desc_cst_trackball), &lay);
    /* Button 1 pressed, X -1, Y +5, wheel +1. */
    uint8_t rep[] = {0x01, 0xFF, 0x05, 0x01};
    uint8_t out[5] = {0};
    hid_mouse_convert(rep, sizeof(rep), &lay, out);
    uint8_t expect[] = {0x01, 0xFF, 0x05, 0x01, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 5);
    /* All five buttons at once. */
    uint8_t all_btn[] = {0x1F, 0x00, 0x00, 0x00};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(all_btn, sizeof(all_btn), &lay, out);
    uint8_t expect_btn[] = {0x1F, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_btn, out, 5);
    /* X/Y/wheel at -128 clamp to -127 (0x81). */
    uint8_t min[] = {0x00, 0x80, 0x80, 0x80};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(min, sizeof(min), &lay, out);
    uint8_t expect_min[] = {0x00, 0x81, 0x81, 0x81, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_min, out, 5);
}

/*
 * Real captured reports (Dec 3, 2026, usbhid-dump -e stream):
 * the exact bytes Jason's hardware sent while he used it.
 * Source captures: ~/workspace/user/files/keyboard-stream.txt and
 * trackball-stream.txt.
 */
static void test_k70_boot_unknown_usage_passthrough(void)
{
    /* The boot interface sent usage 0xCC four times (key unknown —
     * likely a Corsair-proprietary key). The converter passes boot
     * reports through verbatim except for Pause: 0xCC must arrive
     * at the PC exactly as the keyboard sent it. */
    uint8_t rep[] = {0x00, 0x00, 0xCC, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t fwd[8] = {0};
    bool pause = true; /* sentinel: must be cleared */
    hid_kbd_convert(rep, sizeof(rep), fwd, &pause);
    TEST_ASSERT_FALSE(pause);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rep, fwd, 8);
    uint8_t rel[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    memset(fwd, 0xAA, sizeof(fwd));
    hid_kbd_convert(rel, sizeof(rel), fwd, &pause);
    TEST_ASSERT_FALSE(pause);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rel, fwd, 8);
}

static void test_k70_consumer_real_stream_usages(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_consumer, sizeof(desc_k70_consumer),
                            &lay);
    /* Stop (0xB7) -> bitmap bit 4; Next (0xB5) -> bit 5;
     * Previous (0xB6) -> bit 6. Each as captured: one usage value
     * in the first slot, second slot zero. */
    uint8_t stop[] = {0xB7, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(
        0x0010, hid_consumer_convert(stop, sizeof(stop), &lay));
    uint8_t next[] = {0xB5, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(
        0x0020, hid_consumer_convert(next, sizeof(next), &lay));
    uint8_t prev[] = {0xB6, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT16(
        0x0040, hid_consumer_convert(prev, sizeof(prev), &lay));
}

static void test_cst_trackball_real_stream(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_cst_trackball,
                            sizeof(desc_cst_trackball), &lay);
    uint8_t out[5] = {0};
    /* Button 1 press, as captured. */
    uint8_t btn1[] = {0x01, 0x00, 0x00, 0x00};
    hid_mouse_convert(btn1, sizeof(btn1), &lay, out);
    uint8_t expect_btn1[] = {0x01, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_btn1, out, 5);
    /* Rolling the ball: X -2, Y -2, as captured. */
    uint8_t roll[] = {0x00, 0xFE, 0xFE, 0x00};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(roll, sizeof(roll), &lay, out);
    uint8_t expect_roll[] = {0x00, 0xFE, 0xFE, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_roll, out, 5);
    /* Scroll wheel +1 then -1, as captured. */
    uint8_t wheel_up[] = {0x00, 0x00, 0x00, 0x01};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(wheel_up, sizeof(wheel_up), &lay, out);
    uint8_t expect_up[] = {0x00, 0x00, 0x00, 0x01, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_up, out, 5);
    uint8_t wheel_down[] = {0x00, 0x00, 0x00, 0xFF};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(wheel_down, sizeof(wheel_down), &lay, out);
    uint8_t expect_down[] = {0x00, 0x00, 0x00, 0xFF, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_down, out, 5);
    /* Button 3 press, as captured. */
    uint8_t btn3[] = {0x04, 0x00, 0x00, 0x00};
    memset(out, 0, sizeof(out));
    hid_mouse_convert(btn3, sizeof(btn3), &lay, out);
    uint8_t expect_btn3[] = {0x04, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect_btn3, out, 5);
}

/*
 * NKRO bitmap conversion (hid_nkro_convert): the K70R's normal keys
 * arrive only on the NKRO interface as 15-byte bitmap reports; the
 * converter turns them into the emulator's 8-byte boot-format report.
 * Layout is parsed from the real K70R NKRO descriptor.
 */
static void test_nkro_single_key(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* 'a' = usage 0x04 = byte 1 bit 4. */
    uint8_t rep[15] = {0};
    rep[1] = 0x10;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_FALSE(pause);
}

static void test_nkro_modifiers(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* Left Ctrl (byte 0 bit 0) + 'c' (usage 0x06 = byte 1 bit 6). */
    uint8_t rep[15] = {0};
    rep[0] = 0x01;
    rep[1] = 0x40;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x01, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_FALSE(pause);
}

static void test_nkro_pause_stripped(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* Pause = usage 0x48 = byte 10 bit 0, as captured on the NKRO
     * interface. */
    uint8_t rep[15] = {0};
    rep[10] = 0x01;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_TRUE(pause);
}

static void test_nkro_pause_plus_keys(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* Pause held with 'a': Pause is flagged and stripped, 'a' still
     * forwards. */
    uint8_t rep[15] = {0};
    rep[1] = 0x10;
    rep[10] = 0x01;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_TRUE(pause);
}

static void test_nkro_six_keys(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* a, s, d, f, g, h: usages 0x04, 0x16, 0x07, 0x09, 0x0A, 0x0B —
     * collected in ascending usage order, not press order. */
    uint8_t rep[15] = {0};
    rep[1] = 0x90; /* a (bit 4) + d (bit 7) */
    rep[2] = 0x0E; /* f, g, h (bits 1, 2, 3) */
    rep[3] = 0x40; /* s (bit 6) */
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x04, 0x07, 0x09, 0x0A, 0x0B, 0x16};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_FALSE(pause);
}

static void test_nkro_rollover(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* Seven keys at once (a, s, d, f, g, h, j): ErrorRollOver. */
    uint8_t rep[15] = {0};
    rep[1] = 0x90;
    rep[2] = 0x2E; /* f, g, h, j (bits 1, 2, 3, 5) */
    rep[3] = 0x40;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_FALSE(pause);
}

static void test_nkro_real_stream_reports(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    /* Real reports from Jason's hidraw3 capture, Dec 3, 2026:
     * report 9 (e, t, w), report 21 (a, s, w), report 2 (Pause). */
    uint8_t rep9[] = {0x00, 0x00, 0x01, 0x10, 0x04, 0x00, 0x00, 0x00,
                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    hid_nkro_convert(rep9, sizeof(rep9), &lay, out, &pause);
    uint8_t expect9[] = {0x00, 0x00, 0x08, 0x14, 0x1A, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect9, out, 8);
    TEST_ASSERT_FALSE(pause);
    uint8_t rep21[] = {0x00, 0x10, 0x00, 0x40, 0x04, 0x00, 0x00, 0x00,
                       0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    memset(out, 0, sizeof(out));
    hid_nkro_convert(rep21, sizeof(rep21), &lay, out, &pause);
    uint8_t expect21[] = {0x00, 0x00, 0x04, 0x16, 0x1A, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect21, out, 8);
    TEST_ASSERT_FALSE(pause);
    uint8_t rep2[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                      0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    memset(out, 0, sizeof(out));
    hid_nkro_convert(rep2, sizeof(rep2), &lay, out, &pause);
    uint8_t expect2[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect2, out, 8);
    TEST_ASSERT_TRUE(pause);
}

static void test_lock_key_caps_detected(void)
{
    uint8_t rep[8] = {0, 0, 0x39, 0, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(hid_report_has_lock_key(rep));
}

static void test_lock_key_num_detected(void)
{
    uint8_t rep[8] = {0, 0, 0x53, 0, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(hid_report_has_lock_key(rep));
}

static void test_lock_key_scroll_detected(void)
{
    uint8_t rep[8] = {0, 0, 0x47, 0, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(hid_report_has_lock_key(rep));
}

static void test_lock_key_last_slot_detected(void)
{
    uint8_t rep[8] = {0, 0, 0, 0, 0, 0, 0, 0x39};
    TEST_ASSERT_TRUE(hid_report_has_lock_key(rep));
}

static void test_lock_key_with_other_keys_detected(void)
{
    /* Caps held with 'a': still a lock report, still mirrored. */
    uint8_t rep[8] = {0, 0, 0x39, 0x04, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(hid_report_has_lock_key(rep));
}

static void test_lock_key_plain_keys_not_detected(void)
{
    uint8_t rep[8] = {0, 0, 0x04, 0x05, 0, 0, 0, 0};
    TEST_ASSERT_FALSE(hid_report_has_lock_key(rep));
}

static void test_lock_key_empty_report_not_detected(void)
{
    uint8_t rep[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_FALSE(hid_report_has_lock_key(rep));
}

static void test_lock_key_modifiers_only_not_detected(void)
{
    uint8_t rep[8] = {0x02, 0, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_FALSE(hid_report_has_lock_key(rep));
}

static void test_lock_key_rollover_not_detected(void)
{
    uint8_t rep[8] = {0, 0, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};
    TEST_ASSERT_FALSE(hid_report_has_lock_key(rep));
}

static void test_lock_key_nkro_caps_detected(void)
{
    /* Caps Lock on the K70 NKRO interface converts to a boot report
     * with 0x39 in a key slot, so the mirror check sees it too.
     * Caps = usage 0x39 = bitmap bit 65 = byte 8 bit 1. */
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    uint8_t out[8];
    bool pause = false;
    uint8_t rep[15] = {0};
    rep[8] = 0x02;
    hid_nkro_convert(rep, sizeof(rep), &lay, out, &pause);
    uint8_t expect[] = {0x00, 0x00, 0x39, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, out, 8);
    TEST_ASSERT_FALSE(pause);
    TEST_ASSERT_TRUE(hid_report_has_lock_key(out));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_get_bits_within_byte);
    RUN_TEST(test_get_bits_across_bytes);
    RUN_TEST(test_get_bits_past_end_is_zero);
    RUN_TEST(test_get_signed_bits_12bit);
    RUN_TEST(test_clamp127);
    RUN_TEST(test_mouse_16bit_clamps);
    RUN_TEST(test_mouse_16bit_small_deltas_pass_through);
    RUN_TEST(test_mouse_12bit_sign_extension);
    RUN_TEST(test_mouse_no_layout_falls_back_to_copy);
    RUN_TEST(test_mouse_empty_report_untouched);
    RUN_TEST(test_consumer_array_mapping);
    RUN_TEST(test_consumer_bitmap_mapping);
    RUN_TEST(test_consumer_no_layout_fallback);
    RUN_TEST(test_keyboard_passthrough);
    RUN_TEST(test_keyboard_pause_stripped);
    RUN_TEST(test_keyboard_short_report_untouched);
    RUN_TEST(test_k70_consumer_report);
    RUN_TEST(test_cst_trackball_report);
    RUN_TEST(test_k70_boot_unknown_usage_passthrough);
    RUN_TEST(test_k70_consumer_real_stream_usages);
    RUN_TEST(test_cst_trackball_real_stream);
    RUN_TEST(test_nkro_single_key);
    RUN_TEST(test_nkro_modifiers);
    RUN_TEST(test_nkro_pause_stripped);
    RUN_TEST(test_nkro_pause_plus_keys);
    RUN_TEST(test_nkro_six_keys);
    RUN_TEST(test_nkro_rollover);
    RUN_TEST(test_nkro_real_stream_reports);
    RUN_TEST(test_lock_key_caps_detected);
    RUN_TEST(test_lock_key_num_detected);
    RUN_TEST(test_lock_key_scroll_detected);
    RUN_TEST(test_lock_key_last_slot_detected);
    RUN_TEST(test_lock_key_with_other_keys_detected);
    RUN_TEST(test_lock_key_plain_keys_not_detected);
    RUN_TEST(test_lock_key_empty_report_not_detected);
    RUN_TEST(test_lock_key_modifiers_only_not_detected);
    RUN_TEST(test_lock_key_rollover_not_detected);
    RUN_TEST(test_lock_key_nkro_caps_detected);
    return UNITY_END();
}
