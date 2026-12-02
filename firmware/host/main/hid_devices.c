#include "hid_devices.h"

#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "frame.h"
#include "switch.h"
#include "tx.h"

static const char *TAG = "hid";

/* HID Keyboard usage for Pause/Break (the hotkey), 0x48. */
#define HID_KEY_PAUSE_BREAK 0x48

#define MAX_HID_DEVS 8

/* Consumer usages, in the emulator bitmap's bit order (see frame.h). */
static const uint16_t k_consumer_usages[7] = {0xE2, 0xE9, 0xEA, 0xCD,
                                              0xB7, 0xB5, 0xB6};

static int consumer_bit_index(uint16_t usage)
{
    for (int i = 0; i < 7; i++) {
        if (k_consumer_usages[i] == usage) {
            return i;
        }
    }
    return -1;
}

typedef enum {
    DEV_NONE = 0,
    DEV_KEYBOARD,
    DEV_MOUSE,
    DEV_CONSUMER,
} dev_kind_t;

/*
 * Parsed input-report layout of one HID interface. Bit offsets are
 * relative to the report payload (after any report-ID byte is stripped).
 * -1 = field absent.
 *
 * Mouse fields come from the interface's report descriptor: X/Y/Wheel/AC
 * Pan bit offsets and sizes, so 12- and 16-bit deltas can be normalised
 * to the emulator's 8-bit fields instead of being copied blindly.
 * Consumer fields cover both report styles: an array of usage values
 * (most commercial keyboards) or a positional bitmap.
 */
typedef struct {
    int16_t btn_off; /* bit offset of the button bitmap */
    uint8_t btn_count; /* number of button bits */
    int16_t x_off, y_off, w_off, pan_off;
    uint8_t x_size, y_size, w_size, pan_size;
    bool x_signed, y_signed, w_signed, pan_signed;
    bool cons_array; /* report holds usage values, not a bitmap */
    uint8_t cons_array_size; /* bits per usage value (8 or 16) */
    uint8_t cons_array_count; /* usage values per report */
    uint16_t cons_array_off; /* bit offset of the first usage value */
    bool cons_bitmap; /* positional bitmap form present */
    int16_t cons_bit_off[7]; /* bitmap bit offset per known usage */
} hid_layout_t;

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

/* Record one parsed Input field in the layout. */
static void layout_assign_field(hid_layout_t *lay, uint16_t page,
                                uint32_t usage, uint16_t off, uint8_t size,
                                bool is_signed)
{
    if (page == 0x09 && usage >= 1 && usage <= 8) { /* buttons */
        if (lay->btn_off < 0) {
            lay->btn_off = (int16_t)off;
        }
        lay->btn_count++;
        return;
    }
    if (page == 0x01) { /* Generic Desktop */
        switch (usage) {
        case 0x30: /* X */
            lay->x_off = (int16_t)off;
            lay->x_size = size;
            lay->x_signed = is_signed;
            return;
        case 0x31: /* Y */
            lay->y_off = (int16_t)off;
            lay->y_size = size;
            lay->y_signed = is_signed;
            return;
        case 0x38: /* Wheel */
            lay->w_off = (int16_t)off;
            lay->w_size = size;
            lay->w_signed = is_signed;
            return;
        default:
            return;
        }
    }
    if (page == 0x0C) { /* Consumer */
        if (usage == 0x0238) { /* AC Pan */
            lay->pan_off = (int16_t)off;
            lay->pan_size = size;
            lay->pan_signed = is_signed;
            return;
        }
        int idx = consumer_bit_index((uint16_t)usage);
        if (idx >= 0) {
            lay->cons_bit_off[idx] = (int16_t)off;
            lay->cons_bitmap = true;
        }
    }
}

/*
 * Parse an interface's report descriptor into a hid_layout_t: bit offset
 * and size of each mouse axis, and the consumer report's form (array of
 * usage values vs positional bitmap) with its field offsets.
 * Local usages apply to the next Main item only; Push/Pop are not used by
 * any real keyboard/mouse descriptor seen and are ignored.
 */
static void parse_report_layout(const uint8_t *desc, size_t len,
                                hid_layout_t *lay)
{
    memset(lay, 0, sizeof(*lay));
    lay->btn_off = -1;
    lay->x_off = -1;
    lay->y_off = -1;
    lay->w_off = -1;
    lay->pan_off = -1;
    for (int i = 0; i < 7; i++) {
        lay->cons_bit_off[i] = -1;
    }

    uint16_t cur_page = 0;
    int32_t logical_min = 0;
    uint8_t report_size = 0;
    uint8_t report_count = 0;
    uint32_t bit_off = 0;

    uint32_t usages[16];
    uint8_t n_usages = 0;
    bool has_range = false;
    uint32_t range_min = 0, range_max = 0;

    size_t i = 0;
    while (i < len) {
        uint8_t prefix = desc[i];
        if (prefix == 0xFE) { /* long item */
            if (i + 2 >= len) {
                return;
            }
            i += 3 + desc[i + 1];
            continue;
        }
        uint8_t size_code = prefix & 0x03;
        uint8_t size = (size_code == 3) ? 4 : size_code;
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;
        if (i + 1 + size > len) {
            return;
        }
        uint32_t value = 0;
        for (uint8_t k = 0; k < size; k++) {
            value |= ((uint32_t)desc[i + 1 + k]) << (8 * k);
        }
        i += 1 + size;

        if (type == 1) { /* Global */
            switch (tag) {
            case 0: /* Usage Page */
                cur_page = (uint16_t)value;
                break;
            case 1: /* Logical Minimum (sign depends on item size) */
                if (size == 1) {
                    logical_min = (int8_t)value;
                } else if (size == 2) {
                    logical_min = (int16_t)value;
                } else {
                    logical_min = (int32_t)value;
                }
                break;
            case 7: /* Report Size */
                report_size = (uint8_t)value;
                break;
            case 9: /* Report Count */
                report_count = (uint8_t)value;
                break;
            default:
                break;
            }
        } else if (type == 2) { /* Local */
            switch (tag) {
            case 0: /* Usage */
                if (n_usages < 16) {
                    usages[n_usages++] = value;
                }
                break;
            case 1: /* Usage Minimum */
                range_min = value;
                has_range = true;
                break;
            case 2: /* Usage Maximum */
                range_max = value;
                if (has_range && range_max >= range_min &&
                    (range_max - range_min) < 16) {
                    /* Small range (e.g. buttons 1..5): expand it. */
                    n_usages = 0;
                    for (uint32_t u = range_min; u <= range_max; u++) {
                        usages[n_usages++] = u;
                    }
                    has_range = false;
                }
                break;
            default:
                break;
            }
        } else if (type == 0) { /* Main */
            if (tag == 8) { /* Input */
                bool is_const = (value & 0x01) != 0;
                bool is_array = (value & 0x02) == 0;
                if (!is_const) {
                    if (is_array) {
                        /* Array-form report: each field holds a usage
                         * value (the consumer case on most keyboards). */
                        lay->cons_array = true;
                        lay->cons_array_size = report_size;
                        lay->cons_array_count = report_count;
                        lay->cons_array_off = (uint16_t)bit_off;
                    } else {
                        for (uint8_t f = 0; f < report_count; f++) {
                            uint32_t u = 0;
                            bool have_u = false;
                            if (has_range) {
                                u = range_min + f;
                                have_u = true;
                            } else if (f < n_usages) {
                                u = usages[f];
                                have_u = true;
                            }
                            if (!have_u) {
                                continue; /* padding field */
                            }
                            layout_assign_field(
                                lay, cur_page, u,
                                (uint16_t)(bit_off +
                                           (uint32_t)f * report_size),
                                report_size, logical_min < 0);
                        }
                    }
                }
                bit_off += (uint32_t)report_size * report_count;
            }
            /* Local usages apply to one Main item only. */
            n_usages = 0;
            has_range = false;
        }
    }
}

static dev_kind_t classify_interface(hid_host_device_handle_t handle,
                                     const hid_host_dev_params_t *params,
                                     bool *has_report_id,
                                     hid_layout_t *layout)
{
    *has_report_id = false;
    memset(layout, 0, sizeof(*layout));
    layout->btn_off = -1;
    layout->x_off = -1;
    layout->y_off = -1;
    layout->w_off = -1;
    layout->pan_off = -1;
    for (int i = 0; i < 7; i++) {
        layout->cons_bit_off[i] = -1;
    }
    size_t rd_len = 0;
    const uint8_t *rd = hid_host_get_report_descriptor(handle, &rd_len);
    if (rd != NULL && rd_len > 0) {
        *has_report_id = desc_has_report_id(rd, rd_len);
        parse_report_layout(rd, rd_len, layout);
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

/* Read `size` bits at bit offset `off` (LSB-first packing). */
static uint32_t get_bits(const uint8_t *rep, size_t len, uint16_t off,
                         uint8_t size)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < size && i < 32; i++) {
        size_t bit = (size_t)off + i;
        if (bit / 8 >= len) {
            break;
        }
        if (rep[bit / 8] & (uint8_t)(1u << (bit % 8))) {
            v |= (1u << i);
        }
    }
    return v;
}

static int32_t get_signed_bits(const uint8_t *rep, size_t len, uint16_t off,
                               uint8_t size, bool is_signed)
{
    uint32_t v = get_bits(rep, len, off, size);
    if (is_signed && size > 0 && size < 32 && (v & (1u << (size - 1)))) {
        v |= (~0u << size);
    }
    return (int32_t)v;
}

static int8_t clamp127(int32_t v)
{
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return (int8_t)v;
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

static void handle_mouse(const uint8_t *rep, size_t len,
                         const hid_layout_t *lay)
{
    if (len < 1) {
        return;
    }
    /* Normalise to the emulator's fixed 5-byte report: buttons, dx, dy,
     * wheel, AC Pan. Axes are read at the bit offsets the mouse's own
     * descriptor declares (12- and 16-bit deltas included) and clamped
     * to [-127, 127]. */
    uint8_t out[5] = {0, 0, 0, 0, 0};
    if (lay->btn_off < 0 && lay->x_off < 0 && lay->y_off < 0 &&
        lay->w_off < 0 && lay->pan_off < 0) {
        /* No usable layout parsed: fall back to the old 5-byte copy. */
        size_t copy = (len < 5) ? len : 5;
        memcpy(out, rep, copy);
    } else {
        if (lay->btn_off >= 0) {
            out[0] = (uint8_t)get_bits(rep, len, (uint16_t)lay->btn_off,
                                       lay->btn_count);
        }
        if (lay->x_off >= 0) {
            out[1] = (uint8_t)clamp127(get_signed_bits(
                         rep, len, (uint16_t)lay->x_off, lay->x_size,
                         lay->x_signed));
        }
        if (lay->y_off >= 0) {
            out[2] = (uint8_t)clamp127(get_signed_bits(
                         rep, len, (uint16_t)lay->y_off, lay->y_size,
                         lay->y_signed));
        }
        if (lay->w_off >= 0) {
            out[3] = (uint8_t)clamp127(get_signed_bits(
                         rep, len, (uint16_t)lay->w_off, lay->w_size,
                         lay->w_signed));
        }
        if (lay->pan_off >= 0) {
            out[4] = (uint8_t)clamp127(get_signed_bits(
                         rep, len, (uint16_t)lay->pan_off, lay->pan_size,
                         lay->pan_signed));
        }
    }
    tx_enqueue(switch_get_active(), FRAME_MOUSE, out, 5);
}

static void handle_consumer(const uint8_t *rep, size_t len,
                            const hid_layout_t *lay)
{
    /*
     * Map the real keyboard's consumer report into the emulator's exact
     * 16-bit positional bitmap (bit0 Mute, bit1 Vol Up, bit2 Vol Down,
     * bit3 Play/Pause, bit4 Stop, bit5 Next, bit6 Prev). Most keyboards
     * send an array of usage values (e.g. 0x00E9 for Volume Up); some
     * send a positional bitmap with a different bit order. Either way
     * the parsed descriptor layout decides, so raw bytes are never
     * forwarded. An all-zero report maps to 0x0000 (key release).
     */
    uint16_t bitmap = 0;
    if (lay->cons_array) {
        for (uint8_t i = 0; i < lay->cons_array_count; i++) {
            uint32_t u = get_bits(
                rep, len,
                (uint16_t)(lay->cons_array_off +
                           (uint16_t)i * lay->cons_array_size),
                lay->cons_array_size);
            int idx = consumer_bit_index((uint16_t)u);
            if (idx >= 0) {
                bitmap |= (uint16_t)(1u << idx);
            }
        }
    } else if (lay->cons_bitmap) {
        for (int i = 0; i < 7; i++) {
            if (lay->cons_bit_off[i] >= 0 &&
                get_bits(rep, len, (uint16_t)lay->cons_bit_off[i], 1)) {
                bitmap |= (uint16_t)(1u << i);
            }
        }
    } else {
        /* No layout parsed: assume the common array form — one 16-bit
         * usage value at the start of the report. */
        uint16_t u = 0;
        if (len >= 2) {
            u = (uint16_t)(rep[0] | (rep[1] << 8));
        } else if (len >= 1) {
            u = rep[0];
        }
        int idx = consumer_bit_index(u);
        if (idx >= 0) {
            bitmap |= (uint16_t)(1u << idx);
        }
    }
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
            handle_keyboard(rep, rep_len);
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
    table_add(hid_device_handle, kind, has_rid, &layout);
    ESP_LOGI(TAG, "HID device claimed: kind %d, report-id %d", (int)kind,
             (int)has_rid);

    if (kind == DEV_KEYBOARD) {
        /* Re-apply the active side's LED state to a (re)plugged keyboard. */
        hid_apply_led(switch_get_active());
    }
}
