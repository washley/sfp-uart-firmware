//
// Created by john on 8/7/23.
//
#include <ctype.h>
#include "uart_functions.h"



void uart0_irq_fn(void);
void uart1_irq_fn(void);
int rx_pin_cnt =0;
const uart_id_t UART_ID[CFG_TUD_CDC];
uart_data_t UART_DATA[CFG_TUD_CDC];
int rx_pin_cnt;
uint32_t rx_pin_timeout;

const uart_id_t UART_ID[CFG_TUD_CDC] = {
        {
                .internal = 0,
                .inst = uart1,
                .irq = UART1_IRQ,
                .irq_fn = &uart1_irq_fn,
                .tx_pin = 21,
                .rx_pin = 20,
                .con_led_pin = 24,
                .rx_led_pin = 25,
                .tx_led_pin = 0
        },
#if CFG_TUD_CDC == 2
        {
		.internal = 1,
		.inst = 0,
		.irq = 0,
		.irq_fn = 0,
		.tx_pin = 0,
		.rx_pin = 0,
		.con_led_pin = 0,
		.rx_led_pin = 0,
		.tx_led_pin = 0
	},
#endif
};

uint8_t cmd_buffer[BUFFER_SIZE];
uint32_t cmd_pos = 0;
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
            uart_set_baudrate(ui->inst, ud->usb_lc.bit_rate);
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
                    ||(*ptr > 96 && *ptr < 123))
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

void uart1_irq_fn(void) {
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

void uart_read_bytes(uint8_t itf) {
    uart_data_t *ud = &UART_DATA[itf];
    const uart_id_t *ui = &UART_ID[itf];
    if (uart_is_readable(ui->inst)) {
        mutex_enter_blocking(&ud->uart_mtx);

        while (uart_is_readable(ui->inst) &&
               (ud->uart_pos < BUFFER_SIZE)) {
            if(rx_pin_cnt > 5){
                gpio_xor_mask(1 << ui->rx_led_pin);
                rx_pin_cnt = 0;
                rx_pin_timeout = 0;
            }
            ud->uart_buffer[ud->uart_pos] = uart_getc(ui->inst);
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
            uart_putc_raw(ui->inst, ud->usb_buffer[count]);
            count++;
        }

        if (count < ud->usb_pos)
            memmove(ud->usb_buffer, &ud->usb_buffer[count],
                    ud->usb_pos - count);
        ud->usb_pos -= count;

        mutex_exit(&ud->usb_mtx);
    }
}

void init_uart_data(uint8_t itf) {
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
        irq_set_exclusive_handler(ui->irq, ui->irq_fn);
        irq_set_enabled(ui->irq, true);
        uart_set_irq_enables(ui->inst, true, false);
    }
}



