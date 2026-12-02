/*
 * uart_link.h — UART link to the HOST board (emulator side).
 *
 * The emulator only receives frames from the HOST on this UART (RX GPIO18)
 * and sends LED-state frames back upstream (TX GPIO16).
 */
#pragma once

#include <stdint.h>

#include "driver/uart.h"

#define EMU_UART_NUM UART_NUM_1
#define EMU_UART_RX_GPIO 18
#define EMU_UART_TX_GPIO 16
#define EMU_UART_BAUD 1000000

void uart_link_init(void);

/* Send one FRAME_LED frame with the given LED bitmap upstream. */
void uart_link_send_led(uint8_t led_state);
