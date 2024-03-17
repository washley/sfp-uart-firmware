//
// Created by john on 8/7/23.
//
#include <cctype>
#include "uart_handler.h"
#include "uart_tx.pio.h"
#include "uart_rx.pio.h"
#include "hardware/structs/clocks.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"

int rx_pin_cnt =0;
queue_t fifo;
uart_data_t UART_DATA;
uint32_t rx_pin_timeout;

static const uint reload_counter_ = 0xffffffff;

uart_id_t UART_ID = {
        .inst = uart1,
        .irq = UART1_IRQ,
        .irq_fn = (void *)&uart1_irq_fn,
        .tx_pin = 21,
        .rx_pin = 20,
        .con_led_pin = 24,
        .rx_led_pin = 25,
        .tx_led_pin = 0
};

static inline uint databits_usb2uart(uint8_t data_bits)
{
    switch (data_bits) {
        case 5:
            return 5;
        case 6:
            return 6;
        case 7:
            return 7;
        default:
            return 8;
    }
}

static inline uart_parity_t parity_usb2uart(uint8_t usb_parity)
{
    switch (usb_parity) {
        case 1:
            return UART_PARITY_ODD;
        case 2:
            return UART_PARITY_EVEN;
        default:
            return UART_PARITY_NONE;
    }
}

static inline uint stopbits_usb2uart(uint8_t stop_bits)
{
    switch (stop_bits) {
        case 2:
            return 2;
        default:
            return 1;
    }
}

void update_uart_cfg()
{

    mutex_enter_blocking(&UART_DATA.lc_mtx);
    if (UART_DATA.usb_lc.bit_rate != UART_DATA.uart_lc.bit_rate) {
        uart.set_baud(UART_DATA.usb_lc.bit_rate);
        UART_DATA.uart_lc.bit_rate = UART_DATA.usb_lc.bit_rate;
    }

    if ((UART_DATA.usb_lc.stop_bits != UART_DATA.uart_lc.stop_bits) ||
        (UART_DATA.usb_lc.parity != UART_DATA.uart_lc.parity) ||
        (UART_DATA.usb_lc.data_bits != UART_DATA.uart_lc.data_bits)) {
        UART_DATA.uart_lc.data_bits = UART_DATA.usb_lc.data_bits;
        UART_DATA.uart_lc.parity = UART_DATA.usb_lc.parity;
        UART_DATA.uart_lc.stop_bits = UART_DATA.usb_lc.stop_bits;
    }

    mutex_exit(&UART_DATA.lc_mtx);
}

void usb_uart_read_bytes()
{
    uint32_t len = tud_cdc_n_available(0);

    if (len &&
        mutex_try_enter(&UART_DATA.usb_mtx, nullptr)) {
        len = MIN(len, BUFFER_SIZE - UART_DATA.usb_pos);
        if (len) {
            uint32_t count;

            count = tud_cdc_n_read(0, &UART_DATA.usb_buffer[UART_DATA.usb_pos], len);
            UART_DATA.usb_pos += count;
        }

        mutex_exit(&UART_DATA.usb_mtx);
    }
}

void usb_uart_write_bytes() {
    if (UART_DATA.uart_pos &&
        mutex_try_enter(&UART_DATA.uart_mtx, nullptr)) {
        uint32_t count;

        count = tud_cdc_n_write(0, UART_DATA.uart_buffer, UART_DATA.uart_pos);
        if (count < UART_DATA.uart_pos)
            memmove(UART_DATA.uart_buffer, &UART_DATA.uart_buffer[count],
                    UART_DATA.uart_pos - count);
        UART_DATA.uart_pos -= count;

        mutex_exit(&UART_DATA.uart_mtx);

        if (count)
            tud_cdc_n_write_flush(0);
    }
}

void uart1_irq_fn() {
    uart_read_bytes();
}

void usb_cdc_uart_process() {
    mutex_enter_blocking(&UART_DATA.lc_mtx);
    tud_cdc_n_get_line_coding(0, &UART_DATA.usb_lc);
    mutex_exit(&UART_DATA.lc_mtx);

    usb_uart_read_bytes();
    usb_uart_write_bytes();
}

bool can_read_uart(){
    return false;
}

void uart_read_bytes() {
    if (can_read_uart()) {
        mutex_enter_blocking(&UART_DATA.uart_mtx);

        while (can_read_uart() &&
               (UART_DATA.uart_pos < BUFFER_SIZE)) {
            if(rx_pin_cnt > 5){
                gpio_xor_mask(1 <<UART_ID.rx_led_pin);
                rx_pin_cnt = 0;
                rx_pin_timeout = 0;
            }
            UART_DATA.uart_buffer[UART_DATA.uart_pos] = uart.read_char();
            UART_DATA.uart_pos++;
            rx_pin_cnt++;
        }

        mutex_exit(&UART_DATA.uart_mtx);
    }
}

void uart_write_bytes(uint8_t itf) {

    if (UART_DATA.usb_pos &&
        mutex_try_enter(&UART_DATA.usb_mtx, nullptr)) {
        uint32_t count = 0;

        while (uart_is_writable(UART_ID.inst) &&
               count < UART_DATA.usb_pos) {
            if(itf == 0){
                uart.write_char(UART_DATA.usb_buffer[count]);
            }else {
                uart_putc_raw(UART_ID.inst, UART_DATA.usb_buffer[count]);
            }

            count++;
        }

        if (count < UART_DATA.usb_pos)
            memmove(UART_DATA.usb_buffer, &UART_DATA.usb_buffer[count],
                    UART_DATA.usb_pos - count);
        UART_DATA.usb_pos -= count;

        mutex_exit(&UART_DATA.usb_mtx);
    }
}


static inline void pio_sm_set_jmp_pin(PIO pio, uint sm, uint pin)
{
    check_pio_param(pio);
    check_sm_param(sm);
    valid_params_if(PIO, pin < 32);

    pio->sm[sm].execctrl =
            (pio->sm[sm].execctrl & ~PIO_SM0_EXECCTRL_JMP_PIN_BITS)
            | (pin << PIO_SM0_EXECCTRL_JMP_PIN_LSB);
}

PIO_Uart::PIO_Uart() {
    this->rx_pin = 0;
    this->tx_pin = 0;
    this->baud = 115200;
}
uint8_t PIO_Uart::read_char() {
    return 0;
}
void PIO_Uart::write_char(uint8_t c) {
}

void PIO_Uart::set_gpio_state(uint8_t pin){
    for (int i = 0; i < sizeof(default_pin_states); i++) {
        if(pin !=0 && pin !=default_pin_states[i].pin)
            continue;
        gpio_init(default_pin_states[i].pin);
        gpio_disable_pulls(default_pin_states[i].pin);
        gpio_set_dir(default_pin_states[i].pin, GPIO_IN);
        gpio_set_drive_strength(default_pin_states[i].pin, GPIO_DRIVE_STRENGTH_2MA);
        gpio_set_function(default_pin_states[i].pin, GPIO_FUNC_NULL);
        if (default_pin_states[i].pull_en == 0) {
            gpio_disable_pulls(default_pin_states[i].pin);
        } else {
            if (default_pin_states[i].pull_dir == 1) {
                gpio_pull_up(default_pin_states[i].pin);
            } else {
                gpio_pull_down(default_pin_states[i].pin);
            }
        }
    }
}

void PIO_Uart::set_uart_pin(bool is_rx,int8_t pin) {
    PIO pio = pio0;
    int8_t old_pin = this->rx_pin;
    int8_t new_pin = 0;

    //disable interrupts while changing pins for receive
    if(is_rx) {
        irq_set_enabled(this->h_uart_irq, false);
        irq_set_enabled(this->p_uart_irq, false);
    }else {
        // if not rx then chosoe other pio
        pio = pio1;
        old_pin = this->tx_pin;
    }



    //If its a useable pin, use it. Otherwise use hardware UART
    switch(pin){
        case 2:
        case 4:
        case 6:
        case 8:
        case 9:
        case 12:
            new_pin = pin;
            break;
        default:
            break;
    }

    // disable state machine
    pio_sm_set_enabled(pio,0,false);
    if(old_pin != 0) {
        // disable old pin
        set_gpio_state(old_pin);
    }
    // set the pin in the class
    if(is_rx){
        this->rx_pin = new_pin;
    }else{
        this->tx_pin = new_pin;
    }

    //change to new pin
    if(new_pin != 0) {
        if(is_rx) {
            pio_sm_set_consecutive_pindirs(pio, 0, new_pin, 1, false);
            pio_gpio_init(pio, new_pin);
            gpio_pull_up(new_pin);
            pio_sm_set_in_pins(pio, 0, new_pin);
            pio_sm_set_jmp_pin(pio, 0, new_pin);
            pio_interrupt_clear(pio,0);
            irq_set_exclusive_handler(this->p_uart_irq, pio_irq_fn); // Add a shared IRQ handler
            pio_set_irq0_source_enabled(pio0,pis_sm0_rx_fifo_not_empty, true); // Set pio to tell us when the FIFO is NOT empty
        }else {
            pio_gpio_init(pio, new_pin);
            pio_sm_set_pins_with_mask(pio, 0, 1u << new_pin, 1u << new_pin);
            pio_sm_set_pindirs_with_mask(pio, 0, 1u << new_pin, 1u << new_pin);
            pio_sm_set_out_pins(pio, 0, new_pin,1);
            pio_sm_set_sideset_pins(pio, 0, new_pin);
        }
        pio_sm_set_enabled(pio,0,true);
    }


    // set interrupts at the end
    if(is_rx) {
        if(new_pin != 0) {
            irq_set_enabled(this->h_uart_irq, false);
            irq_set_enabled(this->p_uart_irq, true);
        }else{
            irq_set_enabled(this->h_uart_irq, true);
            irq_set_enabled(this->p_uart_irq, false);
        }
    }
}

void PIO_Uart::set_baud(uint32_t set_baud) {
    this->baud = set_baud;
    uart_set_baudrate(UART_ID.inst, set_baud);

    float div = (float) clock_get_hz(clk_sys) / (8 * this->baud);
    //disable statemachine if not already disabled
    pio_sm_set_enabled(pio0, 0, false);
    irq_set_enabled(this->p_uart_irq, false);
    pio_sm_set_enabled(pio1, 0, false);
    pio_sm_set_clkdiv(pio0, 0, div);
    pio_sm_set_clkdiv(pio1, 0, div);

    // reenable if it should be
    pio_sm_set_enabled(pio0, 0, true);
    irq_set_enabled(this->p_uart_irq, true);
    pio_sm_set_enabled(pio1, 0, true);

}

void PIO_Uart::init() {
    ///SETUP RX PIO and DMA RING BUFFER
    //configure rx pin
    gpio_set_dir(this->rx_pin,false);
    pio_gpio_init(this->rx_pio, this->rx_pin);
    gpio_pull_up(this->rx_pin);

    // get PIO statemachine
    this->rx_sm = pio_claim_unused_sm(this->rx_pio, true);

    // upload PIO
    this->rx_offset = pio_add_program(this->rx_pio, &uart_rx_program);

    // set PIO config
    pio_sm_config pio_config = uart_rx_program_get_default_config(this->rx_offset);

    sm_config_set_in_pins(&pio_config, this->rx_pin);
    sm_config_set_jmp_pin(&pio_config, this->rx_pin);

    // Shift to right, autopush disabled
    sm_config_set_in_shift(&pio_config, true, false, 32);
    sm_config_set_fifo_join(&pio_config, PIO_FIFO_JOIN_RX);

    // SM transmits 1 bit per 8 execution cycles.
    float div = (float)clock_get_hz(clk_sys) / (8 * this->baud);
    sm_config_set_clkdiv(&pio_config, div);


    pio_sm_init(this->rx_pio, this->rx_sm, this->rx_offset, &pio_config);

    // init dma reload counter
    this->rx_dma_channel_reload_counter = dma_claim_unused_channel(true);
    this->rx_dma_channel = dma_claim_unused_channel(true);
    dma_channel_config config_dma_channel_reload_counter = dma_channel_get_default_config(this->rx_dma_channel_reload_counter);
    channel_config_set_transfer_data_size(&config_dma_channel_reload_counter, DMA_SIZE_32);
    channel_config_set_write_increment(&config_dma_channel_reload_counter, false);
    channel_config_set_read_increment(&config_dma_channel_reload_counter, false);
    dma_channel_configure(
            this->rx_dma_channel_reload_counter,
            &config_dma_channel_reload_counter,
            &dma_hw->ch[this->rx_dma_channel].al1_transfer_count_trig, // write address
            &reload_counter_,                                  // read address
            1,
            false);

    // init dma buffer
    dma_channel_config config_dma = dma_channel_get_default_config(this->rx_dma_channel);
    channel_config_set_transfer_data_size(&config_dma, DMA_SIZE_8);
    channel_config_set_ring(&config_dma, true, UART_RX_BUFFER_RING_BITS);
    channel_config_set_write_increment(&config_dma, true);
    channel_config_set_read_increment(&config_dma, false);
    channel_config_set_dreq(&config_dma, pio_get_dreq(this->rx_pio, this->rx_sm, false));
    channel_config_set_chain_to(&config_dma, this->rx_dma_channel_reload_counter);
    dma_channel_configure(
            this->rx_dma_channel,
            &config_dma,
            &rx_buffer,                     // write address
            (uint8_t *)&pio0->rxf[0] + 3, // read address
            0xffffffff,
            false);

    dma_channel_start(this->rx_dma_channel);
    pio_sm_set_enabled(this->rx_pio, this->rx_sm, true);

    static_assert(PIO0_IRQ_1 == PIO0_IRQ_0 + 1 && PIO1_IRQ_1 == PIO1_IRQ_0 + 1);
    this->p_uart_irq = PIO0_IRQ_0;
    if (irq_get_exclusive_handler(this->p_uart_irq)) {
        this->p_uart_irq++;
        if (irq_get_exclusive_handler(this->p_uart_irq)) {
            panic("All IRQs are in use");
        }
    }
    pio_set_irq0_source_enabled(pio0,pis_sm0_rx_fifo_not_empty, true); // Set pio to tell us when the FIFO is NOT empty
    pio_interrupt_clear(this->rx_pio, UART_RX_IRQ_NUM);
    irq_set_exclusive_handler(this->p_uart_irq, pio_irq_fn);
    irq_set_enabled(this->p_uart_irq, true);


    /// SETUP TX PIO
    this->tx_offset = pio_add_program(this->tx_pio, &uart_tx_program);
    pio_sm_config c_tx = uart_tx_program_get_default_config(this->tx_offset);

    // OUT shifts to right, no autopull
    sm_config_set_out_shift(&c_tx, true, false, 32);

    // We only need TX, so get an 8-deep FIFO!
    sm_config_set_fifo_join(&c_tx, PIO_FIFO_JOIN_TX);

    // SM transmits 1 bit per 8 execution cycles.
    sm_config_set_clkdiv(&c_tx, div);

    pio_sm_init(this->tx_pio, 0, 0, &c_tx);
    pio_sm_set_enabled(this->tx_pio, 0, false);
    
    gpio_init(UART_ID.con_led_pin);
    gpio_set_dir(UART_ID.con_led_pin, GPIO_OUT);

    gpio_init(UART_ID.rx_led_pin);
    gpio_set_dir(UART_ID.rx_led_pin, GPIO_OUT);

    gpio_init(UART_ID.tx_led_pin);
    gpio_set_dir(UART_ID.tx_led_pin, GPIO_OUT);


    /* USB CDC LC */
    UART_DATA.usb_lc.bit_rate = DEF_BIT_RATE;
    UART_DATA.usb_lc.data_bits = DEF_DATA_BITS;
    UART_DATA.usb_lc.parity = DEF_PARITY;
    UART_DATA.usb_lc.stop_bits = DEF_STOP_BITS;

    /* UART LC */
    UART_DATA.uart_lc.bit_rate = DEF_BIT_RATE;
    UART_DATA.uart_lc.data_bits = DEF_DATA_BITS;
    UART_DATA.uart_lc.parity = DEF_PARITY;
    UART_DATA.uart_lc.stop_bits = DEF_STOP_BITS;

    /* Buffer */
    UART_DATA.uart_pos = 0;
    UART_DATA.usb_pos = 0;
    /* Mutex */
    mutex_init(&UART_DATA.lc_mtx);
    mutex_init(&UART_DATA.uart_mtx);
    mutex_init(&UART_DATA.usb_mtx);
}

PIO PIO_Uart::get_pio(bool is_rx) {
    if(is_rx)
        return this->rx_pio;
    else
        return this->tx_pio;
}

void PIO_Uart::process() {

}

bool PIO_Uart::can_read_uart() {
    return false;
}
