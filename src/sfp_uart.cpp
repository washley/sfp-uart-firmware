#include <sys/cdefs.h>
// SPDX-License-Identifier: MIT
/*
 * Copyright 2023 John "Whinis" Turner <e4246d8e86dbd44ab792be0a88180dcb@whinis.com>
 *
 * This file is based on a file originally part of the https://github.com/Noltari/pico-uart-bridge
 * project from the following author
 * Copyright 2021 Álvaro Fernández Rojas <noltari@gmail.com>
 */
extern "C" {
    #include "common.h"
    #include "config.h"
    #include "hardware/irq.h"
    #include "hardware/structs/sio.h"
    #include "hardware/uart.h"
    #include "pico/multicore.h"
    #include "pico/stdlib.h"
    #include "pico/stdio_usb.h"
    #include <string.h>
    #include "tusb.h"
    #include "hardware/i2c.h"
    #include "pico/bootrom.h"


    #include "inc/kernel_i2c_flags.h"
    #include "inc/cdc_functions.h"
    #include "uart_functions.h"
    #include "i2c_functions.h"
}
#include "PD_UFP.h"

class PD_UFP_c PD_UFP;

#if !defined(MIN)
#define MIN(a, b) ((a > b) ? b : a)
#endif /* MIN */

extern uint32_t rx_pin_timeout;
extern int rx_pin_cnt;
extern const uart_id_t UART_ID[CFG_TUD_CDC];
extern uart_data_t UART_DATA[CFG_TUD_CDC];
extern int rx_pin_cnt;
extern uint32_t rx_pin_timeout;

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
#if false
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
    if (PD_UFP.is_power_ready()) {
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

#pragma clang diagnostic push
#pragma ide diagnostic ignored "EndlessLoop"
int main()
{
	set_sys_clock_khz(250000, false);

//#ifndef NDEBUG
//	stdio_semihosting_init();
//#endif
	usbd_serial_init();

    // Set up our UART with the required speed.
    uart_init(uart0, 115200);

    //set PHY rst low to save power
    gpio_init(3);
    gpio_set_dir(3, GPIO_OUT);
    gpio_put(3, 0);

    // Set the TX and RX pins by using the function select on the GPIO
    // Set datasheet for more information on function select
    gpio_set_function(28, GPIO_FUNC_UART);
    gpio_set_function(29, GPIO_FUNC_UART);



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

    gpio_init(PD_I2C_SDA);
    gpio_set_function(PD_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SDA);

    gpio_init(PD_I2C_SCL);
    gpio_set_function(PD_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SCL);

    i2c_init(PD_I2C_INST, 100000);

	multicore_reset_core1();
    sleep_ms(100);

    PD_UFP.init(PD_POWER_OPTION_MAX_20V);

    for (itf = 0; itf < CFG_TUD_CDC; itf++)
        init_uart_data(itf);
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
