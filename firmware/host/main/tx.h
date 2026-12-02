/*
 * tx.h — framed UART transmit path (host side).
 *
 * HID input callbacks enqueue frames; a dedicated TX task writes them to
 * the active side's UART. The TX mutex serialises UART writes with
 * switching (see switch_side): the switch sends release-all to the old
 * side under the mutex, flips the active side, then drops any frames still
 * queued for the old side. The TX task also drops a dequeued frame whose
 * side is no longer active, so a stale keypress can never land after a
 * release-all.
 */
#pragma once

#include <stdint.h>

void tx_init(void);

/* Enqueue a frame for `side` (0 = EMU-A, 1 = EMU-B). Non-blocking. */
void tx_enqueue(uint8_t side, uint8_t type, const uint8_t *payload,
                uint8_t len);

/*
 * Write one frame immediately. Caller must hold the TX mutex
 * (tx_lock/tx_unlock). Used by switch_side for the release-all.
 */
void tx_write_locked(uint8_t side, uint8_t type, const uint8_t *payload,
                     uint8_t len);

void tx_lock(void);
void tx_unlock(void);

/* Drop all queued frames (called during a switch). */
void tx_reset_queue(void);
