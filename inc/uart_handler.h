//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_UART_HANDLER_H
#define PICO_SFP_UART_UART_HANDLER_H
#include "config.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "pico/bootrom.h"
#include "cdc_functions.h"
#include "pico/util/queue.h"

#define CON_LED_PIN 24
#define RX_LED_PIN 23

#define DEF_BIT_RATE 115200
#define DEF_STOP_BITS 1
#define DEF_PARITY 0
#define DEF_DATA_BITS 8



typedef struct {
    uint8_t internal;
    uart_inst_t *const inst;
    uint irq;
    void *irq_fn;
    uint8_t tx_pin;
    uint8_t rx_pin;
    uint8_t con_led_pin;
    uint8_t rx_led_pin;
    uint8_t tx_led_pin;
} uart_id_t;

typedef struct {
    cdc_line_coding_t usb_lc;
    cdc_line_coding_t uart_lc;
    mutex_t lc_mtx;
    uint8_t uart_buffer[BUFFER_SIZE];
    uint32_t uart_pos;
    mutex_t uart_mtx;
    uint8_t usb_buffer[BUFFER_SIZE];
    uint32_t usb_pos;
    mutex_t usb_mtx;
} uart_data_t;



void update_uart_cfg(uint8_t itf);
void uart_write_bytes(uint8_t itf);
void uart0_irq_fn();
void uart1_irq_fn();
void pio_irq_fn();
void uart_read_bytes(uint8_t itf);
void usb_cdc_process(uint8_t itf);
void console_read_bytes(uint8_t itf);

class PIO_Uart
{
    int8_t rx_pin, tx_pin;
    PIO rx_pio,tx_pio;
    uint rx_sm, rx_offset, rx_buffer_pos, rx_irq, rx_dma_channel, rx_dma_channel_reload_counter;
    uint8_t rx_buffer[RX_BUFFER_SIZE] __attribute__((aligned(RX_BUFFER_SIZE * sizeof(uint8_t))));
    uint32_t baud;
    uint tx_offset, h_uart_irq, p_uart_irq;
    public:
        PIO_Uart();
        void init();
        PIO get_pio(bool is_rx);
        uint uart_rx_available() const;
        void set_uart_pin(bool is_rx,int8_t pin);
        [[nodiscard]] uint8_t read_char(uint8_t itf) const;
        void write_char(uint8_t itf, char c) const;
        void set_baud(uint32_t set_baud);
        void pio_irq();
        [[nodiscard]] bool is_readable() const;


    void init_hardware_uart_data(uint8_t itf);
};

extern PIO_Uart uart;

#endif //PICO_SFP_UART_UART_HANDLER_H
