#include "uart_link.h"

#include "driver/uart.h"
#include "esp_err.h"
#include "frame.h"

void uart_link_init(void)
{
    const uart_config_t cfg = {
        .baud_rate = EMU_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(EMU_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(EMU_UART_NUM, EMU_UART_TX_GPIO,
                                 EMU_UART_RX_GPIO, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    /* RX ring 1024, TX ring 256, no event queue. */
    ESP_ERROR_CHECK(uart_driver_install(EMU_UART_NUM, 1024, 256, 0, NULL, 0));
}

void uart_link_send_led(uint8_t led_state)
{
    uint8_t frame[8];
    size_t n = link_build_frame(FRAME_LED, &led_state, 1, frame);
    if (n > 0) {
        uart_write_bytes(EMU_UART_NUM, frame, n);
    }
}
