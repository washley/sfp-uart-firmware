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
    uint8_t uart_buffer[BUFFER_SIZE];
    uint32_t uart_pos;
} uart_data_t;

void update_uart_cfg();
void dma_irq_fn();

class PIO_Uart
{
    uint8_t rx_pin, tx_pin;
    PIO rx_pio = pio0;
    PIO tx_pio = pio1;
    uint rx_sm{},tx_sm{}, rx_offset{}, rx_irq{}, rx_dma_channel{}, rx_dma_channel_reload_counter{};
    uint32_t rx_buffer_pos{};
    uint8_t rx_buffer[RX_BUFFER_SIZE] __attribute__((aligned(RX_BUFFER_SIZE * sizeof(uint8_t)))){};
    uint32_t baud;
    uint tx_offset{}, h_uart_irq{}, p_uart_irq{}, p_dma_irq{};

    struct gpio_default_state default_pin_states [10] = {
            //pin,pull enable,pull dir
            {4,0,0}, // TX_DISABLE( SFP 3)
            {7,0,1}, // TX_Fault ( SFP 2)
            {6,1,1}, // RX_LOS ( SFP 8)
            {16,1,1}, // SDA ( SFP 4)
            {17,1,1}, // SCL ( SFP 5)
            {9,1,1}, // MOD_ABS ( SFP 6)
            {0,0,0},  // RS0 ( SFP 7)
            {2,0,0},  // RS1 ( SFP 9)
            {20,0,0},  // RX_USB Local Pin
            {21,0,0}  // TX_USB Local Pin
    };
    struct gpio_translation gpio_translation [10] = {
            //pin,pull enable,pull dir
            {4,3,"TX_DISABLE"},
            {7,2,"TX_Fault"},
            {6,8,"RX_LOS"},
            {16,4,"SDA"},
            {17,5,"SCL"},
            {9,6,"MOD_ABS"},
            {0,7,"RS0"},
            {2,9,"RS1"},
            {20,0,"RX"},
            {21,1,"TX"}
    };

    public:
        PIO_Uart();
        void init();
        void set_uart_pin(bool is_rx,uint8_t pin);
        void set_gpio_state(uint8_t pin=-1);
        void set_baud(uint32_t set_baud);
        [[nodiscard]] PIO get_pio(bool is_rx) const{if(is_rx){return rx_pio;}else{return tx_pio;}}
        [[nodiscard]] uint get_sm(bool is_rx) const{if(is_rx){return rx_sm;}else{return tx_sm;}}
        void process();
        void dma_irq() const;
        void print_pin_state();

    private:
        uint8_t translate_sfp_to_local(uint8_t pin);
        void uart_write_usb_bytes();
        uint8_t uart_rx_read();
        [[nodiscard]] bool uart_rx_overflow() const;
        [[nodiscard]] uint can_read_uart() const;
        static void uart_read_usb_bytes();
        bool valid_gpio_pin(uint8_t pin);
        char *gpio_pin_name(uint8_t pin);
};

extern PIO_Uart uart;

#endif //PICO_SFP_UART_UART_HANDLER_H
