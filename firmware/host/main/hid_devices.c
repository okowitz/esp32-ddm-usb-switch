#include "hid_devices.h"

#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "frame.h"
#include "hid_parse.h"
#include "switch.h"
#include "tx.h"

static const char *TAG = "hid";

#define MAX_HID_DEVS 8

typedef enum {
    DEV_NONE = 0,
    DEV_KEYBOARD,
    DEV_MOUSE,
    DEV_CONSUMER,
} dev_kind_t;


typedef struct {
    bool used;
    hid_host_device_handle_t handle;
    dev_kind_t kind;
    bool has_report_id;
    hid_layout_t layout;
} hid_dev_t;

static hid_dev_t s_devs[MAX_HID_DEVS];

/* Guards s_devs: the USB host background task (connect/disconnect/input)
 * and the button task (switch_side -> LED path) both touch the table. */
static SemaphoreHandle_t s_dev_mutex;

/* Remembered LED state per side (bit0 Num, bit1 Caps, bit2 Scroll). */
static uint8_t s_led_state[2] = {0, 0};

/*
 * LED apply is deferred to a worker task: hid_class_request_set_report()
 * is a synchronous USB control transfer, and calling it from the switch
 * path (button_task / keyboard input callback) would stall hotkey
 * detection or button debouncing on a slow or stalled keyboard. The
 * worker applies the latest remembered state for each side whose bit is
 * set; duplicate requests are harmless (same value written twice).
 */
static portMUX_TYPE s_led_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_led_pending; /* bit per side */
static TaskHandle_t s_led_task;

static hid_dev_t *table_find_locked(hid_host_device_handle_t handle)
{
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (s_devs[i].used && s_devs[i].handle == handle) {
            return &s_devs[i];
        }
    }
    return NULL;
}

/* Copy one table entry out under the mutex (the entry itself must never
 * be used outside the lock: another task could remove it). */
static bool table_lookup(hid_host_device_handle_t handle, hid_dev_t *out)
{
    bool found = false;
    if (xSemaphoreTake(s_dev_mutex, portMAX_DELAY) == pdTRUE) {
        hid_dev_t *dev = table_find_locked(handle);
        if (dev != NULL) {
            *out = *dev;
            found = true;
        }
        xSemaphoreGive(s_dev_mutex);
    }
    return found;
}

static void table_add(hid_host_device_handle_t handle, dev_kind_t kind,
                      bool has_report_id, const hid_layout_t *layout)
{
    if (xSemaphoreTake(s_dev_mutex, portMAX_DELAY) != pdTRUE) {
        return;
    }
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (!s_devs[i].used) {
            s_devs[i].used = true;
            s_devs[i].handle = handle;
            s_devs[i].kind = kind;
            s_devs[i].has_report_id = has_report_id;
            s_devs[i].layout = *layout;
            xSemaphoreGive(s_dev_mutex);
            return;
        }
    }
    xSemaphoreGive(s_dev_mutex);
    ESP_LOGW(TAG, "device table full, not tracking handle %p", (void *)handle);
}

static void table_remove(hid_host_device_handle_t handle)
{
    if (xSemaphoreTake(s_dev_mutex, portMAX_DELAY) != pdTRUE) {
        return;
    }
    hid_dev_t *dev = table_find_locked(handle);
    if (dev != NULL) {
        dev->used = false;
    }
    xSemaphoreGive(s_dev_mutex);
}

static hid_host_device_handle_t keyboard_handle(void)
{
    hid_host_device_handle_t kbd = NULL;
    if (xSemaphoreTake(s_dev_mutex, portMAX_DELAY) == pdTRUE) {
        for (int i = 0; i < MAX_HID_DEVS; i++) {
            if (s_devs[i].used && s_devs[i].kind == DEV_KEYBOARD) {
                kbd = s_devs[i].handle;
                break;
            }
        }
        xSemaphoreGive(s_dev_mutex);
    }
    return kbd;
}

static void led_apply_now(uint8_t side)
{
    hid_host_device_handle_t kbd = keyboard_handle();
    if (kbd == NULL) {
        return; /* no keyboard attached yet; state is remembered */
    }
    uint8_t led = s_led_state[side & 1];
    esp_err_t err = hid_class_request_set_report(
        kbd, HID_REPORT_TYPE_OUTPUT, 0, &led, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set LED report failed: %s", esp_err_to_name(err));
    }
}

static void led_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            uint32_t pend;
            portENTER_CRITICAL(&s_led_mux);
            pend = s_led_pending;
            s_led_pending = 0;
            portEXIT_CRITICAL(&s_led_mux);
            if (pend == 0) {
                break;
            }
            if (pend & 0x01) {
                led_apply_now(0);
            }
            if (pend & 0x02) {
                led_apply_now(1);
            }
        }
    }
}

void hid_devices_init(void)
{
    s_dev_mutex = xSemaphoreCreateMutex();
    xTaskCreate(led_task, "led_apply", 2048, NULL, 5, &s_led_task);
    /* Drain anything requested before the worker existed. */
    xTaskNotifyGive(s_led_task);
}

/* Request the worker task to apply `side`'s remembered LED state.
 * Non-blocking: never stalls the caller. */
void hid_apply_led(uint8_t side)
{
    portENTER_CRITICAL(&s_led_mux);
    s_led_pending |= (1u << (side & 1));
    portEXIT_CRITICAL(&s_led_mux);
    if (s_led_task != NULL) {
        xTaskNotifyGive(s_led_task);
    }
}

void hid_note_led(uint8_t side, uint8_t led)
{
    s_led_state[side & 1] = led;
    if ((side & 1) == switch_get_active()) {
        hid_apply_led(side & 1);
    }
}

static dev_kind_t classify_interface(hid_host_device_handle_t handle,
                                     const hid_host_dev_params_t *params,
                                     bool *has_report_id,
                                     hid_layout_t *layout)
{
    *has_report_id = false;
    hid_layout_init(layout);
    size_t rd_len = 0;
    const uint8_t *rd = hid_host_get_report_descriptor(handle, &rd_len);
    if (rd != NULL && rd_len > 0) {
        *has_report_id = hid_desc_has_report_id(rd, rd_len);
        hid_parse_report_layout(rd, rd_len, layout);
        if (hid_desc_has_usage(rd, rd_len, 0x0C, 0x01)) {
            return DEV_CONSUMER; /* Consumer Control */
        }
        if (hid_desc_has_usage(rd, rd_len, 0x01, 0x02)) {
            return DEV_MOUSE;
        }
        if (hid_desc_has_usage(rd, rd_len, 0x01, 0x06)) {
            return DEV_KEYBOARD;
        }
    }
    /* Fall back to the interface's boot-protocol parameters. */
    if (params->proto == HID_PROTOCOL_KEYBOARD) {
        return DEV_KEYBOARD;
    }
    if (params->proto == HID_PROTOCOL_MOUSE) {
        return DEV_MOUSE;
    }
    return DEV_NONE;
}

static void handle_keyboard(const uint8_t *rep, size_t len,
                            const hid_layout_t *lay)
{
    if (len < 8) {
        return;
    }
    uint8_t fwd[8];
    bool pause_pressed = false;
    if (lay->kbd_bitmap) {
        /* NKRO bitmap interface (e.g. Corsair K70R): convert the key
         * bitmap into the emulator's 8-byte boot-format report. */
        hid_nkro_convert(rep, len, lay, fwd, &pause_pressed);
    } else {
        hid_kbd_convert(rep, len, fwd, &pause_pressed);
    }
    if (switch_check_pause(pause_pressed)) {
        switch_side();
        return;
    }
    tx_enqueue(switch_get_active(), FRAME_KBD, fwd, 8);
    if (hid_report_has_lock_key(fwd)) {
        /*
         * Lock keys are toggles with per-PC state: mirror the report
         * to the other side too, so both PCs toggle once each and
         * their Caps/Num/Scroll states stay in sync. Written
         * immediately under the TX mutex, not enqueued: the TX task
         * drops queued frames for the inactive side, so a mirrored
         * frame would never arrive if it went through the queue.
         */
        tx_lock();
        tx_write_locked(switch_get_active() ^ 1, FRAME_KBD, fwd, 8);
        tx_unlock();
    }
}

static void handle_mouse(const uint8_t *rep, size_t len,
                         const hid_layout_t *lay)
{
    if (len < 1) {
        return;
    }
    uint8_t out[5] = {0, 0, 0, 0, 0};
    hid_mouse_convert(rep, len, lay, out);
    tx_enqueue(switch_get_active(), FRAME_MOUSE, out, 5);
}

static void handle_consumer(const uint8_t *rep, size_t len,
                            const hid_layout_t *lay)
{
    uint16_t bitmap = hid_consumer_convert(rep, len, lay);
    uint8_t out[2] = {(uint8_t)(bitmap & 0xFF), (uint8_t)(bitmap >> 8)};
    tx_enqueue(switch_get_active(), FRAME_CONSUMER, out, 2);
}

static void hid_host_interface_event_callback(
    hid_host_device_handle_t hid_device_handle,
    const hid_host_interface_event_t event, void *arg)
{
    (void)arg;
    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
        hid_dev_t dev;
        if (!table_lookup(hid_device_handle, &dev)) {
            break;
        }
        uint8_t data[64];
        size_t data_len = 0;
        if (hid_host_device_get_raw_input_report_data(hid_device_handle,
                                                      data, sizeof(data),
                                                      &data_len) != ESP_OK) {
            break;
        }
        const uint8_t *rep = data;
        size_t rep_len = data_len;
        if (dev.has_report_id) {
            if (rep_len < 1) {
                break;
            }
            rep++; /* strip the report ID byte */
            rep_len--;
        }
        switch (dev.kind) {
        case DEV_KEYBOARD:
            handle_keyboard(rep, rep_len, &dev.layout);
            break;
        case DEV_MOUSE:
            handle_mouse(rep, rep_len, &dev.layout);
            break;
        case DEV_CONSUMER:
            handle_consumer(rep, rep_len, &dev.layout);
            break;
        default:
            break;
        }
        break;
    }
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        table_remove(hid_device_handle);
        /*
         * Release everything the device may have had pressed on the
         * active side: without this, unplugging the keyboard while a
         * key is held (or the hub glitching) leaves the key stuck down
         * on the PC — the emulator never gets a key-up. Enqueued, not
         * written under the TX mutex: the input callbacks enqueue from
         * this same task, so this is the same context, and the release
         * lands after any frames already queued for the device.
         */
        tx_enqueue(switch_get_active(), FRAME_RELEASE, NULL, 0);
        /*
         * Close the interface handle too: without this the driver leaks
         * it and the device will not re-enumerate if the hub is
         * unplugged and replugged. Best effort — a failure here must
         * not stall the host task.
         */
        if (hid_host_device_close(hid_device_handle) != ESP_OK) {
            ESP_LOGW(TAG, "close after disconnect failed");
        }
        ESP_LOGI(TAG, "HID interface disconnected");
        break;
    case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
        ESP_LOGW(TAG, "HID transfer error");
        break;
    default:
        break;
    }
}

void hid_host_device_event(hid_host_device_handle_t hid_device_handle,
                           const hid_host_driver_event_t event, void *arg)
{
    (void)arg;
    if (event != HID_HOST_DRIVER_EVENT_CONNECTED) {
        return;
    }

    hid_host_dev_params_t params;
    if (hid_host_device_get_params(hid_device_handle, &params) != ESP_OK) {
        ESP_LOGW(TAG, "could not read device params");
        return;
    }

    bool has_rid = false;
    hid_layout_t layout;
    dev_kind_t kind =
        classify_interface(hid_device_handle, &params, &has_rid, &layout);

    /*
     * A keyboard's NKRO (report-protocol) interface is claimed, not
     * ignored: some keyboards (Corsair K70R, proven Dec 3, 2026) send
     * normal keys ONLY on the NKRO interface while the boot interface
     * stays silent. Its reports are converted to boot format in
     * handle_keyboard. Claiming both interfaces of such a keyboard is
     * safe: the boot one sends nothing for normal keys, and a Pause
     * reported twice is swallowed by the 500 ms re-arm in
     * switch_check_pause. On a plain keyboard both would report, but
     * duplicate press/release reports are idempotent at the HID level.
     */
    if (kind == DEV_NONE) {
        ESP_LOGI(TAG, "ignoring HID interface (proto %d, subclass %d)",
                 params.proto, params.sub_class);
        return;
    }

    const hid_host_device_config_t dev_config = {
        .callback = hid_host_interface_event_callback,
        .callback_arg = NULL,
    };
    ESP_ERROR_CHECK(hid_host_device_open(hid_device_handle, &dev_config));

    if (kind == DEV_KEYBOARD && !layout.kbd_bitmap) {
        /* Boot protocol: fixed 8-byte reports, no report IDs. An NKRO
         * interface stays on report protocol: a SET_PROTOCOL(BOOT)
         * request there could change what it reports. */
        esp_err_t err = hid_class_request_set_protocol(
            hid_device_handle, HID_REPORT_PROTOCOL_BOOT);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "set boot protocol failed: %s",
                     esp_err_to_name(err));
        }
    }
    /* The mouse stays on report protocol: that is what carries the wheel. */

    ESP_ERROR_CHECK(hid_host_device_start(hid_device_handle));
    table_add(hid_device_handle, kind, has_rid, &layout);
    ESP_LOGI(TAG, "HID device claimed: kind %d, report-id %d", (int)kind,
             (int)has_rid);

    if (kind == DEV_KEYBOARD) {
        /* Re-apply the active side's LED state to a (re)plugged keyboard. */
        hid_apply_led(switch_get_active());
    }
}
