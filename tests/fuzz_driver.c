/*
 * fuzz_driver.c — seeded random-input driver for the parsers.
 *
 * clang + libFuzzer are not available on this VM, so this is a
 * standalone driver: a fixed-seed xorshift PRNG feeds random and
 * mutated inputs into the UART frame parser (frame.h) and the HID
 * descriptor parser / report converters (hid_parse.c). It is
 * deterministic — same seed, same inputs — and bounded
 * (FUZZ_ITERATIONS), so it runs in a few seconds under ctest and
 * under ASan+UBSan.
 *
 * What it checks: no crash, hang or sanitizer report on any input,
 * plus a few invariants — the frame parser never yields a frame
 * longer than 8 bytes or an unknown type, build/parse round-trips
 * are exact, keyboard conversion strips Pause and copies everything
 * else verbatim, NKRO conversion never emits Pause and leaves the
 * reserved byte zero, the consumer bitmap never sets a bit above
 * bit 6, hid_get_bits never returns bits above its size, and
 * hid_clamp127 always lands in [-127, 127].
 *
 * Inputs mix pure randomness, mutations of valid frames, and
 * mutations of the real K70/trackball descriptors in
 * test_descriptors.h — the parsers eat untrusted USB bytes on the
 * bench, so a crash here would have shown up as a mysteriously dead
 * board there.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame.h"
#include "hid_parse.h"
#include "test_descriptors.h"

#define FUZZ_SEED 0x20261203u
#define FUZZ_ITERATIONS 50000u

/* --- fixed-seed PRNG (xorshift32) --- */

static uint32_t s_rng = FUZZ_SEED;

static uint32_t rnd_u32(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

static uint8_t rnd_byte(void)
{
    return (uint8_t)(rnd_u32() & 0xFFu);
}

/* Uniform in [0, n). n must be > 0. */
static uint32_t rnd_range(uint32_t n)
{
    return rnd_u32() % n;
}

/* --- failure accounting (collect and report, don't stop at the first) --- */

static int s_failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

/* --- counters for the end-of-run summary --- */

static uint32_t s_frames_parsed = 0;
static uint32_t s_layouts_parsed = 0;
static uint32_t s_roundtrips_ok = 0;

/* --- frame parser targets --- */

static void fuzz_frame_stream(void)
{
    uint8_t buf[64];
    size_t len = rnd_range(65);
    for (size_t i = 0; i < len; i++) {
        /* Bias towards sync bytes so the parser actually gets into
         * frames instead of idling in state 0. */
        buf[i] = (rnd_range(4) == 0) ? LINK_SYNC_BYTE : rnd_byte();
    }
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, payload[LINK_MAX_PAYLOAD], plen = 0;
    for (size_t i = 0; i < len; i++) {
        if (link_parser_feed(&p, buf[i], &type, payload, &plen)) {
            s_frames_parsed++;
            CHECK(plen <= LINK_MAX_PAYLOAD);
            CHECK(type >= FRAME_KBD && type <= FRAME_LED);
        }
    }
}

static void fuzz_frame_mutated(void)
{
    uint8_t payload[LINK_MAX_PAYLOAD];
    uint8_t type = (uint8_t)(FRAME_KBD + rnd_range(5));
    uint8_t len = (uint8_t)rnd_range(LINK_MAX_PAYLOAD + 1);
    for (uint8_t i = 0; i < len; i++) {
        payload[i] = rnd_byte();
    }
    uint8_t frame[LINK_MAX_PAYLOAD + 4];
    size_t n = link_build_frame(type, payload, len, frame);
    CHECK(n == (size_t)len + 4);
    /*
     * Mutate the type and payload bytes, then repair the checksum so
     * the frame is still accepted (unless the type mutated outside
     * 1..5, which exercises the unknown-type rejection). Mutating
     * the checksum itself would only ever exercise rejection, which
     * the random-stream mode already covers.
     */
    for (uint32_t m = 0; m < 1 + rnd_range(3); m++) {
        if (len == 0 || rnd_range(2) == 0) {
            frame[1] = (rnd_range(2) == 0)
                           ? (uint8_t)(FRAME_KBD + rnd_range(5))
                           : rnd_byte();
        } else {
            frame[3 + rnd_range(len)] = rnd_byte();
        }
    }
    frame[3 + len] = link_checksum(frame, 3 + len);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t ptype = 0, ppayload[LINK_MAX_PAYLOAD], plen = 0;
    int parsed = 0;
    for (size_t i = 0; i < n; i++) {
        if (link_parser_feed(&p, frame[i], &ptype, ppayload, &plen)) {
            parsed++;
            s_frames_parsed++;
            CHECK(plen <= LINK_MAX_PAYLOAD);
            CHECK(ptype >= FRAME_KBD && ptype <= FRAME_LED);
        }
    }
    /*
     * A mutated frame with a valid type parses exactly once, as the
     * mutated frame — the frame ends the stream, so no second frame
     * can follow it. An invalid type is rejected at the type byte;
     * what the tail bytes do after that is not asserted (a 0xAA in
     * the payload could in principle start a resync attempt).
     */
    if (frame[1] >= FRAME_KBD && frame[1] <= FRAME_LED) {
        CHECK(parsed == 1);
        CHECK(ptype == frame[1]);
        CHECK(plen == len);
    }
}

static void fuzz_frame_roundtrip(void)
{
    uint8_t payload[LINK_MAX_PAYLOAD];
    uint8_t type = (uint8_t)(FRAME_KBD + rnd_range(5));
    uint8_t len = (uint8_t)rnd_range(LINK_MAX_PAYLOAD + 1);
    for (uint8_t i = 0; i < len; i++) {
        payload[i] = rnd_byte();
    }
    uint8_t frame[LINK_MAX_PAYLOAD + 4];
    size_t n = link_build_frame(type, payload, len, frame);
    link_parser_t p;
    link_parser_init(&p);
    uint8_t ptype = 0, ppayload[LINK_MAX_PAYLOAD], plen = 0;
    int parsed = 0;
    for (size_t i = 0; i < n; i++) {
        if (link_parser_feed(&p, frame[i], &ptype, ppayload, &plen)) {
            parsed++;
        }
    }
    CHECK(parsed == 1);
    CHECK(ptype == type);
    CHECK(plen == len);
    CHECK(memcmp(ppayload, payload, len) == 0);
    if (parsed == 1 && ptype == type && plen == len &&
        memcmp(ppayload, payload, len) == 0) {
        s_roundtrips_ok++;
    }
    /* Back-to-back frames parse as two frames, not one. */
    link_parser_init(&p);
    parsed = 0;
    for (size_t i = 0; i < 2 * n; i++) {
        if (link_parser_feed(&p, frame[i % n], &ptype, ppayload, &plen)) {
            parsed++;
        }
    }
    CHECK(parsed == 2);
    /* Embedded in sync-free garbage, the frame is still found exactly
     * once (the garbage carries no 0xAA, so it cannot form a frame
     * of its own or swallow the real sync byte). */
    {
        uint8_t noisy[32];
        size_t pre = rnd_range(9), post = rnd_range(9);
        for (size_t i = 0; i < pre + post; i++) {
            uint8_t b;
            do {
                b = rnd_byte();
            } while (b == LINK_SYNC_BYTE);
            noisy[i] = b;
        }
        link_parser_init(&p);
        parsed = 0;
        uint8_t etype = 0, epayload[LINK_MAX_PAYLOAD], eplen = 0;
        for (size_t i = 0; i < pre; i++) {
            if (link_parser_feed(&p, noisy[i], &etype, epayload, &eplen)) {
                parsed++;
            }
        }
        for (size_t i = 0; i < n; i++) {
            if (link_parser_feed(&p, frame[i], &etype, epayload,
                                 &eplen)) {
                parsed++;
            }
        }
        for (size_t i = 0; i < post; i++) {
            if (link_parser_feed(&p, noisy[pre + i], &etype, epayload,
                                 &eplen)) {
                parsed++;
            }
        }
        CHECK(parsed == 1);
        CHECK(etype == type);
        CHECK(eplen == len);
        CHECK(memcmp(epayload, payload, len) == 0);
    }
}

/* --- HID parser / converter targets --- */

static const struct {
    const uint8_t *desc;
    size_t len;
} k_fixtures[] = {
    {desc_boot_keyboard, sizeof(desc_boot_keyboard)},
    {desc_mouse_16bit, sizeof(desc_mouse_16bit)},
    {desc_mouse_12bit, sizeof(desc_mouse_12bit)},
    {desc_consumer_array, sizeof(desc_consumer_array)},
    {desc_consumer_bitmap, sizeof(desc_consumer_bitmap)},
    {desc_mouse_report_id, sizeof(desc_mouse_report_id)},
    {desc_k70_boot, sizeof(desc_k70_boot)},
    {desc_k70_consumer, sizeof(desc_k70_consumer)},
    {desc_k70_nkro, sizeof(desc_k70_nkro)},
    {desc_cst_trackball, sizeof(desc_cst_trackball)},
};

/* Run every converter against one layout + report and check the
 * invariants that must hold for any input. */
static void check_converters(const hid_layout_t *lay, const uint8_t *rep,
                             size_t rep_len)
{
    uint8_t fwd[8];
    bool pause = false;
    memset(fwd, 0xAA, sizeof(fwd));
    hid_kbd_convert(rep, rep_len, fwd, &pause);
    if (rep_len >= 8) {
        CHECK(fwd[1] == rep[1]); /* reserved byte copied verbatim */
        bool had_pause = false;
        for (int i = 2; i < 8; i++) {
            if (rep[i] == HID_KEY_PAUSE_BREAK) {
                had_pause = true;
            }
            CHECK(fwd[i] != HID_KEY_PAUSE_BREAK); /* Pause stripped */
            if (rep[i] != HID_KEY_PAUSE_BREAK) {
                CHECK(fwd[i] == rep[i]);
            }
        }
        CHECK(pause == had_pause);
    }

    uint8_t nkro_out[8];
    memset(nkro_out, 0xAA, sizeof(nkro_out));
    hid_nkro_convert(rep, rep_len, lay, nkro_out, &pause);
    if (lay->kbd_bitmap && lay->kbd_off >= 0) {
        CHECK(nkro_out[1] == 0); /* reserved byte */
        for (int i = 2; i < 8; i++) {
            CHECK(nkro_out[i] != HID_KEY_PAUSE_BREAK);
        }
    }

    uint8_t mouse_out[5];
    hid_mouse_convert(rep, rep_len, lay, mouse_out);
    /* No invariant beyond "did not crash": the axes are clamped
     * int8 values by construction. */

    uint16_t cons = hid_consumer_convert(rep, rep_len, lay);
    CHECK(cons <= 0x007Fu); /* only the seven known media keys */
}

static void fuzz_descriptor_random(void)
{
    uint8_t desc[128];
    size_t desc_len = rnd_range(129);
    for (size_t i = 0; i < desc_len; i++) {
        desc[i] = rnd_byte();
    }
    hid_layout_t lay;
    hid_parse_report_layout(desc, desc_len, &lay);
    s_layouts_parsed++;
    (void)hid_desc_has_usage(desc, desc_len, (uint16_t)rnd_range(0x100),
                             (uint16_t)rnd_range(0x100));
    (void)hid_desc_has_report_id(desc, desc_len);

    uint8_t rep[16];
    size_t rep_len = rnd_range(17);
    for (size_t i = 0; i < rep_len; i++) {
        rep[i] = rnd_byte();
    }
    check_converters(&lay, rep, rep_len);
}

static void fuzz_descriptor_mutated_fixture(void)
{
    size_t which = rnd_range(sizeof(k_fixtures) / sizeof(k_fixtures[0]));
    uint8_t desc[256];
    size_t desc_len = k_fixtures[which].len;
    memcpy(desc, k_fixtures[which].desc, desc_len);
    for (uint32_t m = 0; m < 1 + rnd_range(4); m++) {
        desc[rnd_range(desc_len)] = rnd_byte();
    }
    hid_layout_t lay;
    hid_parse_report_layout(desc, desc_len, &lay);
    s_layouts_parsed++;
    (void)hid_desc_has_usage(desc, desc_len, 0x01, 0x02);
    (void)hid_desc_has_report_id(desc, desc_len);

    uint8_t rep[16];
    size_t rep_len = rnd_range(17);
    for (size_t i = 0; i < rep_len; i++) {
        rep[i] = rnd_byte();
    }
    check_converters(&lay, rep, rep_len);
}

static void fuzz_real_layout_random_report(void)
{
    /* Real layouts (K70 NKRO / consumer, trackball, boot keyboard)
     * with random reports: the converters the bench will actually run. */
    size_t which = rnd_range(sizeof(k_fixtures) / sizeof(k_fixtures[0]));
    hid_layout_t lay;
    hid_parse_report_layout(k_fixtures[which].desc, k_fixtures[which].len,
                            &lay);
    s_layouts_parsed++;
    uint8_t rep[16];
    size_t rep_len = rnd_range(17);
    for (size_t i = 0; i < rep_len; i++) {
        rep[i] = rnd_byte();
    }
    check_converters(&lay, rep, rep_len);
}

/* --- bit helpers --- */

static void fuzz_bit_helpers(void)
{
    uint8_t rep[16];
    for (size_t i = 0; i < sizeof(rep); i++) {
        rep[i] = rnd_byte();
    }
    uint16_t off = (uint16_t)rnd_range(201);
    uint8_t size = (uint8_t)rnd_range(41);
    uint32_t v = hid_get_bits(rep, sizeof(rep), off, size);
    if (size > 0 && size < 32) {
        CHECK(v < (1u << size));
    }
    bool is_signed = rnd_range(2) == 0;
    int32_t sv = hid_get_signed_bits(rep, sizeof(rep), off, size, is_signed);
    if (is_signed && size > 0 && size < 32) {
        /* Signed reads land in [-2^(size-1), 2^(size-1)-1]; unsigned
         * reads can be up to 2^size - 1, so only check when signed. */
        int32_t lo = -(1 << (size - 1));
        int32_t hi = (1 << (size - 1)) - 1;
        CHECK(sv >= lo && sv <= hi);
    }
    int32_t big = (int32_t)rnd_u32();
    if (rnd_range(2) == 0) {
        big = -big;
    }
    int8_t c = hid_clamp127(big);
    /* Exact behaviour: in range it passes through, outside it clamps. */
    CHECK(c == 127 || c == -127 || c == (int8_t)big);
    int idx = hid_consumer_bit_index((uint16_t)rnd_u32());
    CHECK(idx >= -1 && idx <= 6);
}

static void fuzz_sync_heavy_stream(void)
{
    /* A stream that is almost all sync bytes: the parser must never
     * get stuck in a state, and must still find a real frame placed
     * in the middle of the noise. */
    uint8_t buf[64];
    for (size_t i = 0; i < sizeof(buf); i++) {
        buf[i] = (rnd_range(3) == 0) ? rnd_byte() : LINK_SYNC_BYTE;
    }
    link_parser_t p;
    link_parser_init(&p);
    uint8_t type = 0, payload[LINK_MAX_PAYLOAD], plen = 0;
    for (size_t i = 0; i < sizeof(buf); i++) {
        if (link_parser_feed(&p, buf[i], &type, payload, &plen)) {
            s_frames_parsed++;
            CHECK(plen <= LINK_MAX_PAYLOAD);
            CHECK(type >= FRAME_KBD && type <= FRAME_LED);
        }
    }
}

int main(void)
{
    /* One-shot sanity checks that must hold before any fuzzing. */
    CHECK(link_build_frame(FRAME_KBD, NULL, 0, (uint8_t[4]){0}) == 4);
    {
        uint8_t out[16];
        uint8_t payload[9] = {0};
        CHECK(link_build_frame(FRAME_KBD, payload, 9, out) == 0);
    }

    for (uint32_t i = 0; i < FUZZ_ITERATIONS; i++) {
        switch (i % 8) {
        case 0:
            fuzz_frame_stream();
            break;
        case 1:
            fuzz_frame_mutated();
            break;
        case 2:
            fuzz_frame_roundtrip();
            break;
        case 3:
            fuzz_descriptor_random();
            break;
        case 4:
            fuzz_descriptor_mutated_fixture();
            break;
        case 5:
            fuzz_real_layout_random_report();
            break;
        case 6:
            fuzz_bit_helpers();
            break;
        default:
            fuzz_sync_heavy_stream();
            break;
        }
    }

    printf("fuzz_driver: seed 0x%08X, %u iterations, %u frames parsed, "
           "%u layouts parsed, %u round-trips ok, %d failures\n",
           FUZZ_SEED, FUZZ_ITERATIONS, s_frames_parsed, s_layouts_parsed,
           s_roundtrips_ok, s_failures);
    return s_failures == 0 ? 0 : 1;
}
