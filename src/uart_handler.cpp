//
// Created by john on 8/7/23.
//
#include <ctype.h>
#include "uart_handler.h"
#include "uart_tx.pio.h"
#include "uart_rx.pio.h"
#include "hardware/structs/clocks.h"
#include "hardware/clocks.h"


void uart0_irq_fn();
void pio_irq_fn();
int rx_pin_cnt =0;
uart_data_t UART_DATA[CFG_TUD_CDC];
uint32_t rx_pin_timeout;

uint8_t cmd_buffer[BUFFER_SIZE];
uint32_t cmd_pos = 0;

uart_id_t UART_ID[CFG_TUD_CDC] = {
        {
                .internal = 0,
                .inst = uart1,
                .irq = UART1_IRQ,
                .irq_fn = (void *)&uart1_irq_fn,
                .tx_pin = 21,
                .rx_pin = 20,
                .con_led_pin = 24,
                .rx_led_pin = 25,
                .tx_led_pin = 0
        },
#if CFG_TUD_CDC == 2
        {
                .internal = 1,
                .inst = nullptr,
                .irq = 0,
                .irq_fn = nullptr,
                .tx_pin = 0,
                .rx_pin = 0,
                .con_led_pin = 0,
                .rx_led_pin = 0,
                .tx_led_pin = 0
        },
#endif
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

void update_uart_cfg(uint8_t itf)
{
    const uart_id_t *ui = &UART_ID[itf];
    uart_data_t *ud = &UART_DATA[itf];

    mutex_enter_blocking(&ud->lc_mtx);
    if(ui->internal){
        if(ud->usb_lc.bit_rate == PICO_STDIO_USB_RESET_MAGIC_BAUD_RATE){
            reset_usb_boot(0, PICO_STDIO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK);
        }
    }else{
        if (ud->usb_lc.bit_rate != ud->uart_lc.bit_rate) {
            if(itf == 0){
                uart.set_baud(ud->usb_lc.bit_rate);
            }else{
                uart_set_baudrate(ui->inst, ud->usb_lc.bit_rate);
            }
            ud->uart_lc.bit_rate = ud->usb_lc.bit_rate;
        }

        if ((ud->usb_lc.stop_bits != ud->uart_lc.stop_bits) ||
            (ud->usb_lc.parity != ud->uart_lc.parity) ||
            (ud->usb_lc.data_bits != ud->uart_lc.data_bits)) {
            uart_set_format(ui->inst,
                            databits_usb2uart(ud->usb_lc.data_bits),
                            stopbits_usb2uart(ud->usb_lc.stop_bits),
                            parity_usb2uart(ud->usb_lc.parity));
            ud->uart_lc.data_bits = ud->usb_lc.data_bits;
            ud->uart_lc.parity = ud->usb_lc.parity;
            ud->uart_lc.stop_bits = ud->usb_lc.stop_bits;
        }
    }

    mutex_exit(&ud->lc_mtx);
}

void usb_read_bytes(uint8_t itf)
{
    uart_data_t *ud = &UART_DATA[itf];
    uint32_t len = tud_cdc_n_available(itf);

    if (len &&
        mutex_try_enter(&ud->usb_mtx, NULL)) {
        len = MIN(len, BUFFER_SIZE - ud->usb_pos);
        if (len) {
            uint32_t count;

            count = tud_cdc_n_read(itf, &ud->usb_buffer[ud->usb_pos], len);
            ud->usb_pos += count;
        }

        mutex_exit(&ud->usb_mtx);
    }
}

void usb_write_bytes(uint8_t itf)
{
    uart_data_t *ud = &UART_DATA[itf];

    if (ud->uart_pos &&
        mutex_try_enter(&ud->uart_mtx, NULL)) {
        uint32_t count;

        count = tud_cdc_n_write(itf, ud->uart_buffer, ud->uart_pos);
        if (count < ud->uart_pos)
            memmove(ud->uart_buffer, &ud->uart_buffer[count],
                    ud->uart_pos - count);
        ud->uart_pos -= count;

        mutex_exit(&ud->uart_mtx);

        if (count)
            tud_cdc_n_write_flush(itf);
    }
}

void console_read_bytes(uint8_t itf) {
    //create some buffers to store the console data
    uart_data_t *ud = &UART_DATA[itf];
    uint8_t cmd_changed = 0;
    //if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = ud->uart_buffer,
            .uart_pos=&ud->uart_pos,
            .uart_mtx=ud->uart_mtx,
    };
    if (ud->usb_pos &&
        mutex_try_enter(&ud->usb_mtx, NULL)) {
        const uart_id_t *ui = &UART_ID[itf];
        uint32_t count = 0;
        //copy the console data to command and output buffer and reset counter
        memmove(&cmd_buffer[cmd_pos], &ud->usb_buffer,
                ud->usb_pos);
        mutex_enter_blocking(&ud->uart_mtx);
        int i = 0;
        uint8_t *ptr = ud->usb_buffer;
        if(*ptr==127){ //sometimes backspace looks like delete.
            *ptr=8;
        }
        while (i < ud->usb_pos)
        {
            //we only want alphanumeric, backspace, space, and new line
            if (
                    (*ptr == 8)
                    ||(*ptr == 13)
                    ||(*ptr == 32)
                    ||(*ptr > 47 && *ptr < 58)
                    ||(*ptr > 64 && *ptr < 91)
                    ||(*ptr > 94 && *ptr < 123))
            {
                cmd_buffer[i+cmd_pos] = *ptr;  //load the command into
                i++;
            }
            ptr++;

            if (isspace(*ptr) || *ptr == '\r') //we have a space or enter so command is done
                break;
        }
        memmove(&ud->uart_buffer[ud->uart_pos],ud->usb_buffer,ud->usb_pos);
        ud->uart_pos += ud->usb_pos;
        // If there is a backspace as the next character
        if(ud->usb_buffer[ud->usb_pos-1] == 8){
            // If there is atleast one character in the command buffer
            if(cmd_pos > 0) {
                // add a space and another backspace, backspace moves
                // the cursor back one, space removes the character
                // then we move it back one again
                ud->uart_buffer[ud->uart_pos] = 32;
                ud->uart_buffer[ud->uart_pos + 1] = 8;
                ud->uart_pos += 2;
            }else{
                // else, don't echo back the backspace character
                ud->uart_buffer[ud->uart_pos-1] = 0;
            }
        }
        mutex_exit(&ud->uart_mtx);
        cmd_pos += ud->usb_pos;
        cmd_changed = 1;
        ud->usb_pos = 0;
        // make sure command buffer ends with null terminator
        cmd_buffer[cmd_pos + 1] = 0;
        mutex_exit(&ud->usb_mtx);
    }
    if (cmd_changed ){
        uint32_t count = 0;
        // loop through received buffer looking for command, Grab write buffer mutex
        while (count < cmd_pos && count < BUFFER_SIZE) {
            // We received a backspace
            if(cmd_buffer[count] == 8){
                // Clear it from, the command buffer
                cmd_buffer[count] = 0;
                // if we have atleast 1 extra character then output a space on the buffer
                if(count>0){
                    cmd_buffer[count-1] = 0;
                    cmd_pos -= 2;
                }else{
                    cmd_pos = 0;
                }
                break;
            }
            // if we get a carriage return then end search
            if(cmd_buffer[count] == 13 && cmd_pos >0){
                cdc_run_command(cmd_buffer,resp);
                cmd_pos = 0;
                break;
            }
            count++;
        }
        if(cmd_buffer[count] == 13){
            // after we process command add a new line and a > to end to signify we can take a command
            cdc_carriage(resp);
        }
    }
}

void uart1_irq_fn() {
    uart_read_bytes(0);
}
void pio_irq_fn() {
    pio_interrupt_clear(pio0,0);
    uart_read_bytes(0);
}

void usb_cdc_process(uint8_t itf) {
    uart_data_t *ud = &UART_DATA[itf];

    mutex_enter_blocking(&ud->lc_mtx);
    tud_cdc_n_get_line_coding(itf, &ud->usb_lc);
    mutex_exit(&ud->lc_mtx);

    usb_read_bytes(itf);
    usb_write_bytes(itf);
}
bool can_read_uart(uint8_t itf){
    const uart_id_t *ui = &UART_ID[itf];
    if(itf == 0){
        return uart.is_readable(itf);
    }else{
        return uart_is_readable(ui->inst);
    }
}

void uart_read_bytes(uint8_t itf) {
    uart_data_t *ud = &UART_DATA[itf];
    const uart_id_t *ui = &UART_ID[itf];
    if (can_read_uart(itf)) {
        mutex_enter_blocking(&ud->uart_mtx);

        while (can_read_uart(itf) &&
               (ud->uart_pos < BUFFER_SIZE)) {
            if(rx_pin_cnt > 5){
                gpio_xor_mask(1 << ui->rx_led_pin);
                rx_pin_cnt = 0;
                rx_pin_timeout = 0;
            }
            if(itf == 0){
                ud->uart_buffer[ud->uart_pos] = uart.read_char(itf);
            }else {
                ud->uart_buffer[ud->uart_pos] = uart_getc(ui->inst);
            }
            ud->uart_pos++;
            rx_pin_cnt++;
        }

        mutex_exit(&ud->uart_mtx);
    }
}

void uart_write_bytes(uint8_t itf) {
    uart_data_t *ud = &UART_DATA[itf];

    if (ud->usb_pos &&
        mutex_try_enter(&ud->usb_mtx, NULL)) {
        const uart_id_t *ui = &UART_ID[itf];
        uint32_t count = 0;

        while (uart_is_writable(ui->inst) &&
               count < ud->usb_pos) {
            if(itf == 0){
                uart.write_char(itf,ud->usb_buffer[count]);
            }else {
                uart_putc_raw(ui->inst, ud->usb_buffer[count]);
            }

            count++;
        }

        if (count < ud->usb_pos)
            memmove(ud->usb_buffer, &ud->usb_buffer[count],
                    ud->usb_pos - count);
        ud->usb_pos -= count;

        mutex_exit(&ud->usb_mtx);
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
    this->rx = -1;
    this->tx = -1;
    this->baud = 115200;
}

void PIO_Uart::init_hardware_uart_data(uint8_t itf) {
    const uart_id_t *ui = &UART_ID[itf];
    uart_data_t *ud = &UART_DATA[itf];

    /* Pinmux */
    if(ui->internal == 0){
        gpio_set_function(ui->rx_pin, GPIO_FUNC_UART);
        gpio_set_function(ui->tx_pin, GPIO_FUNC_UART);
    }
    gpio_init(ui->con_led_pin);
    gpio_set_dir(ui->con_led_pin, GPIO_OUT);

    gpio_init(ui->rx_led_pin);
    gpio_set_dir(ui->rx_led_pin, GPIO_OUT);

    gpio_init(ui->tx_led_pin);
    gpio_set_dir(ui->tx_led_pin, GPIO_OUT);


    /* USB CDC LC */
    ud->usb_lc.bit_rate = DEF_BIT_RATE;
    ud->usb_lc.data_bits = DEF_DATA_BITS;
    ud->usb_lc.parity = DEF_PARITY;
    ud->usb_lc.stop_bits = DEF_STOP_BITS;

    /* UART LC */
    if(ui->internal == 0){
        ud->uart_lc.bit_rate = DEF_BIT_RATE;
        ud->uart_lc.data_bits = DEF_DATA_BITS;
        ud->uart_lc.parity = DEF_PARITY;
        ud->uart_lc.stop_bits = DEF_STOP_BITS;
    }

    /* Buffer */
    ud->uart_pos = 0;
    ud->usb_pos = 0;
    if(ui->internal){
        ud->uart_pos =1;
        sprintf((char *)ud->uart_buffer,">");
    }
    /* Mutex */
    mutex_init(&ud->lc_mtx);
    mutex_init(&ud->uart_mtx);
    mutex_init(&ud->usb_mtx);

    /* UART start */
    if(ui->internal == 0){
        uart_init(ui->inst, ud->usb_lc.bit_rate);
        uart_set_hw_flow(ui->inst, false, false);
        uart_set_format(ui->inst, databits_usb2uart(ud->usb_lc.data_bits),
                        stopbits_usb2uart(ud->usb_lc.stop_bits),
                        parity_usb2uart(ud->usb_lc.parity));
        uart_set_fifo_enabled(ui->inst, false);

        /* UART RX Interrupt */
        this->h_uart_irq = ui->irq;
        irq_set_exclusive_handler(ui->irq, (irq_handler_t)ui->irq_fn);
        irq_set_enabled(ui->irq, true);
        uart_set_irq_enables(ui->inst, true, false);
    }
}

void PIO_Uart::set_uart_pin(bool is_rx,int8_t pin) {
    PIO pio = pio0;
    int8_t old_pin = this->rx;

    //disable interrupts while changing pins for receive
    if(is_rx) {
        irq_set_enabled(this->h_uart_irq, false);
        irq_set_enabled(this->p_uart_irq, false);
    }

    if(!is_rx){
        pio = pio1;
        old_pin = this->tx;
    }
    int8_t new_pin = -1;

    //If its a useable pin, use it. Otherwise use hardware UART
    switch(pin){
        case 0:
        case 2:
        case 4:
        case 6:
        case 7:
        case 9:
        case 16:
        case 17:
            new_pin = pin;
            break;
        default:
            break;
    }

    // disable state machine
    pio_sm_set_enabled(pio,0,false);
    if(old_pin != -1) {
        // disable old pin
        gpio_init(old_pin);
        gpio_set_dir(old_pin, GPIO_IN);
    }
    // set the pin in the class
    if(is_rx){
        this->rx = new_pin;
    }else{
        this->tx = new_pin;
    }

    //change to new pin
    if(new_pin != -1) {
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
        if(new_pin != -1) {
            irq_set_enabled(this->h_uart_irq, false);
            irq_set_enabled(this->p_uart_irq, true);
        }else{
            irq_set_enabled(this->h_uart_irq, true);
            irq_set_enabled(this->p_uart_irq, false);
        }
    }
}

void PIO_Uart::update_uart_functions() {

}

uint8_t PIO_Uart::read_char(uint8_t itf) const {
    // if pin is not zero use the PIO, otherwise use hard uart
    if(this->rx != -1){
        io_rw_8 *rxfifo_shift = (io_rw_8*)&pio0->rxf[0] + 3;
        return (char)*rxfifo_shift;
    }else{
        const uart_id_t *ui = &UART_ID[itf];
        return uart_getc(ui->inst);
    }
    return 0;
}

void PIO_Uart::write_char(uint8_t itf, char c) const {
    // if pin is not zero use the PIO, otherwise use hard uart
    if(this->tx != -1){
        pio_sm_put_blocking(pio1, 0, (uint32_t)c);
    }else{
        const uart_id_t *ui = &UART_ID[itf];
        uart_putc_raw(ui->inst,c);
    }
}

void PIO_Uart::set_baud(uint32_t set_baud) {
    this->baud = set_baud;
    const uart_id_t *ui = &UART_ID[0];
    uart_set_baudrate(ui->inst, set_baud);

    double div = (double)clock_get_hz(clk_sys) / (8 * this->baud);
    //disable statemachine if not already disabled
    if(this->rx != -1){
        pio_sm_set_enabled(pio0,0,false);
        irq_set_enabled(this->p_uart_irq, false);
    }
    if(this->tx != -1){
        pio_sm_set_enabled(pio1,0,false);
    }
    pio_sm_set_clkdiv(pio0,0,div);
    pio_sm_set_clkdiv(pio1,0,div);

    // reenable if it should be
    if(this->rx != -1){
        pio_sm_set_enabled(pio0,0,true);
        irq_set_enabled(this->p_uart_irq, true);
    }
    if(this->tx != -1){
        pio_sm_set_enabled(pio1,0,true);
    }

}

bool PIO_Uart::is_readable(uint8_t itf) const {
    bool r = false;
    if(this->rx != -1){
        // if its not empty, that means its readable
         r = !pio_sm_is_rx_fifo_empty(pio0, 0);
    }else{
        const uart_id_t *ui = &UART_ID[0];
        r = uart_is_readable(ui->inst);
    }
    return r;
}

void PIO_Uart::init() {
    ///SETUP RX PIO
    this->rx_offset = pio_add_program(pio0, &uart_rx_program);
    pio_sm_config c_rx = uart_rx_program_get_default_config(this->rx_offset);
    // Shift to right, autopush disabled
    sm_config_set_in_shift(&c_rx, true, false, 32);
    // Deeper FIFO as we're not doing any TX
    sm_config_set_fifo_join(&c_rx, PIO_FIFO_JOIN_RX);
    // SM transmits 1 bit per 8 execution cycles.
    double div = (double)clock_get_hz(clk_sys) / (8 * this->baud);
    sm_config_set_clkdiv(&c_rx, div);
    pio_sm_init(pio0, 0, 0, &c_rx);
    static_assert(PIO0_IRQ_1 == PIO0_IRQ_0 + 1 && PIO1_IRQ_1 == PIO1_IRQ_0 + 1);
    this->p_uart_irq = PIO0_IRQ_0;
    if (irq_get_exclusive_handler(this->p_uart_irq)) {
        this->p_uart_irq++;
        if (irq_get_exclusive_handler(this->p_uart_irq)) {
            panic("All IRQs are in use");
        }
    }
    irq_set_exclusive_handler(this->p_uart_irq, pio_irq_fn); // Add a shared IRQ handler
    pio_set_irq0_source_enabled(pio0,pis_sm0_rx_fifo_not_empty, true); // Set pio to tell us when the FIFO is NOT empty
    irq_set_enabled(this->p_uart_irq, false); // make sure irq is disabled


    /// SETUP TX PIO
    this->tx_offset = pio_add_program(pio1, &uart_tx_program);
    pio_sm_config c_tx = uart_tx_program_get_default_config(this->tx_offset);

    // OUT shifts to right, no autopull
    sm_config_set_out_shift(&c_tx, true, false, 32);

    // We only need TX, so get an 8-deep FIFO!
    sm_config_set_fifo_join(&c_tx, PIO_FIFO_JOIN_TX);

    // SM transmits 1 bit per 8 execution cycles.
    sm_config_set_clkdiv(&c_tx, div);

    pio_sm_init(pio1, 0, 0, &c_tx);
    pio_sm_set_enabled(pio1, 0, true);

    for (uint8_t itf = 0; itf < CFG_TUD_CDC; itf++){
        this->init_hardware_uart_data(itf);
    }
}
