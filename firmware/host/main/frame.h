/*
 * frame.h — UART link protocol shared by the HOST and EMU boards.
 *
 * Frame format on the wire (all multi-byte values little-endian):
 *   [0xAA] [type] [len] [payload ...] [checksum]
 *   checksum = CRC-8 (poly 0x07, init 0x00) over every preceding byte
 *   in the frame (0xAA, type, len, payload). len is the payload length
 *   in bytes (0..8).
 *
 * Frame types:
 *   0x01 keyboard : 8-byte boot keyboard report (modifier, reserved, 6 keys)
 *   0x02 mouse    : 5-byte mouse report [buttons, dx, dy, wheel, pan]
 *   0x03 release  : no payload — release every key/button on that side
 *   0x04 consumer : 2-byte consumer bitmap (media keys, see below)
 *   0x05 led      : 1-byte LED bitmap, EMU -> HOST only
 *                   bit0 Num Lock, bit1 Caps Lock, bit2 Scroll Lock
 *
 * Consumer bitmap bit order (must match the order the usages are listed in
 * the emulator's consumer report descriptor):
 *   bit0 Mute 0xE2, bit1 Vol Up 0xE9, bit2 Vol Down 0xEA,
 *   bit3 Play/Pause 0xCD, bit4 Stop 0xB7, bit5 Next 0xB5, bit6 Prev 0xB6,
 *   bits 7..15 reserved (0).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINK_SYNC_BYTE 0xAA
#define LINK_MAX_PAYLOAD 8

#define FRAME_KBD 0x01
#define FRAME_MOUSE 0x02
#define FRAME_RELEASE 0x03
#define FRAME_CONSUMER 0x04
#define FRAME_LED 0x05

/* CRC-8 (poly 0x07, init 0x00) over `len` bytes. Stronger than the old
 * 1-byte XOR: catches all single-bit errors and burst errors up to 8
 * bits, so a corrupted frame is (almost) never accepted as valid. */
static inline uint8_t link_checksum(const uint8_t *data, size_t len)
{
    uint8_t c = 0;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (uint8_t k = 0; k < 8; k++) {
            c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x07) : (uint8_t)(c << 1);
        }
    }
    return c;
}

/*
 * Build one frame into `out`. Returns the frame length (payload len + 4),
 * or 0 if the payload is too large. `out` must hold at least len + 4 bytes.
 */
static inline size_t link_build_frame(uint8_t type, const uint8_t *payload,
                                      uint8_t len, uint8_t *out)
{
    if (len > LINK_MAX_PAYLOAD) {
        return 0;
    }
    out[0] = LINK_SYNC_BYTE;
    out[1] = type;
    out[2] = len;
    if (len > 0 && payload != NULL) {
        memcpy(&out[3], payload, len);
    }
    out[3 + len] = link_checksum(out, 3 + len);
    return (size_t)len + 4;
}

/* Byte-at-a-time frame parser. Resynchronises on the sync byte. */
typedef struct {
    uint8_t state; /* 0=sync 1=type 2=len 3=payload 4=checksum */
    uint8_t type;
    uint8_t len;
    uint8_t pos;
    uint8_t payload[LINK_MAX_PAYLOAD];
} link_parser_t;

static inline void link_parser_init(link_parser_t *p)
{
    memset(p, 0, sizeof(*p));
}

/*
 * Feed one byte. Returns true when a complete, valid frame was parsed;
 * on true, *type_out / *payload_out / *len_out hold the frame. The payload
 * buffer is valid until the next successful parse.
 */
static inline bool link_parser_feed(link_parser_t *p, uint8_t b,
                                    uint8_t *type_out, uint8_t *payload_out,
                                    uint8_t *len_out)
{
    switch (p->state) {
    case 0: /* sync */
        if (b == LINK_SYNC_BYTE) {
            p->state = 1;
        }
        return false;
    case 1: /* type */
        if (b < FRAME_KBD || b > FRAME_LED) {
            /* Unknown type: abandon the frame immediately instead of
             * waiting for `len` payload bytes. A stray 0xAA in noise
             * could itself be the start of a real frame, so treat it
             * as a sync byte. */
            p->state = (b == LINK_SYNC_BYTE) ? 1 : 0;
            return false;
        }
        p->type = b;
        p->state = 2;
        return false;
    case 2: /* len */
        if (b > LINK_MAX_PAYLOAD) {
            /* Bad length: abandon frame, resync. The length byte itself
             * could be a sync byte if the stream slipped. */
            p->state = (b == LINK_SYNC_BYTE) ? 1 : 0;
            return false;
        }
        p->len = b;
        p->pos = 0;
        p->state = (b == 0) ? 4 : 3;
        return false;
    case 3: /* payload */
        p->payload[p->pos++] = b;
        if (p->pos >= p->len) {
            p->state = 4;
        }
        return false;
    case 4: /* checksum */
        p->state = 0;
        {
            uint8_t frame[3 + LINK_MAX_PAYLOAD];
            frame[0] = LINK_SYNC_BYTE;
            frame[1] = p->type;
            frame[2] = p->len;
            memcpy(&frame[3], p->payload, p->len);
            if (link_checksum(frame, 3 + p->len) == b) {
                *type_out = p->type;
                *len_out = p->len;
                memcpy(payload_out, p->payload, p->len);
                return true;
            }
        }
        return false;
    default:
        p->state = 0;
        return false;
    }
}
