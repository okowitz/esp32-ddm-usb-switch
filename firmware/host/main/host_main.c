/*
 * host_main.c — host board firmware.
 *
 * Claims the real keyboard and mouse over USB host mode (through a hub),
 * and forwards their reports as framed packets over UART to whichever
 * emulator board is currently active. Switching is by button (GPIO5) or
 * single-press Pause/Break; status LEDs show the active side.
 *
 * UART frames: [0xAA][type][len][payload...][checksum], see frame.h.
 * Emulators send FRAME_LED frames back on the same UARTs; those set the
 * real keyboard's Caps/Num/Scroll LEDs via the HID output-report path.
 */
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/hid_host.h"
#include "usb/usb_host.h"

#include "frame.h"
#include "hid_devices.h"
#include "switch.h"
#include "tx.h"
#include "uart_link.h"

static const char *TAG = "host";

static void host_lib_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t flags = 0;
        esp_err_t err = usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "usb_host_lib_handle_events failed: %s",
                     esp_err_to_name(err));
            continue;
        }
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            ESP_LOGW(TAG, "no more clients");
        }
        if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) {
            ESP_LOGW(TAG, "all devices freed");
        }
    }
}

/* One task per emulator UART: parse incoming frames, handle LED updates. */
static void uart_rx_task(void *arg)
{
    int side = (int)(intptr_t)arg;
    uint8_t buf[64];
    link_parser_t parser;
    link_parser_init(&parser);

    for (;;) {
        int n = uart_link_read(side, buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            uint8_t type;
            uint8_t payload[LINK_MAX_PAYLOAD];
            uint8_t len;
            if (link_parser_feed(&parser, buf[i], &type, payload, &len)) {
                if (type == FRAME_LED && len >= 1) {
                    hid_note_led((uint8_t)side, payload[0]);
                }
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "host starting");

    hid_devices_init();
    switch_init();
    uart_link_init();
    tx_init();

    xTaskCreate(uart_rx_task, "uart_rx_a", 4096, (void *)(intptr_t)0, 5, NULL);
    xTaskCreate(uart_rx_task, "uart_rx_b", 4096, (void *)(intptr_t)1, 5, NULL);

    const usb_host_config_t host_config = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    ESP_ERROR_CHECK(usb_host_install(&host_config));

    const hid_host_driver_config_t hid_config = {
        .create_background_task = true,
        .task_priority = 5,
        .stack_size = 4096,
        .core_id = 0,
        .callback = hid_host_device_event,
        .callback_arg = NULL,
    };
    ESP_ERROR_CHECK(hid_host_install(&hid_config));

    xTaskCreatePinnedToCore(host_lib_task, "usb_host", 4096, NULL, 2, NULL, 0);

    ESP_LOGI(TAG, "host running");
}
