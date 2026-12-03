/*
 * test_frame.c — UART link protocol (frame.h): CRC-8, frame build,
 * byte-at-a-time parser. frame.h is header-only and dependency-free,
 * so these tests exercise the exact code both boards run.
 */
#include <string.h>

#include "frame.h"
#include "unity.h"

/* Feed a buffer through the parser; count completed frames, keep the
 * last one's type/payload/len. */
static int feed_all(link_parser_t *p, const uint8_t *buf, size_t len,
                    uint8_t *type_out, uint8_t *payload_out, uint8_t *len_out)
{
    int n = 0;
    for (size_t i = 0; i < len; i++) {
        if (link_parser_feed(p, buf[i], type_out, payload_out, len_out)) {
            n++;
        }
    }
    return n;
}

void setUp(void) {}
void tearDown(void) {}

static void test_crc8_empty(void)
{
    TEST_ASSERT_EQUAL_UINT8(0x00, link_checksum(NULL, 0));
}

static void test_crc8_check_value(void)
{
    /* CRC-8 (poly 0x07, init 0x00) of "123456789" is 0xF4. */
    TEST_ASSERT_EQUAL_UINT8(0xF4,
                            link_checksum((const uint8_t *)"123456789", 9));
}

static void test_crc8_detects_one_bit(void)
{
    uint8_t a[] = {0xAA, 0x01, 0x08, 0x00};
    uint8_t b[] = {0xAA, 0x01, 0x08, 0x01}; /* one bit flipped */
    TEST_ASSERT_NOT_EQUAL(link_checksum(a, sizeof(a)),
                          link_checksum(b, sizeof(b)));
}

static void test_build_frame_layout(void)
{
    uint8_t payload[] = {0x01, 0x02, 0x03};
    uint8_t out[16] = {0};
    size_t n = link_build_frame(FRAME_MOUSE, payload, 3, out);
    TEST_ASSERT_EQUAL_size_t(7, n);
    TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]); /* sync */
    TEST_ASSERT_EQUAL_UINT8(FRAME_MOUSE, out[1]);
    TEST_ASSERT_EQUAL_UINT8(3, out[2]); /* len */
    TEST_ASSERT_EQUAL_UINT8(0x01, out[3]);
    TEST_ASSERT_EQUAL_UINT8(0x02, out[4]);
    TEST_ASSERT_EQUAL_UINT8(0x03, out[5]);
    TEST_ASSERT_EQUAL_UINT8(link_checksum(out, 6), out[6]);
}

static void test_build_frame_too_long(void)
{
    uint8_t payload[9] = {0};
    uint8_t out[16] = {0xAA};
    TEST_ASSERT_EQUAL_size_t(0, link_build_frame(FRAME_KBD, payload, 9, out));
    TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]); /* untouched on failure */
}

static void test_build_frame_release_zero_len(void)
{
    uint8_t out[8] = {0};
    size_t n = link_build_frame(FRAME_RELEASE, NULL, 0, out);
    TEST_ASSERT_EQUAL_size_t(4, n);
    TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]);
    TEST_ASSERT_EQUAL_UINT8(FRAME_RELEASE, out[1]);
    TEST_ASSERT_EQUAL_UINT8(0, out[2]);
    TEST_ASSERT_EQUAL_UINT8(link_checksum(out, 3), out[3]);
}

static void test_parse_roundtrip_all_types(void)
{
    struct {
        uint8_t type;
        uint8_t payload[8];
        uint8_t len;
    } cases[] = {
        {FRAME_KBD, {0x02, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00}, 8},
        {FRAME_MOUSE, {0x01, 0x10, 0xF0, 0x01, 0x00}, 5},
        {FRAME_RELEASE, {0}, 0},
        {FRAME_CONSUMER, {0x02, 0x00}, 2},
        {FRAME_LED, {0x05}, 1},
    };
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        uint8_t wire[16] = {0};
        size_t n = link_build_frame(cases[c].type, cases[c].payload,
                                    cases[c].len, wire);
        link_parser_t p;
        link_parser_init(&p);
        uint8_t type = 0, payload[8] = {0}, len = 0;
        TEST_ASSERT_EQUAL_INT(
            1, feed_all(&p, wire, n, &type, payload, &len));
        TEST_ASSERT_EQUAL_UINT8(cases[c].type, type);
        TEST_ASSERT_EQUAL_UINT8(cases[c].len, len);
        if (cases[c].len > 0) {
            TEST_ASSERT_EQUAL_UINT8_ARRAY(cases[c].payload, payload,
                                          cases[c].len);
        }
    }
}

static void test_parse_bad_checksum_rejected(void)
{
    uint8_t payload[] = {0x02, 0x00, 0x04};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_KBD, payload, 3, wire);
    wire[n - 1] ^= 0xFF; /* corrupt the checksum */
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(0, feed_all(&p, wire, n, &type, pl, &len));
}

static void test_parse_bad_payload_byte_rejected(void)
{
    uint8_t payload[] = {0x02, 0x00, 0x04};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_KBD, payload, 3, wire);
    wire[4] ^= 0x01; /* corrupt one payload byte */
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(0, feed_all(&p, wire, n, &type, pl, &len));
}

static void test_parse_garbage_before_sync(void)
{
    uint8_t payload[] = {0x01};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_LED, payload, 1, wire);
    uint8_t stream[32];
    uint8_t garbage[] = {0x00, 0xFF, 0x12, 0x55, 0xAB};
    memcpy(stream, garbage, sizeof(garbage));
    memcpy(stream + sizeof(garbage), wire, n);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(
        1, feed_all(&p, stream, sizeof(garbage) + n, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(FRAME_LED, type);
    TEST_ASSERT_EQUAL_UINT8(0x01, pl[0]);
}

static void test_parse_unknown_type_rejected_then_resync(void)
{
    /* 0xAA 0x09 ... : unknown type, then a valid frame. */
    uint8_t payload[] = {0x07};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_LED, payload, 1, wire);
    uint8_t stream[32];
    uint8_t bad[] = {0xAA, 0x09, 0x01, 0x07, 0x00};
    memcpy(stream, bad, sizeof(bad));
    memcpy(stream + sizeof(bad), wire, n);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(
        1, feed_all(&p, stream, sizeof(bad) + n, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(FRAME_LED, type);
}

static void test_parse_oversize_len_rejected_then_resync(void)
{
    uint8_t payload[] = {0x07};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_LED, payload, 1, wire);
    uint8_t stream[32];
    uint8_t bad[] = {0xAA, FRAME_LED, 0x09}; /* len 9 > max 8 */
    memcpy(stream, bad, sizeof(bad));
    memcpy(stream + sizeof(bad), wire, n);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(
        1, feed_all(&p, stream, sizeof(bad) + n, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(FRAME_LED, type);
}

static void test_parse_two_frames_back_to_back(void)
{
    uint8_t w1[16] = {0}, w2[16] = {0};
    uint8_t p1[] = {0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t p2[] = {0x01, 0x7F, 0x81, 0x00, 0x00};
    size_t n1 = link_build_frame(FRAME_KBD, p1, 8, w1);
    size_t n2 = link_build_frame(FRAME_MOUSE, p2, 5, w2);
    uint8_t stream[32];
    memcpy(stream, w1, n1);
    memcpy(stream + n1, w2, n2);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    /* Feed byte by byte, tracking each completed frame. */
    int frames = 0;
    uint8_t first_type = 0, second_type = 0;
    for (size_t i = 0; i < n1 + n2; i++) {
        if (link_parser_feed(&p, stream[i], &type, pl, &len)) {
            frames++;
            if (frames == 1) {
                first_type = type;
            } else if (frames == 2) {
                second_type = type;
            }
        }
    }
    TEST_ASSERT_EQUAL_INT(2, frames);
    TEST_ASSERT_EQUAL_UINT8(FRAME_KBD, first_type);
    TEST_ASSERT_EQUAL_UINT8(FRAME_MOUSE, second_type);
}

static void test_parse_sync_byte_inside_payload(void)
{
    /* A keyboard report whose key code is 0xAA must not resync the
     * parser mid-frame: payload bytes are consumed literally. */
    uint8_t payload[] = {0x00, 0x00, 0xAA, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_KBD, payload, 8, wire);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(1, feed_all(&p, wire, n, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(0xAA, pl[2]);
}

static void test_parse_partial_then_complete(void)
{
    uint8_t payload[] = {0x02, 0x00};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_CONSUMER, payload, 2, wire);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(0, feed_all(&p, wire, 3, &type, pl, &len));
    TEST_ASSERT_EQUAL_INT(1, feed_all(&p, wire + 3, n - 3, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(FRAME_CONSUMER, type);
    TEST_ASSERT_EQUAL_UINT8(0x02, pl[0]);
}

static void test_parse_corrupt_then_valid(void)
{
    uint8_t payload[] = {0x02, 0x00, 0x04};
    uint8_t wire[16] = {0};
    size_t n = link_build_frame(FRAME_KBD, payload, 3, wire);
    wire[n - 1] ^= 0xFF; /* corrupt first frame's checksum */
    uint8_t wire2[16] = {0};
    size_t n2 = link_build_frame(FRAME_KBD, payload, 3, wire2);
    uint8_t stream[32];
    memcpy(stream, wire, n);
    memcpy(stream + n, wire2, n2);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, pl[8] = {0}, len = 0;
    TEST_ASSERT_EQUAL_INT(1, feed_all(&p, stream, n + n2, &type, pl, &len));
    TEST_ASSERT_EQUAL_UINT8(FRAME_KBD, type);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc8_empty);
    RUN_TEST(test_crc8_check_value);
    RUN_TEST(test_crc8_detects_one_bit);
    RUN_TEST(test_build_frame_layout);
    RUN_TEST(test_build_frame_too_long);
    RUN_TEST(test_build_frame_release_zero_len);
    RUN_TEST(test_parse_roundtrip_all_types);
    RUN_TEST(test_parse_bad_checksum_rejected);
    RUN_TEST(test_parse_bad_payload_byte_rejected);
    RUN_TEST(test_parse_garbage_before_sync);
    RUN_TEST(test_parse_unknown_type_rejected_then_resync);
    RUN_TEST(test_parse_oversize_len_rejected_then_resync);
    RUN_TEST(test_parse_two_frames_back_to_back);
    RUN_TEST(test_parse_sync_byte_inside_payload);
    RUN_TEST(test_parse_partial_then_complete);
    RUN_TEST(test_parse_corrupt_then_valid);
    return UNITY_END();
}
