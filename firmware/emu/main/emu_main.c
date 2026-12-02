/*
 * emu_main.c — emulator board firmware.
 *
 * One firmware, flashed identically onto both emulator boards. Each board
 * presents a composite USB HID device (boot keyboard + mouse + consumer
 * control) to its PC and stays enumerated forever. It receives HID reports
 * as framed packets over UART from the HOST board and forwards them to the
 * PC. When inactive it simply answers USB polls; TinyUSB does that on its
 * own, which is the whole no-re-enumeration trick.
 *
 * UART frames: [0xAA][type][len][payload...][checksum], see frame.h.
 */
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tusb.h"

#include "frame.h"
#include "hid_descriptors.h"
#include "uart_link.h"

static const char *TAG = "emu";

static uint8_t s_kbd_report[8] = {0};
static uint8_t s_mouse_report[5] = {0};
static uint8_t s_consumer_report[2] = {0};

/* Re-send the current state of all three reports (used by release-all). */
static void send_all_reports(void)
{
    if (tud_hid_n_ready(ITF_KEYBOARD)) {
        tud_hid_n_report(ITF_KEYBOARD, 0, s_kbd_report, sizeof(s_kbd_report));
    }
    if (tud_hid_n_ready(ITF_MOUSE)) {
        tud_hid_n_report(ITF_MOUSE, 0, s_mouse_report, sizeof(s_mouse_report));
    }
    if (tud_hid_n_ready(ITF_CONSUMER)) {
        tud_hid_n_report(ITF_CONSUMER, 0, s_consumer_report,
                         sizeof(s_consumer_report));
    }
}

static void handle_frame(uint8_t type, const uint8_t *payload, uint8_t len)
{
    switch (type) {
    case FRAME_KBD:
        if (len < 8) {
            return;
        }
        memcpy(s_kbd_report, payload, 8);
        if (tud_hid_n_ready(ITF_KEYBOARD)) {
            tud_hid_n_report(ITF_KEYBOARD, 0, s_kbd_report, 8);
        }
        break;
    case FRAME_MOUSE:
        if (len < 5) {
            return;
        }
        memcpy(s_mouse_report, payload, 5);
        if (tud_hid_n_ready(ITF_MOUSE)) {
            tud_hid_n_report(ITF_MOUSE, 0, s_mouse_report, 5);
        }
        break;
    case FRAME_CONSUMER:
        if (len < 2) {
            return;
        }
        memcpy(s_consumer_report, payload, 2);
        if (tud_hid_n_ready(ITF_CONSUMER)) {
            tud_hid_n_report(ITF_CONSUMER, 0, s_consumer_report, 2);
        }
        break;
    case FRAME_RELEASE:
        /* Clear every report, then tell the PC. No stuck keys. */
        memset(s_kbd_report, 0, sizeof(s_kbd_report));
        memset(s_mouse_report, 0, sizeof(s_mouse_report));
        memset(s_consumer_report, 0, sizeof(s_consumer_report));
        send_all_reports();
        break;
    default:
        /* Unknown frame type (e.g. FRAME_LED, which only flows upstream). */
        break;
    }
}

static void uart_task(void *arg)
{
    (void)arg;
    uint8_t buf[64];
    link_parser_t parser;
    link_parser_init(&parser);

    for (;;) {
        int n = uart_read_bytes(EMU_UART_NUM, buf, sizeof(buf),
                                pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            uint8_t type;
            uint8_t payload[LINK_MAX_PAYLOAD];
            uint8_t len;
            if (link_parser_feed(&parser, buf[i], &type, payload, &len)) {
                handle_frame(type, payload, len);
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "emu starting");

    uart_link_init();

    const tinyusb_config_t tusb_cfg = {
        .device_descriptor = NULL, /* default: VID/PID from menuconfig */
        .string_descriptor = NULL, /* default strings from menuconfig */
        .external_phy = false,     /* internal USB PHY */
        .configuration_descriptor = hid_config_desc,
    };
    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));
    ESP_LOGI(TAG, "USB device installed (keyboard + mouse + consumer)");

    xTaskCreate(uart_task, "uart_rx", 4096, NULL, 5, NULL);
}
