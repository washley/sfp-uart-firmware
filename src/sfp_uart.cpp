#include <sys/cdefs.h>
#include <valarray>
// SPDX-License-Identifier: MIT
/*
 * Copyright 2023 John "Whinis" Turner <e4246d8e86dbd44ab792be0a88180dcb@whinis.com>
 *
 * This file is based on a file originally part of the https://github.com/Noltari/pico-uart-bridge
 * project from the following author
 * Copyright 2021 Álvaro Fernández Rojas <noltari@gmail.com>
 */
#include "common.h"
#include "config.h"
#include "uart_handler.h"
#include "i2c_functions.h"
#include "hardware/i2c.h"
#include "pico/bootrom.h"
#include "hardware/uart.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "PD_UFP.h"
extern "C" {
#include "tusb.h"
}

struct gpio_default_state {
    uint8_t pin;
    uint8_t pull_en;
    uint8_t pull_dir;
};
struct gpio_default_state default_pin_states [8] = {
        {6,1,0}, // TX_DISABLE
        {9,1,1}, // TX_Fault
        {8,1,1}, // RX_LOS
        {27,1,1}, // SDA
        {28,1,1}, // SCL
        {12,1,1}, // MOD_ABS
        {2,0,0},  // RS0
        {4,1,0}  // RS1
};

class PD_UFP_c PD_UFP;

#if !defined(MIN)
#define MIN(a, b) ((a > b) ? b : a)
#endif /* MIN */


extern uint32_t rx_pin_timeout;
extern int rx_pin_cnt;
extern uart_id_t UART_ID[CFG_TUD_CDC];
extern uart_data_t UART_DATA[CFG_TUD_CDC];
extern int rx_pin_cnt;
extern uint32_t rx_pin_timeout;
PIO_Uart uart;

extern char g_PIOStateBuffer;

_Noreturn void core1_entry(void)
{
	tusb_init();
	//printf("core-2");
	while (1) {
		int itf;
		int con = 0;

		tud_task();
		const uart_id_t *ui = NULL;
		uart_data_t *ud = NULL;
		for (itf = 0; itf < CFG_TUD_CDC; itf++) {
			if (tud_cdc_n_connected(itf)) {
				ui = &UART_ID[itf];
				con = 1;
				usb_cdc_process(itf);
			}
			gpio_put(ui->con_led_pin, con);
		}
	}
}
#ifdef NDEBUG
void debug_print(const char* request) {}
#else
#if true
void debug_print(const char * input) {
    console_print(input);
}
#else
void debug_print(const char* request) {}
#endif
#endif
void console_print(const char * input) {
    uart_data_t *ud = &UART_DATA[1];
    //if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = ud->uart_buffer,
            .uart_pos=&ud->uart_pos,
            .uart_mtx=ud->uart_mtx,
    };
    cdc_print_to_usb(resp,input);
    uart_puts(uart0, input);
}

const uart_id_t *ui = NULL;
int itf;

void loop() {
    PD_UFP.run();
    if(uart.uart_rx_available()){
        uart_read_bytes(0);
    }
    for (itf = 0; itf < CFG_TUD_CDC; itf++) {
        ui = &UART_ID[itf];
        update_uart_cfg(itf);
        if (ui->internal) {
            console_read_bytes(itf);
            continue;
        }
        uart_write_bytes(itf);
        rx_pin_timeout++;
        if (rx_pin_timeout > 5000) {
            rx_pin_cnt = 0;
            rx_pin_timeout = 0;
            gpio_put(ui->rx_led_pin, 0);
        }
    }
}
static char event_str[128];

void gpio_event_string(char *buf, unsigned long events);
void gpio_callback(unsigned int gpio, unsigned long events) {
    // Put the GPIO event(s) that just happened into event_str
    // so we can print it
    gpio_event_string(event_str, events);
    printf("GPIO %d %s\n", gpio, event_str);
}
static const char *gpio_irq_str[] = {
        "LEVEL_LOW",  // 0x1
        "LEVEL_HIGH", // 0x2
        "EDGE_FALL",  // 0x4
        "EDGE_RISE"   // 0x8
};

void gpio_event_string(char *buf, uint32_t events) {
    for (uint i = 0; i < 4; i++) {
        uint mask = (1 << i);
        if (events & mask) {
            // Copy this event string into the user string
            const char *event_str = gpio_irq_str[i];
            while (*event_str != '\0') {
                *buf++ = *event_str++;
            }
            events &= ~mask;

            // If more events add ", "
            if (events) {
                *buf++ = ',';
                *buf++ = ' ';
            }
        }
    }
    *buf++ = '\0';
}


#pragma clang diagnostic push
#pragma ide diagnostic ignored "EndlessLoop"
int main()
{
    uint rtl8221b_addr = 0;
	set_sys_clock_khz(250000, false);

#ifndef NDEBUG
	stdio_semihosting_init();
#endif
	usbd_serial_init();

    // Set the TX and RX pins by using the function select on the GPIO
    // Set datasheet for more information on function select
    gpio_set_function(28, GPIO_FUNC_UART);
    gpio_set_function(29, GPIO_FUNC_UART);
    gpio_set_function(3, GPIO_FUNC_UART);

    //set all SFP pins
    for (int i = 0; i < sizeof(default_pin_states); i++) {
        gpio_init(default_pin_states[i].pin);
        gpio_set_function(default_pin_states[i].pin,GPIO_FUNC_NULL);
        if(default_pin_states[i].pull_en == 0){
            gpio_disable_pulls(default_pin_states[i].pin);
        }else{
            if(default_pin_states[i].pull_dir==1){
                gpio_pull_up(default_pin_states[i].pin);
            }else{
                gpio_pull_down(default_pin_states[i].pin);
            }
        }
    }
    // Set up our UART with the required speed.
    uart_init(uart0, 115200);

    //set PHY rst low to save power
    gpio_init(PD_I2C_SDA);
    gpio_set_function(PD_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SDA);

    gpio_init(PD_I2C_SCL);
    gpio_set_function(PD_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SCL);

    i2c_init(PD_I2C_INST, 100000);
    PD_UFP.init(PD_POWER_OPTION_MAX_20V);
    PD_UFP.set_output(1);

   //gpio_set_irq_enabled_with_callback(19, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, &gpio_callback);


#ifndef NDEBUG
    uint8_t t[7] = "test\r\n";
    uart_write_blocking(uart0,t,7);
#endif

	gpio_init(SFP_I2C_SDA);
    gpio_set_function(SFP_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SDA);

    gpio_init(SFP_I2C_SCL);
    gpio_set_function(SFP_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SCL);

    i2c_init(I2C_INST, 100000);

	multicore_reset_core1();
    sleep_ms(100);
    uart.init();
//    for (int i = 0; i < 32; i++) {
//        if (rtl8221b_read_mdio(i, 0) != 0xffff) {
//            rtl8221b_addr = i;
//            break;
//        }
//        sleep_us(40); // pio needs some qtime
//    }
    //rtl8221b_sm_init();
    gpio_init(MDIO_PIN);
    gpio_init(MDC_PIN);

    gpio_set_dir(MDIO_PIN, GPIO_OUT);
    gpio_set_dir(MDC_PIN, GPIO_OUT);

    gpio_init(PHY_RST_PIN);
    gpio_set_dir(PHY_RST_PIN, GPIO_OUT);

	multicore_launch_core1(core1_entry);
#ifndef NDEBUG
    debug_print("test\r\n");
#endif
	while (true) {
        loop();
	}

	return 0;
}
#pragma clang diagnostic pop
