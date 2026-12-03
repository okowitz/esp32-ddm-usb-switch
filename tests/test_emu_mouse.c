/*
 * test_emu_mouse.c — emulator mouse-delta folding (emu_mouse.c).
 *
 * When a mouse report has not gone out yet, the next frame's deltas
 * are folded into the pending report instead of replacing it, so no
 * movement is lost to a busy endpoint. These tests pin down the
 * folding rules: buttons take the newest state, deltas sum, and
 * repeated folding in one direction clamps at +/-127 instead of
 * wrapping around.
 */
#include <string.h>

#include "emu_mouse.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_fold_basic(void)
{
    uint8_t pending[5] = {0x01, 10, (uint8_t)-5, 2, 0};
    uint8_t incoming[5] = {0x02, 20, 3, (uint8_t)-1, 4};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(
        ((uint8_t[]){0x02, 30, (uint8_t)-2, 1, 4}), pending, 5);
}

static void test_fold_repeated_same_direction(void)
{
    uint8_t pending[5] = {0, 0, 0, 0, 0};
    uint8_t step[5] = {0, 100, 0, 0, 0};
    emu_mouse_fold(pending, step); /* 100 */
    TEST_ASSERT_EQUAL_INT8(100, (int8_t)pending[1]);
    emu_mouse_fold(pending, step); /* 200 -> clamped */
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[1]);
    emu_mouse_fold(pending, step); /* stays clamped */
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[1]);
}

static void test_fold_opposite_directions_cancel(void)
{
    uint8_t pending[5] = {0, 0, 0, 0, 0};
    uint8_t plus[5] = {0, 50, 0, 0, 0};
    uint8_t minus[5] = {0, (uint8_t)-50, 0, 0, 0};
    emu_mouse_fold(pending, plus);
    emu_mouse_fold(pending, minus);
    TEST_ASSERT_EQUAL_INT8(0, (int8_t)pending[1]);

    uint8_t p30[5] = {0, 30, 0, 0, 0};
    uint8_t m50[5] = {0, (uint8_t)-50, 0, 0, 0};
    emu_mouse_fold(pending, p30);
    emu_mouse_fold(pending, m50);
    TEST_ASSERT_EQUAL_INT8(-20, (int8_t)pending[1]);
}

static void test_fold_clamps_positive(void)
{
    /* 127 + 127 summed in int8 would wrap to -2; the widened
     * accumulator keeps it at the clamp. */
    uint8_t pending[5] = {0, 127, 0, 0, 0};
    uint8_t incoming[5] = {0, 127, 0, 0, 0};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[1]);
}

static void test_fold_clamps_negative(void)
{
    /* -127 + -127 summed in int8 would wrap to +2. */
    uint8_t pending[5] = {0, (uint8_t)-127, 0, 0, 0};
    uint8_t incoming[5] = {0, (uint8_t)-127, 0, 0, 0};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_INT8(-127, (int8_t)pending[1]);
}

static void test_fold_repeated_extreme_no_wrap(void)
{
    uint8_t pending[5] = {0, 0, 0, 0, 0};
    uint8_t big[5] = {0, 127, 0, 0, 0};
    for (int i = 0; i < 10; i++) {
        emu_mouse_fold(pending, big);
    }
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[1]);

    memset(pending, 0, sizeof(pending));
    uint8_t small[5] = {0, (uint8_t)-127, 0, 0, 0};
    for (int i = 0; i < 10; i++) {
        emu_mouse_fold(pending, small);
    }
    TEST_ASSERT_EQUAL_INT8(-127, (int8_t)pending[1]);
}

static void test_fold_wheel_and_pan(void)
{
    uint8_t pending[5] = {0, 0, 0, 5, (uint8_t)-3};
    uint8_t incoming[5] = {0, 0, 0, 5, (uint8_t)-3};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_INT8(10, (int8_t)pending[3]);
    TEST_ASSERT_EQUAL_INT8(-6, (int8_t)pending[4]);

    /* Wheel and pan clamp independently of each other. */
    uint8_t wbig[5] = {0, 0, 0, 127, 0};
    emu_mouse_fold(pending, wbig);
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[3]);
    TEST_ASSERT_EQUAL_INT8(-6, (int8_t)pending[4]);
}

static void test_fold_wheel_negative_cancels(void)
{
    uint8_t pending[5] = {0, 0, 0, 0, 0};
    uint8_t up[5] = {0, 0, 0, 20, 0};
    uint8_t down[5] = {0, 0, 0, (uint8_t)-20, 0};
    emu_mouse_fold(pending, up);
    emu_mouse_fold(pending, down);
    TEST_ASSERT_EQUAL_INT8(0, (int8_t)pending[3]);
}

static void test_fold_buttons_newest_wins(void)
{
    /* A button held in the pending report but released in the new
     * one must clear — buttons are state, not deltas. */
    uint8_t pending[5] = {0x05, 0, 0, 0, 0};
    uint8_t incoming[5] = {0x02, 0, 0, 0, 0};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_UINT8(0x02, pending[0]);

    uint8_t release[5] = {0x00, 0, 0, 0, 0};
    emu_mouse_fold(pending, release);
    TEST_ASSERT_EQUAL_UINT8(0x00, pending[0]);
}

static void test_fold_identity(void)
{
    uint8_t pending[5] = {0x03, 12, (uint8_t)-7, 1, (uint8_t)-1};
    uint8_t zero[5] = {0x03, 0, 0, 0, 0};
    emu_mouse_fold(pending, zero);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(
        ((uint8_t[]){0x03, 12, (uint8_t)-7, 1, (uint8_t)-1}), pending, 5);
}

static void test_fold_axes_independent(void)
{
    /* X clamping must not touch Y. */
    uint8_t pending[5] = {0, 100, (uint8_t)-5, 0, 0};
    uint8_t incoming[5] = {0, 100, 0, 0, 0};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_INT8(127, (int8_t)pending[1]);
    TEST_ASSERT_EQUAL_INT8(-5, (int8_t)pending[2]);
}

static void test_fold_dy_clamps_negative(void)
{
    uint8_t pending[5] = {0, 0, (uint8_t)-100, 0, 0};
    uint8_t incoming[5] = {0, 0, (uint8_t)-100, 0, 0};
    emu_mouse_fold(pending, incoming);
    TEST_ASSERT_EQUAL_INT8(-127, (int8_t)pending[2]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fold_basic);
    RUN_TEST(test_fold_repeated_same_direction);
    RUN_TEST(test_fold_opposite_directions_cancel);
    RUN_TEST(test_fold_clamps_positive);
    RUN_TEST(test_fold_clamps_negative);
    RUN_TEST(test_fold_repeated_extreme_no_wrap);
    RUN_TEST(test_fold_wheel_and_pan);
    RUN_TEST(test_fold_wheel_negative_cancels);
    RUN_TEST(test_fold_buttons_newest_wins);
    RUN_TEST(test_fold_identity);
    RUN_TEST(test_fold_axes_independent);
    RUN_TEST(test_fold_dy_clamps_negative);
    return UNITY_END();
}
