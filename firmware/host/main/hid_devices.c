#include "hid_devices.h"

#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "frame.h"
#include "switch.h"
#include "tx.h"

static const char *TAG = "hid";

/* HID Keyboard usage for Pause/Break (the hotkey), 0x48. */
#define HID_KEY_PAUSE_BREAK 0x48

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
} hid_dev_t;

static hid_dev_t s_devs[MAX_HID_DEVS];

/* Remembered LED state per side (bit0 Num, bit1 Caps, bit2 Scroll). */
static uint8_t s_led_state[2] = {0, 0};

static hid_dev_t *table_find(hid_host_device_handle_t handle)
{
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (s_devs[i].used && s_devs[i].handle == handle) {
            return &s_devs[i];
        }
    }
    return NULL;
}

static void table_add(hid_host_device_handle_t handle, dev_kind_t kind,
                      bool has_report_id)
{
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (!s_devs[i].used) {
            s_devs[i].used = true;
            s_devs[i].handle = handle;
            s_devs[i].kind = kind;
            s_devs[i].has_report_id = has_report_id;
            return;
        }
    }
    ESP_LOGW(TAG, "device table full, not tracking handle %p", (void *)handle);
}

static void table_remove(hid_host_device_handle_t handle)
{
    hid_dev_t *dev = table_find(handle);
    if (dev != NULL) {
        dev->used = false;
    }
}

static hid_host_device_handle_t keyboard_handle(void)
{
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (s_devs[i].used && s_devs[i].kind == DEV_KEYBOARD) {
            return s_devs[i].handle;
        }
    }
    return NULL;
}

void hid_apply_led(uint8_t side)
{
    hid_host_device_handle_t kbd = keyboard_handle();
    if (kbd == NULL) {
        return; /* no keyboard attached yet */
    }
    uint8_t led = s_led_state[side & 1];
    esp_err_t err = hid_class_request_set_report(
        kbd, HID_REPORT_TYPE_OUTPUT, 0, &led, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set LED report failed: %s", esp_err_to_name(err));
    }
}

void hid_note_led(uint8_t side, uint8_t led)
{
    s_led_state[side & 1] = led;
    if ((side & 1) == switch_get_active()) {
        hid_apply_led(side & 1);
    }
}

/*
 * Walk a HID report descriptor's items.
 * Returns true if a single Usage item with the given (page, usage) exists.
 * (Usage Min/Max ranges are ignored: the collection-level usages we need —
 * Keyboard, Mouse, Consumer Control — are plain Usage items.)
 */
static bool desc_has_usage(const uint8_t *desc, size_t len, uint16_t page,
                           uint16_t usage)
{
    uint16_t cur_page = 0;
    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return false;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return false;
        }
        uint32_t value = 0;
        for (uint8_t k = 0; k < size; k++) {
            value |= ((uint32_t)desc[i + 1 + k]) << (8 * k);
        }
        if (type == 1 && tag == 0) { /* Global item: Usage Page */
            cur_page = (uint16_t)value;
        } else if (type == 2 && tag == 0) { /* Local item: Usage */
            if (cur_page == page && value == usage) {
                return true;
            }
        }
        i += 1 + size;
    }
    return false;
}

static bool desc_has_report_id(const uint8_t *desc, size_t len)
{
    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return false;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return false;
        }
        if (type == 0 && tag == 8) { /* Main item: Report ID */
            return true;
        }
        i += 1 + size;
    }
    return false;
}

static dev_kind_t classify_interface(hid_host_device_handle_t handle,
                                     const hid_host_dev_params_t *params,
                                     bool *has_report_id)
{
    *has_report_id = false;
    size_t rd_len = 0;
    const uint8_t *rd = hid_host_get_report_descriptor(handle, &rd_len);
    if (rd != NULL && rd_len > 0) {
        *has_report_id = desc_has_report_id(rd, rd_len);
        if (desc_has_usage(rd, rd_len, 0x0C, 0x01)) {
            return DEV_CONSUMER; /* Consumer Control */
        }
        if (desc_has_usage(rd, rd_len, 0x01, 0x02)) {
            return DEV_MOUSE;
        }
        if (desc_has_usage(rd, rd_len, 0x01, 0x06)) {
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

static void handle_keyboard(const uint8_t *rep, size_t len)
{
    if (len < 8) {
        return;
    }
    /*
     * Single-press Pause/Break = switch. Pause never reaches either
     * PC: the triggering report is swallowed, and the key is stripped
     * from any other forwarded report (some keyboards leave Pause
     * stuck in the report array with no clean key-up, and the new
     * side must not see a phantom Pause press).
     */
    bool pause_pressed = false;
    uint8_t fwd[8];
    memcpy(fwd, rep, 8);
    for (int i = 2; i < 8; i++) {
        if (fwd[i] == HID_KEY_PAUSE_BREAK) {
            pause_pressed = true;
            fwd[i] = 0; /* strip Pause; 0 = empty slot */
        }
    }
    if (switch_check_pause(pause_pressed)) {
        switch_side();
        return;
    }
    tx_enqueue(switch_get_active(), FRAME_KBD, fwd, 8);
}

static void handle_mouse(const uint8_t *rep, size_t len)
{
    if (len < 1) {
        return;
    }
    /* Normalise to the emulator's fixed 5-byte report: buttons, dx, dy,
     * wheel, AC Pan. Short reports are zero-padded; extra bytes ignored. */
    uint8_t out[5] = {0, 0, 0, 0, 0};
    size_t copy = (len < 5) ? len : 5;
    memcpy(out, rep, copy);
    tx_enqueue(switch_get_active(), FRAME_MOUSE, out, 5);
}

static void handle_consumer(const uint8_t *rep, size_t len)
{
    if (len < 2) {
        return;
    }
    tx_enqueue(switch_get_active(), FRAME_CONSUMER, rep, 2);
}

static void hid_host_interface_event_callback(
    hid_host_device_handle_t hid_device_handle,
    const hid_host_interface_event_t event, void *arg)
{
    (void)arg;
    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
        hid_dev_t *dev = table_find(hid_device_handle);
        if (dev == NULL) {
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
        if (dev->has_report_id) {
            if (rep_len < 1) {
                break;
            }
            rep++; /* strip the report ID byte */
            rep_len--;
        }
        switch (dev->kind) {
        case DEV_KEYBOARD:
            handle_keyboard(rep, rep_len);
            break;
        case DEV_MOUSE:
            handle_mouse(rep, rep_len);
            break;
        case DEV_CONSUMER:
            handle_consumer(rep, rep_len);
            break;
        default:
            break;
        }
        break;
    }
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        table_remove(hid_device_handle);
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
    dev_kind_t kind = classify_interface(hid_device_handle, &params, &has_rid);

    if (kind == DEV_KEYBOARD && params.proto != HID_PROTOCOL_KEYBOARD) {
        /*
         * A keyboard's NKRO (report-protocol) interface. Ignore it: the
         * boot-protocol interface is the one we use, and using both would
         * report every key twice.
         */
        ESP_LOGI(TAG, "ignoring non-boot keyboard interface");
        return;
    }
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

    if (kind == DEV_KEYBOARD) {
        /* Boot protocol: fixed 8-byte reports, no report IDs. */
        esp_err_t err = hid_class_request_set_protocol(
            hid_device_handle, HID_REPORT_PROTOCOL_BOOT);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "set boot protocol failed: %s",
                     esp_err_to_name(err));
        }
    }
    /* The mouse stays on report protocol: that is what carries the wheel. */

    ESP_ERROR_CHECK(hid_host_device_start(hid_device_handle));
    table_add(hid_device_handle, kind, has_rid);
    ESP_LOGI(TAG, "HID device claimed: kind %d, report-id %d", (int)kind,
             (int)has_rid);
}
