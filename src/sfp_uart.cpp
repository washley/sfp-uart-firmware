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


class PD_UFP_c PD_UFP;

#if !defined(MIN)
#define MIN(a, b) ((a > b) ? b : a)
#endif /* MIN */


extern uint32_t rx_pin_timeout;
extern int rx_pin_cnt;
extern uart_id_t UART_ID;
extern uart_data_t UART_DATA;
PIO_Uart uart;

bool core1 = false;

extern char g_PIOStateBuffer;

_Noreturn void core1_entry()
{
	tusb_init();
    console_print("core2");
    core1 = true;
    console_print("enter core2 loop");
	while (true) {
		int con = 0;

		tud_task();
        console_print("core2 loop");
        PD_UFP.run(); // Power Delivery on Core 2
        if (tud_cdc_n_connected(0)) {
            con = 1;
            //usb_cdc_uart_process();
            gpio_put(UART_ID.con_led_pin, con);
        }
       //usb_cdc_console_process();
	}
}
int itf;

void loop() {
    uart.process();
    rx_pin_timeout++;
//    console_print("core 1 loop");
    if (rx_pin_timeout > 5000) {
        rx_pin_cnt = 0;
        rx_pin_timeout = 0;
        gpio_put(UART_ID.rx_led_pin, false);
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
void console_print(const char * input,bool new_line) {
    //if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = UART_DATA.uart_buffer,
            .uart_pos=&UART_DATA.uart_pos,
            .uart_mtx=UART_DATA.uart_mtx,
    };
//    if(core1) {
//        cdc_print_to_usb(resp, input);
//    }
    uart_puts(uart0, input);
    if(new_line){
//        if(core1) {
//            cdc_print_to_usb(resp, "\r\n");
//        }
        uart_puts(uart0, "\r\n");
    }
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
    gpio_init(HW_UART_RX);
    gpio_init(HW_UART_TX);
    gpio_set_function(HW_UART_RX, GPIO_FUNC_UART);
    gpio_set_function(HW_UART_TX, GPIO_FUNC_UART);
    // Set up our UART with the required speed.
    uart_init(uart0, 115200);
    console_print("\033c");
    console_print("Initializing");
    // Initiate I2c for screen and USB power delivery
    gpio_init(PD_I2C_SDA);
    gpio_set_function(PD_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SDA);

    gpio_init(PD_I2C_SCL);
    gpio_set_function(PD_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SCL);

    i2c_init(PD_I2C_INST, 100000);
    PD_UFP.init(PD_POWER_OPTION_MAX_20V);
    PD_UFP.set_output(1);

    console_print("PD Started");

	gpio_init(SFP_I2C_SDA);
    gpio_set_function(SFP_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SDA);

    gpio_init(SFP_I2C_SCL);
    gpio_set_function(SFP_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SCL);

    i2c_init(I2C_INST, 100000);

    console_print("SFP I2C Started");

    // Initialize MDIO Pins for communication with
    gpio_init(MDIO_PIN);
    gpio_init(MDC_PIN);

    gpio_set_dir(MDIO_PIN, GPIO_OUT);
    gpio_set_dir(MDC_PIN, GPIO_OUT);

    gpio_init(PHY_RST_PIN);
    gpio_set_dir(PHY_RST_PIN, GPIO_OUT);

    console_print("MDIO Started");


    uart.set_gpio_state();
    console_print("SFP Pins Set");
    // Reset second core to prevent lockup in debug. And wait
	multicore_reset_core1();
    sleep_ms(50);

	multicore_launch_core1(core1_entry);
    console_print("core 2 Started");
	while (true) {
        loop();
	}

	return 0;
}
#pragma clang diagnostic pop
