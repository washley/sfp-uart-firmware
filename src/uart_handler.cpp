#pragma clang diagnostic push
#pragma ide diagnostic ignored                                                 \
    "cppcoreguidelines-pro-bounds-array-to-pointer-decay"
#pragma ide diagnostic ignored "bugprone-narrowing-conversions"
#pragma ide diagnostic ignored "readability-use-anyofallof"
#pragma ide diagnostic ignored "readability-function-cognitive-complexity"
#pragma ide diagnostic ignored "readability-identifier-length"
#pragma ide diagnostic ignored "cert-err33-c"
#pragma ide diagnostic ignored "cppcoreguidelines-pro-type-vararg"
#pragma ide diagnostic ignored "cppcoreguidelines-avoid-c-arrays"
#pragma ide diagnostic ignored "misc-use-anonymous-namespace"
//
// Created by john on 8/7/23.
//
#include "uart_handler.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/structs/clocks.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "uart_rx.pio.h"
#include "uart_tx.pio.h"
#include <algorithm>
#include <cctype>

uart_data_t UART_DATA;

static const uint reload_counter_ = 0xffffffff;

// Set > 30 to disable, only 29 GPIOS
uart_id_t UART_ID = {.inst = uart1,
        .irq = UART1_IRQ,
        .tx_pin = 21,
        .rx_pin = 20,
        .con_led_pin = UART_CON_PIN};

void update_uart_cfg() {
    if (UART_DATA.usb_lc.bit_rate == 0) {
        return;
    }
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
}

void dma_irq_fn() { uart.dma_irq(); }

//static inline void pio_sm_set_jmp_pin(PIO pio, uint sm, uint pin) {
//  check_pio_param(pio);
//  check_sm_param(sm);
//  valid_params_if(PIO, pin < 32);
//
//  pio->sm[sm].execctrl =
//      (pio->sm[sm].execctrl & ~PIO_SM0_EXECCTRL_JMP_PIN_BITS) |
//      (pin << PIO_SM0_EXECCTRL_JMP_PIN_LSB);
//}

PIO_Uart::PIO_Uart() : rx_pin(7), tx_pin(0), baud(115200) {}

void PIO_Uart::print_pin_state() {
    char out[25];
    for (auto &i: gpio_translation) {
        sprintf(static_cast<char *>(out), "%s(%d) ", static_cast<char *>(i.name),
                i.sfp_pin);
        console_print(out, false);
    }
    console_print("");
    // console_print("   ", false);
    for (int i = 0; i < PIN_ARRAY_SIZE; i++) {
        sprintf(static_cast<char *>(out), "%b ",
                static_cast<int>(gpio_get(default_pin_states[i].pin)));
        for (int x = 0;
             x <
             static_cast<int>((strlen(static_cast<char *>(gpio_translation[i].name)) + 2.5) /
                              2);
             x++) {
            console_print(" ", false);
        }
        console_print(static_cast<char *>(out), false);
        for (int x = 0;
             x <
             static_cast<int>((strlen(static_cast<char *>(gpio_translation[i].name)) + 3.5) /
                              2);
             x++) {
            console_print(" ", false);
        }
    }
    console_print("");
}

void PIO_Uart::set_gpio_state(uint8_t pin) {
    uint8_t const pin_array_size = sizeof(default_pin_states) / 3;
    for (auto &default_pin_state: default_pin_states) {
        if (pin != default_pin_state.pin) {
            continue;
        }
        // initialize pin
        gpio_init(default_pin_state.pin);
        gpio_set_dir(default_pin_state.pin, GPIO_IN);
        gpio_set_function(default_pin_state.pin, GPIO_FUNC_SIO);
        gpio_set_drive_strength(default_pin_state.pin, GPIO_DRIVE_STRENGTH_8MA);
        if (default_pin_state.pull_en == 0) {
            gpio_disable_pulls(default_pin_state.pin);
        } else {
            if (default_pin_state.pull_dir == 1) {
                gpio_pull_up(default_pin_state.pin);
            } else {
                gpio_pull_down(default_pin_state.pin);
            }
        }
    }
}

char *PIO_Uart::gpio_pin_name(uint8_t pin) {
    for (auto &i: gpio_translation) {
        if (pin == i.sfp_pin) {
            return i.name;
        }
    }
    return nullptr;
}

bool PIO_Uart::valid_gpio_pin(uint8_t pin) {
    for (auto &i: gpio_translation) {
        if (pin == i.sfp_pin) {
            return true;
        }
    }
    return false;
}

uint8_t PIO_Uart::translate_sfp_to_local(uint8_t pin) {
    for (auto &i: gpio_translation) { // NOLINT(*-identifier-length)
        if (pin == i.sfp_pin) {
            return i.local_pin;
        }
    }
    return gpio_translation[9].local_pin;
}

void PIO_Uart::set_uart_pin(bool is_rx, uint8_t pin) {
    PIO pio = pio0;
    uint8_t old_pin = this->rx_pin;
    uint8_t new_pin = 21;

    // disable interrupts while changing pins for receive
    if (!is_rx) {
        // if not rx then chosoe other pio
        pio = pio1;
        old_pin = this->tx_pin;
    }

    // If its a useable pin, use it. Otherwise use dedicated UART pins
    if (valid_gpio_pin(pin)) {
        new_pin = translate_sfp_to_local(pin);
    }

    // check if we are attempting to use the same pin twice, if so move it to the
    // next available
    if (is_rx) {
        if (new_pin == this->tx_pin) {
            new_pin = gpio_translation[9].local_pin;
            if (this->tx_pin == gpio_translation[9].local_pin) {
                new_pin = gpio_translation[8].local_pin;
            }
            char *name = gpio_pin_name(new_pin);
            if (name != nullptr) {
                console_print("Pin already taken, moving to ", false);
                console_print(name);
            } else {
                console_print("ERROR FINDING PIN");
            }
        }
    } else {
        if (new_pin == this->rx_pin) {
            new_pin =
                    gpio_translation[9]
                            .local_pin; // NOLINT(cppcoreguidelines-narrowing-conversions)
            if (this->rx_pin == gpio_translation[9].local_pin) {
                new_pin =
                        gpio_translation[8]
                                .local_pin; // NOLINT(cppcoreguidelines-narrowing-conversions)
            }
            char *name = gpio_pin_name(new_pin);
            if (name != nullptr) {
                console_print("Pin already taken, moving to ", false);
                console_print(name);
            } else {
                console_print("ERROR FINDING PIN");
            }
        }
    }

    // disable state machine
    pio_sm_set_enabled(pio, 0, false);
    // disable old pin
    set_gpio_state(old_pin);
    // set the pin in the class
    if (is_rx) {
        this->rx_pin = new_pin;
    } else {
        this->tx_pin = new_pin;
    }

    // change to new pin
    if (is_rx) {
        pio_sm_set_consecutive_pindirs(pio, 0, new_pin, 1, false);
        pio_gpio_init(pio, new_pin);
        gpio_pull_up(new_pin);
        pio_sm_set_in_pins(pio, 0, new_pin);
        pio_sm_set_jmp_pin(pio, 0, new_pin);
        pio_set_irq0_source_enabled(
                pio0, pis_sm0_rx_fifo_not_empty,
                true); // Set pio to tell us when the FIFO is NOT empty
    } else {
        pio_gpio_init(pio, new_pin);
        pio_sm_set_pins_with_mask(pio, 0, 1 << new_pin, 1 << new_pin);
        pio_sm_set_pindirs_with_mask(pio, 0, 1 << new_pin, 1 << new_pin);
        pio_sm_set_out_pins(pio, 0, new_pin, 1);
        pio_sm_set_sideset_pins(pio, 0, new_pin);
    }
    pio_sm_set_enabled(pio, 0, true);
}

void PIO_Uart::set_baud(uint32_t set_baud) {
    this->baud = set_baud;
    uart_set_baudrate(UART_ID.inst, set_baud);

    float const div =
            static_cast<float>(clock_get_hz(clk_sys)) /
            (8 * this->baud); // NOLINT(cppcoreguidelines-narrowing-conversions)
    // disable statemachine if not already disabled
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

#pragma clang diagnostic push
#pragma ide diagnostic ignored "google-readability-casting"
#pragma ide diagnostic ignored "cppcoreguidelines-pro-bounds-pointer-arithmetic"

void PIO_Uart::init() {
    /// SETUP RX PIO and DMA RING BUFFER
    // configure rx pin
    gpio_set_dir(this->rx_pin, false);
    pio_gpio_init(this->rx_pio, this->rx_pin);
    gpio_pull_up(this->rx_pin);

    // get PIO statemachine
    this->rx_sm = pio_claim_unused_sm(this->rx_pio, true);

    // upload PIO
    this->rx_offset = pio_add_program(this->rx_pio, &uart_rx_program);

    // set PIO config
    pio_sm_config pio_config =
            uart_rx_program_get_default_config(this->rx_offset);

    sm_config_set_in_pins(&pio_config, this->rx_pin);
    sm_config_set_jmp_pin(&pio_config, this->rx_pin);

    // Shift to right, autopush disabled
    sm_config_set_in_shift(&pio_config, true, false, 32);
    sm_config_set_fifo_join(&pio_config, PIO_FIFO_JOIN_RX);

    // SM transmits 1 bit per 8 execution cycles.
    float const div =
            static_cast<float>(clock_get_hz(clk_sys)) /
            (8 * this->baud); // NOLINT(cppcoreguidelines-narrowing-conversions)
    sm_config_set_clkdiv(&pio_config, div);

    pio_sm_init(this->rx_pio, this->rx_sm, this->rx_offset, &pio_config);

    // init dma reload counter
    this->rx_dma_channel_reload_counter = dma_claim_unused_channel(true);
    this->rx_dma_channel = dma_claim_unused_channel(true);
    dma_channel_config config_dma_channel_reload_counter =
            dma_channel_get_default_config(this->rx_dma_channel_reload_counter);
    channel_config_set_transfer_data_size(&config_dma_channel_reload_counter,
                                          DMA_SIZE_32);
    channel_config_set_write_increment(&config_dma_channel_reload_counter, false);
    channel_config_set_read_increment(&config_dma_channel_reload_counter, false);
    dma_channel_configure(this->rx_dma_channel_reload_counter,
                          &config_dma_channel_reload_counter,
                          &dma_hw->ch[this->rx_dma_channel]
                                  .al1_transfer_count_trig, // write address
                          &reload_counter_,              // read address
                          1, false);

    // init dma buffer
    dma_channel_config config_dma =
            dma_channel_get_default_config(this->rx_dma_channel);
    channel_config_set_transfer_data_size(&config_dma, DMA_SIZE_8);
    channel_config_set_ring(&config_dma, true, UART_RX_BUFFER_RING_BITS);
    channel_config_set_write_increment(&config_dma, true);
    channel_config_set_read_increment(&config_dma, false);
    channel_config_set_dreq(&config_dma,
                            pio_get_dreq(this->rx_pio, this->rx_sm, false));
    channel_config_set_chain_to(&config_dma, this->rx_dma_channel_reload_counter);
    dma_channel_configure(this->rx_dma_channel, &config_dma,
                          &rx_buffer,                   // write address
                          (uint8_t *) &pio0->rxf[0] + 3, // read address
                          0xffffffff, false);

    dma_channel_start(this->rx_dma_channel);
    pio_sm_set_enabled(this->rx_pio, this->rx_sm, true);

    //    static_assert(PIO0_IRQ_1 == PIO0_IRQ_0 + 1 && PIO1_IRQ_1 == PIO1_IRQ_0 +
    //    1); this->p_uart_irq = PIO0_IRQ_0; if
    //    (irq_get_exclusive_handler(this->p_uart_irq)) {
    //        this->p_uart_irq++;
    //        if (irq_get_exclusive_handler(this->p_uart_irq)) {
    //            panic("All IRQs are in use");
    //        }
    //    }
    //    pio_set_irq0_source_enabled(pio0,pis_sm0_rx_fifo_not_empty, true); //
    //    Set pio to tell us when the FIFO is NOT empty
    //    pio_interrupt_clear(this->rx_pio, UART_RX_IRQ_NUM);
    //    irq_set_exclusive_handler(this->p_uart_irq, pio_irq_fn);
    //    irq_set_enabled(this->p_uart_irq, true);
    //
    // set a IRQ if the dma channel ever runs out of runs, theoretically should
    // never happen.
    if (irq_get_exclusive_handler(this->p_dma_irq) != nullptr) {
        this->p_dma_irq++;
        if (irq_get_exclusive_handler(this->p_dma_irq) != nullptr) {
            panic("All IRQs are in use");
        }
    }
    irq_set_exclusive_handler(this->p_dma_irq, dma_irq_fn);
    irq_set_enabled(this->p_dma_irq, true);


    this->tx_offset = pio_add_program(this->tx_pio, &uart_tx_program);
    this->tx_sm = pio_claim_unused_sm(this->tx_pio, true);

    // Tell PIO to initially drive output-high on the selected pin, then map PIO
    // onto that pin with the IO muxes.
    pio_sm_set_pins_with_mask(this->tx_pio, this->tx_sm, 1 << this->tx_pin,
                              1 << this->tx_pin);
    pio_sm_set_pindirs_with_mask(this->tx_pio, this->tx_sm, 1 << this->tx_pin,
                                 1 << this->tx_pin);

    // SETUP TX PIO
    pio_sm_config c_tx = uart_tx_program_get_default_config(this->tx_offset);

    // OUT shifts to right, no autopull
    sm_config_set_out_shift(&c_tx, true, false, 32);

    // We only need TX, so get an 8-deep FIFO!
    sm_config_set_fifo_join(&c_tx, PIO_FIFO_JOIN_TX);

    // SM transmits 1 bit per 8 execution cycles.
    sm_config_set_clkdiv(&c_tx, div);


    pio_gpio_init(this->tx_pio, this->tx_pin);

    // We are mapping both OUT and side-set to the same pin, because sometimes
    // we need to assert user data onto the pin (with OUT) and sometimes
    // assert constant values (start/stop bit)
    sm_config_set_out_pins(&c_tx, this->tx_pin, 1);
    sm_config_set_sideset_pins(&c_tx, this->tx_pin);


    pio_sm_init(this->tx_pio, this->tx_sm, this->tx_offset, &c_tx);
    pio_sm_set_enabled(this->tx_pio, this->tx_sm, true);

    // If greater than 29 its disabled
    if (UART_ID.con_led_pin < 30) {
        gpio_init(UART_ID.con_led_pin);
        gpio_set_dir(UART_ID.con_led_pin, GPIO_OUT);
    }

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
    for (auto &default_pin_state: default_pin_states) {
        // only set the pin states for pins not already used
        if (default_pin_state.pin != this->tx_pin && default_pin_state.pin != this->rx_pin) {
            this->set_gpio_state(default_pin_state.pin);
        }
    }
    console_print("SFP Pins Set");
}

#pragma clang diagnostic pop

#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-pro-bounds-pointer-arithmetic"

// reads in characters from usb UART one at a time and puts it into the TX
// PIO for transmission
void PIO_Uart::uart_read_usb_bytes() {
    uint32_t const len = tud_cdc_n_available(0);
    if (len != 0) {
        uint32_t count = 0;
        uint8_t data_buf[128] = {};
        count = tud_cdc_n_read(0, &data_buf, len);
        if (count == 0) {
            return;
        }
        uint8_t *s = data_buf;
        while (*s != 0) {
            pio_sm_put_blocking(uart.get_pio(false), uart.get_sm(false),
                                static_cast<uint32_t>(*s++));
        }
    }
}

#pragma clang diagnostic pop

// reads data from DMA rx buffer, transfers it to UART buffer
// then copies entire uart buffer to USB for virtual serial
void PIO_Uart::uart_write_usb_bytes() {
    while (this->can_read_uart() != 0) {
        this->uart_rx_read();
    }
    if (UART_DATA.uart_pos != 0) {
        uint32_t count = 0;

        count = tud_cdc_n_write(0, UART_DATA.uart_buffer, UART_DATA.uart_pos);
        if (count < UART_DATA.uart_pos) {
            memmove(UART_DATA.uart_buffer, &UART_DATA.uart_buffer[count],
                    UART_DATA.uart_pos - count);
        }
        UART_DATA.uart_pos -= count;
        if (count != 0) {
            tud_cdc_n_write_flush(0);
        }
    }
}

// check if there is any data in the DMA rx ring buffer
uint PIO_Uart::can_read_uart() const {
    uint available = 0xffffffff -
                     dma_hw->ch[this->rx_dma_channel].transfer_count -
                     this->rx_buffer_pos;
    available = std::min<uint>(available, RX_BUFFER_SIZE);
    return available;
}

// reads a single character from the DMA RX buffer and moves it to the uart
// buffer
uint8_t PIO_Uart::uart_rx_read() {
    // subtract maximum transfers from the total amount transferred
    uint const transfer_count =
            0xffffffff - dma_hw->ch[this->rx_dma_channel].transfer_count;
    // check if there is an overflow. If there is then retrieve the full buffer
    // size
    if (this->uart_rx_overflow()) {
        this->rx_buffer_pos = transfer_count - RX_BUFFER_SIZE;
        console_print("rx buffer overflowed");
    }
    // TODO(john): Rewrite this function to use memmove instead so that entire
    // blocks
    //  can be transferred faster
    // the value is at the remainder of the position divided by the buffer size
    // this is due to the buffer being a ring buffer
    uint8_t const value = this->rx_buffer[this->rx_buffer_pos % RX_BUFFER_SIZE];

    // after we retrieve a value increment the buffer position
    if (this->rx_buffer_pos < transfer_count) {
        this->rx_buffer_pos++;
        UART_DATA.uart_buffer[UART_DATA.uart_pos] = value;
        UART_DATA.uart_pos++;
    }
    return value;
}

// checks if the DMA RX buffer has overflowed
bool PIO_Uart::uart_rx_overflow() const {
    uint const transfer_count =
            0xffffffff - dma_hw->ch[this->rx_dma_channel].transfer_count;
    return transfer_count - this->rx_buffer_pos > RX_BUFFER_SIZE;
}

void PIO_Uart::process() {
    tud_cdc_n_get_line_coding(0, &UART_DATA.usb_lc);
    update_uart_cfg();
    uart_read_usb_bytes();
    uart_write_usb_bytes();
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "google-readability-casting"
#pragma ide diagnostic ignored "cppcoreguidelines-pro-bounds-pointer-arithmetic"

// Function that resets rx DMA request in the unlikely event 4 billion
// bytes get transferred
void PIO_Uart::dma_irq() const {
    dma_hw->ints0 = 1 << this->rx_dma_channel;
    // Give the channel a new wave table entry to read from, and re-trigger it
    dma_channel_set_read_addr(this->rx_dma_channel,
                              (uint8_t *) &pio0->rxf[0] + 3 // read address
            ,
                              true);
}

#pragma clang diagnostic pop

#pragma clang diagnostic pop