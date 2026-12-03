/*
 * test_hid_parse.c — descriptor walking and layout parsing (hid_parse.c):
 * collection-usage detection, report-ID detection, and the layout the
 * converters run from. Descriptors come from tests/test_descriptors.h.
 */
#include <string.h>

#include "hid_parse.h"
#include "test_descriptors.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_keyboard_collection_usage(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_boot_keyboard,
                                        sizeof(desc_boot_keyboard),
                                        0x01, 0x06));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc_boot_keyboard,
                                         sizeof(desc_boot_keyboard),
                                         0x01, 0x02));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc_boot_keyboard,
                                         sizeof(desc_boot_keyboard),
                                         0x0C, 0x01));
}

static void test_keyboard_no_report_id(void)
{
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_boot_keyboard,
                                             sizeof(desc_boot_keyboard)));
}

static void test_keyboard_layout_has_no_mouse_fields(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_boot_keyboard, sizeof(desc_boot_keyboard),
                            &lay);
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_UINT8(0, lay.btn_count);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.y_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.w_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.pan_off);
}

static void test_mouse_16bit_layout(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_mouse_16bit,
                                        sizeof(desc_mouse_16bit),
                                        0x01, 0x02));
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_mouse_16bit,
                                             sizeof(desc_mouse_16bit)));
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_16bit, sizeof(desc_mouse_16bit),
                            &lay);
    TEST_ASSERT_EQUAL_INT(0, lay.btn_off);
    TEST_ASSERT_EQUAL_UINT8(5, lay.btn_count);
    TEST_ASSERT_EQUAL_INT(8, lay.x_off);
    TEST_ASSERT_EQUAL_UINT8(16, lay.x_size);
    TEST_ASSERT_TRUE(lay.x_signed);
    TEST_ASSERT_EQUAL_INT(24, lay.y_off);
    TEST_ASSERT_EQUAL_UINT8(16, lay.y_size);
    TEST_ASSERT_TRUE(lay.y_signed);
    TEST_ASSERT_EQUAL_INT(40, lay.w_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.w_size);
    TEST_ASSERT_TRUE(lay.w_signed);
    TEST_ASSERT_EQUAL_INT(-1, lay.pan_off);
}

static void test_mouse_12bit_layout(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_12bit, sizeof(desc_mouse_12bit),
                            &lay);
    TEST_ASSERT_EQUAL_INT(0, lay.btn_off);
    TEST_ASSERT_EQUAL_UINT8(5, lay.btn_count);
    TEST_ASSERT_EQUAL_INT(8, lay.x_off);
    TEST_ASSERT_EQUAL_UINT8(12, lay.x_size);
    TEST_ASSERT_TRUE(lay.x_signed);
    TEST_ASSERT_EQUAL_INT(20, lay.y_off);
    TEST_ASSERT_EQUAL_UINT8(12, lay.y_size);
    TEST_ASSERT_TRUE(lay.y_signed);
    TEST_ASSERT_EQUAL_INT(32, lay.w_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.w_size);
    TEST_ASSERT_TRUE(lay.w_signed);
}

static void test_consumer_array_layout(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_consumer_array,
                                        sizeof(desc_consumer_array),
                                        0x0C, 0x01));
    hid_layout_t lay;
    hid_parse_report_layout(desc_consumer_array,
                            sizeof(desc_consumer_array), &lay);
    TEST_ASSERT_TRUE(lay.cons_array);
    TEST_ASSERT_EQUAL_UINT8(16, lay.cons_array_size);
    TEST_ASSERT_EQUAL_UINT8(2, lay.cons_array_count);
    TEST_ASSERT_EQUAL_UINT16(0, lay.cons_array_off);
    TEST_ASSERT_FALSE(lay.cons_bitmap);
}

static void test_consumer_bitmap_layout(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_consumer_bitmap,
                            sizeof(desc_consumer_bitmap), &lay);
    TEST_ASSERT_FALSE(lay.cons_array);
    TEST_ASSERT_TRUE(lay.cons_bitmap);
    /* Bit order must match frame.h: Mute, Vol Up, Vol Down, Play/Pause,
     * Stop, Next, Prev. */
    for (int i = 0; i < 7; i++) {
        TEST_ASSERT_EQUAL_INT(i, lay.cons_bit_off[i]);
    }
}

static void test_report_id_detected(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_report_id(desc_mouse_report_id,
                                            sizeof(desc_mouse_report_id)));
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_report_id,
                            sizeof(desc_mouse_report_id), &lay);
    TEST_ASSERT_EQUAL_INT(0, lay.btn_off);
    TEST_ASSERT_EQUAL_UINT8(3, lay.btn_count);
    TEST_ASSERT_EQUAL_INT(8, lay.x_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.x_size);
    TEST_ASSERT_EQUAL_INT(16, lay.y_off);
}

static void test_truncated_descriptor_is_safe(void)
{
    /* Cut before any Input item: nothing parsed, no crash. */
    hid_layout_t lay;
    hid_parse_report_layout(desc_mouse_16bit, 20, &lay);
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
    /* Cut mid-item (a Usage Minimum with its value byte missing). */
    hid_parse_report_layout(desc_mouse_16bit, 13, &lay);
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
}

static void test_long_item_is_skipped(void)
{
    /* 0xFE long item (2 payload bytes), then a mouse collection. */
    uint8_t desc[] = {0xFE, 0x02, 0x00, 0xAA, 0xBB,
                      0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0xC0};
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc, sizeof(desc), 0x01, 0x02));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc, sizeof(desc), 0x01, 0x06));
}

static void test_consumer_bit_index_table(void)
{
    TEST_ASSERT_EQUAL_INT(0, hid_consumer_bit_index(0xE2)); /* Mute */
    TEST_ASSERT_EQUAL_INT(1, hid_consumer_bit_index(0xE9)); /* Vol Up */
    TEST_ASSERT_EQUAL_INT(2, hid_consumer_bit_index(0xEA)); /* Vol Down */
    TEST_ASSERT_EQUAL_INT(3, hid_consumer_bit_index(0xCD)); /* Play/Pause */
    TEST_ASSERT_EQUAL_INT(4, hid_consumer_bit_index(0xB7)); /* Stop */
    TEST_ASSERT_EQUAL_INT(5, hid_consumer_bit_index(0xB5)); /* Next */
    TEST_ASSERT_EQUAL_INT(6, hid_consumer_bit_index(0xB6)); /* Prev */
    TEST_ASSERT_EQUAL_INT(-1, hid_consumer_bit_index(0x0000));
    TEST_ASSERT_EQUAL_INT(-1, hid_consumer_bit_index(0x1234));
    TEST_ASSERT_EQUAL_INT(-1, hid_consumer_bit_index(0x00E2 + 0x100));
}

static void test_layout_init(void)
{
    hid_layout_t lay;
    memset(&lay, 0xAA, sizeof(lay));
    hid_layout_init(&lay);
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.y_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.w_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.pan_off);
    TEST_ASSERT_EQUAL_UINT8(0, lay.btn_count);
    TEST_ASSERT_FALSE(lay.cons_array);
    TEST_ASSERT_FALSE(lay.cons_bitmap);
    for (int i = 0; i < 7; i++) {
        TEST_ASSERT_EQUAL_INT(-1, lay.cons_bit_off[i]);
    }
    TEST_ASSERT_FALSE(lay.kbd_bitmap);
    TEST_ASSERT_EQUAL_INT(-1, lay.kbd_off);
    TEST_ASSERT_EQUAL_UINT16(0, lay.kbd_count);
    TEST_ASSERT_EQUAL_INT(-1, lay.kbd_mod_off);
}

/*
 * Real-device fixtures (captured Dec 3, 2026): Jason's Corsair K70R
 * keyboard and CST Laser Trackball, byte-exact from usbhid-dump.
 */
static void test_k70_boot_is_keyboard_no_report_id(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_k70_boot,
                                        sizeof(desc_k70_boot), 0x01, 0x06));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc_k70_boot,
                                         sizeof(desc_k70_boot), 0x01, 0x02));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc_k70_boot,
                                         sizeof(desc_k70_boot), 0x0C, 0x01));
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_k70_boot,
                                             sizeof(desc_k70_boot)));
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_boot, sizeof(desc_k70_boot), &lay);
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.y_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.w_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.pan_off);
    /* Boot keyboard: modifiers recorded, but no NKRO bitmap — its keys
     * arrive as an 8-byte array report. */
    TEST_ASSERT_FALSE(lay.kbd_bitmap);
    TEST_ASSERT_EQUAL_INT(-1, lay.kbd_off);
    TEST_ASSERT_EQUAL_UINT16(0, lay.kbd_count);
    TEST_ASSERT_EQUAL_INT(0, lay.kbd_mod_off);
}

static void test_k70_consumer_array_layout(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_k70_consumer,
                                        sizeof(desc_k70_consumer),
                                        0x0C, 0x01));
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_k70_consumer,
                                             sizeof(desc_k70_consumer)));
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_consumer, sizeof(desc_k70_consumer),
                            &lay);
    TEST_ASSERT_TRUE(lay.cons_array);
    TEST_ASSERT_EQUAL_UINT8(16, lay.cons_array_size);
    TEST_ASSERT_EQUAL_UINT8(2, lay.cons_array_count);
    TEST_ASSERT_EQUAL_UINT16(0, lay.cons_array_off);
    TEST_ASSERT_FALSE(lay.cons_bitmap);
}

static void test_k70_nkro_is_keyboard_no_report_id(void)
{
    /* The NKRO bitmap interface: recognised as a keyboard, no report
     * ID. The HOST claims this interface (it is the only one that
     * carries normal keys on the K70R) and converts its reports in
     * hid_nkro_convert — see test_k70_nkro_bitmap_layout. */
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_k70_nkro,
                                        sizeof(desc_k70_nkro), 0x01, 0x06));
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_k70_nkro,
                                             sizeof(desc_k70_nkro)));
}

static void test_k70_nkro_bitmap_layout(void)
{
    hid_layout_t lay;
    hid_parse_report_layout(desc_k70_nkro, sizeof(desc_k70_nkro), &lay);
    TEST_ASSERT_TRUE(lay.kbd_bitmap);
    TEST_ASSERT_EQUAL_INT(8, lay.kbd_off); /* after the 8 modifier bits */
    TEST_ASSERT_EQUAL_UINT16(112, lay.kbd_count);
    TEST_ASSERT_EQUAL_UINT8(0x00, lay.kbd_first_usage);
    TEST_ASSERT_EQUAL_INT(0, lay.kbd_mod_off);
    /* No mouse or consumer fields on a keyboard interface. */
    TEST_ASSERT_EQUAL_INT(-1, lay.btn_off);
    TEST_ASSERT_EQUAL_INT(-1, lay.x_off);
    TEST_ASSERT_FALSE(lay.cons_array);
    TEST_ASSERT_FALSE(lay.cons_bitmap);
}

static void test_cst_trackball_layout(void)
{
    TEST_ASSERT_TRUE(hid_desc_has_usage(desc_cst_trackball,
                                        sizeof(desc_cst_trackball),
                                        0x01, 0x02));
    TEST_ASSERT_FALSE(hid_desc_has_usage(desc_cst_trackball,
                                         sizeof(desc_cst_trackball),
                                         0x01, 0x06));
    TEST_ASSERT_FALSE(hid_desc_has_report_id(desc_cst_trackball,
                                             sizeof(desc_cst_trackball)));
    hid_layout_t lay;
    hid_parse_report_layout(desc_cst_trackball,
                            sizeof(desc_cst_trackball), &lay);
    TEST_ASSERT_EQUAL_INT(0, lay.btn_off);
    TEST_ASSERT_EQUAL_UINT8(5, lay.btn_count);
    TEST_ASSERT_EQUAL_INT(8, lay.x_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.x_size);
    TEST_ASSERT_TRUE(lay.x_signed);
    TEST_ASSERT_EQUAL_INT(16, lay.y_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.y_size);
    TEST_ASSERT_TRUE(lay.y_signed);
    TEST_ASSERT_EQUAL_INT(24, lay.w_off);
    TEST_ASSERT_EQUAL_UINT8(8, lay.w_size);
    TEST_ASSERT_TRUE(lay.w_signed);
    TEST_ASSERT_EQUAL_INT(-1, lay.pan_off);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_keyboard_collection_usage);
    RUN_TEST(test_keyboard_no_report_id);
    RUN_TEST(test_keyboard_layout_has_no_mouse_fields);
    RUN_TEST(test_mouse_16bit_layout);
    RUN_TEST(test_mouse_12bit_layout);
    RUN_TEST(test_consumer_array_layout);
    RUN_TEST(test_consumer_bitmap_layout);
    RUN_TEST(test_report_id_detected);
    RUN_TEST(test_truncated_descriptor_is_safe);
    RUN_TEST(test_long_item_is_skipped);
    RUN_TEST(test_consumer_bit_index_table);
    RUN_TEST(test_layout_init);
    RUN_TEST(test_k70_boot_is_keyboard_no_report_id);
    RUN_TEST(test_k70_consumer_array_layout);
    RUN_TEST(test_k70_nkro_is_keyboard_no_report_id);
    RUN_TEST(test_k70_nkro_bitmap_layout);
    RUN_TEST(test_cst_trackball_layout);
    return UNITY_END();
}
