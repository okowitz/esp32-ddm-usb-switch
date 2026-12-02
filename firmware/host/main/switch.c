#include "switch.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "frame.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hid_devices.h"
#include "tx.h"

static const char *TAG = "switch";

/* 0 = EMU-A / PC1, 1 = EMU-B / PC2. Starts on PC1. */
static volatile uint8_t s_active_side = 0;

#define HOTKEY_REARM_MS 500
#define DEBOUNCE_READS 5 /* 5 x 10 ms polls = 50 ms */

static TickType_t s_last_pause_trigger = 0;
static bool s_pause_prev = false;

uint8_t switch_get_active(void)
{
    return s_active_side;
}

void switch_side(void)
{
    uint8_t old_side;

    /* Release everything on the old side first, under the TX mutex so no
     * queued frame can slip in between the release-all and the flip. */
    tx_lock();
    old_side = s_active_side;
    tx_write_locked(old_side, FRAME_RELEASE, NULL, 0);
    s_active_side = (uint8_t)(old_side ^ 1);
    tx_reset_queue();
    tx_unlock();

    gpio_set_level(SWITCH_LED_A_GPIO, s_active_side == 0 ? 1 : 0);
    gpio_set_level(SWITCH_LED_B_GPIO, s_active_side == 1 ? 1 : 0);

    /* Restore the new side's remembered LED state on the real keyboard. */
    hid_apply_led(s_active_side);

    ESP_LOGI(TAG, "switched to PC %c", s_active_side == 0 ? 'A' : 'B');
}

bool switch_check_pause(bool pressed)
{
    TickType_t now = xTaskGetTickCount();
    bool trigger = false;
    if (pressed) {
        if (!s_pause_prev) {
            trigger = true; /* rising edge: Pause going down */
        } else if ((now - s_last_pause_trigger) >=
                   pdMS_TO_TICKS(HOTKEY_REARM_MS)) {
            /*
             * Pause quirk: some keyboards report Pause press-only and
             * never send a clean key-up, so the key can stay "pressed"
             * in the report array. Re-arm on time so a later physical
             * press still counts as a new press.
             */
            trigger = true;
        }
    }
    if (trigger) {
        s_last_pause_trigger = now;
    }
    s_pause_prev = pressed;
    return trigger;
}

static void button_task(void *arg)
{
    (void)arg;
    int stable = 1; /* pull-up: 1 = released */
    int count = 0;

    for (;;) {
        int level = gpio_get_level(SWITCH_BUTTON_GPIO);
        if (level != stable) {
            if (++count >= DEBOUNCE_READS) {
                stable = level;
                count = 0;
                if (stable == 0) { /* pressed */
                    switch_side();
                }
            }
        } else {
            count = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void switch_init(void)
{
    const gpio_config_t led_cfg = {
        .pin_bit_mask = (1ULL << SWITCH_LED_A_GPIO) | (1ULL << SWITCH_LED_B_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&led_cfg));
    gpio_set_level(SWITCH_LED_A_GPIO, 1);
    gpio_set_level(SWITCH_LED_B_GPIO, 0);

    const gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << SWITCH_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_cfg));

    xTaskCreate(button_task, "button", 2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "switch init done, starting on PC A");
}
