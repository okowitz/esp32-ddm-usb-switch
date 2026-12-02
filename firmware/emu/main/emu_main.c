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
 * No report is ever silently dropped: every report is stored and marked
 * dirty, and dirty reports are (re)tried whenever an endpoint becomes
 * ready — immediately on arrival, and again from
 * tud_hid_report_complete_cb when a transfer finishes. Mouse deltas that
 * arrive while the endpoint is busy are folded into the pending report,
 * so no movement is lost; a key-up or release-all can never be lost to
 * a busy endpoint.
 *
 * UART frames: [0xAA][type][len][payload...][checksum], see frame.h.
 */
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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

/* Set when a report holds state the PC has not received yet. */
static bool s_kbd_dirty, s_mouse_dirty, s_consumer_dirty;

/* Guards the reports + dirty flags: uart_task writes them, the TinyUSB
 * task retries them from tud_hid_report_complete_cb. */
static SemaphoreHandle_t s_report_mutex;

static int8_t clamp127(int16_t v)
{
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return (int8_t)v;
}

/*
 * Try to send every dirty report whose endpoint is ready. Caller must
 * hold s_report_mutex.
 */
static void flush_reports_locked(void)
{
    if (s_kbd_dirty && tud_hid_n_ready(ITF_KEYBOARD)) {
        tud_hid_n_report(ITF_KEYBOARD, 0, s_kbd_report, sizeof(s_kbd_report));
        s_kbd_dirty = false;
    }
    if (s_mouse_dirty && tud_hid_n_ready(ITF_MOUSE)) {
        tud_hid_n_report(ITF_MOUSE, 0, s_mouse_report, sizeof(s_mouse_report));
        s_mouse_dirty = false;
    }
    if (s_consumer_dirty && tud_hid_n_ready(ITF_CONSUMER)) {
        tud_hid_n_report(ITF_CONSUMER, 0, s_consumer_report,
                         sizeof(s_consumer_report));
        s_consumer_dirty = false;
    }
}

static void handle_frame(uint8_t type, const uint8_t *payload, uint8_t len)
{
    if (xSemaphoreTake(s_report_mutex, portMAX_DELAY) != pdTRUE) {
        return;
    }
    switch (type) {
    case FRAME_KBD:
        if (len >= 8) {
            /* Keyboard reports are absolute state: overwrite. */
            memcpy(s_kbd_report, payload, 8);
            s_kbd_dirty = true;
        }
        break;
    case FRAME_MOUSE:
        if (len >= 5) {
            if (s_mouse_dirty) {
                /*
                 * A previous mouse report has not gone out yet: fold
                 * the new deltas into it so no movement is lost.
                 * Buttons take the newest state.
                 */
                int16_t dx = (int16_t)(int8_t)s_mouse_report[1] +
                             (int16_t)(int8_t)payload[1];
                int16_t dy = (int16_t)(int8_t)s_mouse_report[2] +
                             (int16_t)(int8_t)payload[2];
                int16_t wh = (int16_t)(int8_t)s_mouse_report[3] +
                             (int16_t)(int8_t)payload[3];
                int16_t pn = (int16_t)(int8_t)s_mouse_report[4] +
                             (int16_t)(int8_t)payload[4];
                s_mouse_report[0] = payload[0];
                s_mouse_report[1] = (uint8_t)clamp127(dx);
                s_mouse_report[2] = (uint8_t)clamp127(dy);
                s_mouse_report[3] = (uint8_t)clamp127(wh);
                s_mouse_report[4] = (uint8_t)clamp127(pn);
            } else {
                memcpy(s_mouse_report, payload, 5);
            }
            s_mouse_dirty = true;
        }
        break;
    case FRAME_CONSUMER:
        if (len >= 2) {
            /* Consumer reports are absolute state: overwrite. */
            memcpy(s_consumer_report, payload, 2);
            s_consumer_dirty = true;
        }
        break;
    case FRAME_RELEASE:
        /* Clear every report, then tell the PC. The dirty flags make
         * sure the release-all is retried until it lands — no stuck
         * keys even if the endpoint was busy when it arrived. */
        memset(s_kbd_report, 0, sizeof(s_kbd_report));
        memset(s_mouse_report, 0, sizeof(s_mouse_report));
        memset(s_consumer_report, 0, sizeof(s_consumer_report));
        s_kbd_dirty = true;
        s_mouse_dirty = true;
        s_consumer_dirty = true;
        break;
    default:
        /* Unknown frame type (e.g. FRAME_LED, which only flows upstream). */
        break;
    }
    flush_reports_locked();
    xSemaphoreGive(s_report_mutex);
}

/*
 * TinyUSB calls this when a report transfer completes. Retry anything
 * still dirty — this is what rescues a key-up or release-all that
 * arrived while its endpoint was busy.
 */
void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report,
                                uint16_t len)
{
    (void)instance;
    (void)report;
    (void)len;
    if (xSemaphoreTake(s_report_mutex, portMAX_DELAY) == pdTRUE) {
        flush_reports_locked();
        xSemaphoreGive(s_report_mutex);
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

    s_report_mutex = xSemaphoreCreateMutex();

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
