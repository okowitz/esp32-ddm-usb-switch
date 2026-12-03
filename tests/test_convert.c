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
    return UNITY_END();
}
