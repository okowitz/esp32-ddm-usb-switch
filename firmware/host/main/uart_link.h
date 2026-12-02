/*
 * uart_link.h — the two UART links to the emulator boards (host side).
 *
 * UART1 -> EMU-A : TX GPIO17, RX GPIO16
 * UART2 -> EMU-B : TX GPIO21, RX GPIO15
 * 1 Mbps, 8N1. The emulators send LED-state frames back on the RX lines.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"

#define HOST_UART_A UART_NUM_1
#define HOST_UART_B UART_NUM_2
#define HOST_UART_A_TX_GPIO 17
#define HOST_UART_A_RX_GPIO 16
#define HOST_UART_B_TX_GPIO 21
#define HOST_UART_B_RX_GPIO 15
#define HOST_UART_BAUD 1000000

void uart_link_init(void);

/* Write to one side's UART. `side` is 0 (EMU-A) or 1 (EMU-B). */
void uart_link_write(int side, const uint8_t *data, size_t len);

/* Read from one side's UART, waiting up to `timeout`. Returns bytes read. */
int uart_link_read(int side, uint8_t *buf, size_t len, TickType_t timeout);
