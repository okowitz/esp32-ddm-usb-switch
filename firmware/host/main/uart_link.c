#include "uart_link.h"

#include "esp_err.h"

static uart_port_t side_uart(int side)
{
    return side == 0 ? HOST_UART_A : HOST_UART_B;
}

void uart_link_init(void)
{
    const uart_config_t cfg = {
        .baud_rate = HOST_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_param_config(HOST_UART_A, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(HOST_UART_A, HOST_UART_A_TX_GPIO,
                                 HOST_UART_A_RX_GPIO, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(HOST_UART_A, 1024, 256, 0, NULL, 0));

    ESP_ERROR_CHECK(uart_param_config(HOST_UART_B, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(HOST_UART_B, HOST_UART_B_TX_GPIO,
                                 HOST_UART_B_RX_GPIO, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(HOST_UART_B, 1024, 256, 0, NULL, 0));
}

void uart_link_write(int side, const uint8_t *data, size_t len)
{
    uart_write_bytes(side_uart(side), data, len);
}

int uart_link_read(int side, uint8_t *buf, size_t len, TickType_t timeout)
{
    return uart_read_bytes(side_uart(side), buf, len, timeout);
}
