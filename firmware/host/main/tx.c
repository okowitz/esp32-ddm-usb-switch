#include "tx.h"

#include <string.h>

#include "esp_log.h"
#include "frame.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "switch.h"
#include "uart_link.h"

static const char *TAG = "tx";

typedef struct {
    uint8_t side;
    uint8_t type;
    uint8_t len;
    uint8_t payload[LINK_MAX_PAYLOAD];
} tx_item_t;

static QueueHandle_t s_tx_queue;
static SemaphoreHandle_t s_tx_mutex;

static void tx_task(void *arg)
{
    (void)arg;
    tx_item_t item;
    uint8_t frame[4 + LINK_MAX_PAYLOAD];

    for (;;) {
        if (xQueueReceive(s_tx_queue, &item, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        /* Drop frames for a side that is no longer active (stale input
         * that arrived just as a switch happened). */
        tx_lock();
        if (item.side != switch_get_active()) {
            tx_unlock();
            continue;
        }
        size_t n = link_build_frame(item.type, item.payload, item.len, frame);
        if (n > 0) {
            uart_link_write(item.side, frame, n);
        }
        tx_unlock();
    }
}

void tx_init(void)
{
    s_tx_queue = xQueueCreate(32, sizeof(tx_item_t));
    s_tx_mutex = xSemaphoreCreateMutex();
    xTaskCreate(tx_task, "uart_tx", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "tx task started");
}

void tx_enqueue(uint8_t side, uint8_t type, const uint8_t *payload,
                uint8_t len)
{
    tx_item_t item = {
        .side = side,
        .type = type,
        .len = (len > LINK_MAX_PAYLOAD) ? LINK_MAX_PAYLOAD : len,
    };
    if (len > 0 && payload != NULL) {
        memcpy(item.payload, payload, item.len);
    }
    if (xQueueSend(s_tx_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "tx queue full, dropping frame type 0x%02x", type);
    }
}

void tx_write_locked(uint8_t side, uint8_t type, const uint8_t *payload,
                     uint8_t len)
{
    uint8_t frame[4 + LINK_MAX_PAYLOAD];
    size_t n = link_build_frame(type, payload, len, frame);
    if (n > 0) {
        uart_link_write(side, frame, n);
    }
}

void tx_lock(void)
{
    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
}

void tx_unlock(void)
{
    xSemaphoreGive(s_tx_mutex);
}

void tx_reset_queue(void)
{
    xQueueReset(s_tx_queue);
}
