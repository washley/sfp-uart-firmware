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

#ifndef NDEBUG
void debug_print_mdio(){
    static char clear[5] = {0x1b,0x5b,0x32,0x4a,0};
    console_print(clear);
    uint rtl8221b_addr = 0;
    char stor[15];
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    debug_print("Link(0x697A.15):",false);
    if(val & 0x8000){
        debug_print(" Yes");
    }else{
        debug_print(" No");
    }
    uint8_t mode = val &0b0000000000011111;
    debug_print("SDS option mode(0x697A.5:0):",false);
    switch(mode){
        case 0:
            debug_print(" 2500Base-X+SGMII");
            break;
        case 1:
            debug_print(" HiSGMII+SGMII");
            break;
        case 2:
            debug_print(" 2500Base-X");
            break;
        case 3:
            debug_print(" HiSGMII");
            break;
        default:
            debug_print(" Unknown ",false);
            hex_to_str_16(mode,stor);
            debug_print(stor);
            break;
    }

    val = rtl8221b_read_reg(rtl8221b_addr,30,0x6A04) & 0b0000011100000000;
    debug_print("MDIO select(0x6A04.10:8):",false);
    switch(val >> 8){
        case 0b100:
            debug_print(" SGMII");
            break;
        case 0b101:
            debug_print(" HiSGMII/2500BASE-X");
            break;
        default:
            debug_print(" Unknown ",false);
            hex_to_str_16(val >> 8,stor);
            debug_print(stor);
            break;
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758C) & 0b0000000000000001;
    debug_print("SERDES Signal Detect(0x758C.0):",false);
    if(val){
        debug_print(" Yes");
    }else{
        debug_print(" No");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758D);
    debug_print("SERDES Link(0x758D.3):",false);
    if(val& 0b0000000000000010){
        debug_print(" Up");
    }else{
        debug_print(" Down");
    }
    debug_print("SERDES All Channel OK (0x758D.2):",false);
    if(val& 0b0000000000000100){
        debug_print(" Yes");
    }else{
        debug_print(" No");
    }
    debug_print("SERDES Link Change (0x758D.1):",false);
    if(val& 0b0000000000001000){
        debug_print(" Up");
    }else{
        debug_print(" Down");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x7580) & 0b1000000000011111;
    debug_print("SERDES Mode:",false);
    switch(val& 0b0000000000011111){
        case 0b00010:
            debug_print(" SGMII");
            break;
        case 0b10010:
            debug_print(" HiSGMII");
            break;
        case 0b10110:
            debug_print(" 2500BASE-X");
            break;
        case 0b11111:
            debug_print(" Off");
            break;
            break;
        default:
            debug_print(" Unknown ",false);
            hex_to_str_16(val& 0b0000000000011111,stor);
            debug_print(stor);
            break;
    }
    val = rtl8221b_read_reg(rtl8221b_addr,31,0xA434) & 0b0000011000110100;
    debug_print("Eth Link:",false);
    if((val& 0b0000000000000100) >> 2 == 1){
        debug_print(" Up");
    }else{
        debug_print(" Down");
    }
    debug_print("Eth Mode:",false);
    switch((val& 0b0000011000000000) >> 9){
        case 0b00:
            switch((val& 0b0000000000110000) >> 4){
                case 0b00:
                    debug_print(" 10M");
                    break;
                case 0b01:
                    debug_print(" 100M");
                    break;
                case 0b10:
                    debug_print(" 1G");
                    break;
                default:
                    debug_print(" Unknown ",false);
                    hex_to_str_16((val& 0b0000011000000000) >> 9,stor);
                    debug_print(stor);
                    break;
            }
            break;
        case 0b01:
            debug_print(" 2.5G");
            break;
        default:
            debug_print(" Unknown ",false);
            hex_to_str_16((val& 0b0000011000000000) >> 9,stor);
            debug_print(stor);
            break;
    }
    debug_print("Pin Status:",false);
    uart.print_pin_state();
}
#endif


extern char g_PIOStateBuffer;
uint8_t rtl_speed = 2;
int con = 0;

void set_rtl_speed(){
    uint rtl8221b_addr = 0;
    rtl8221b_write_reg(rtl8221b_addr,30,0x75f3,0); //undocumented thingy according to https://lore.kernel.org/lkml/30e4fb909f5fac1734562c9822e5d72b5c0497cf.1682163424.git.daniel@makrotopia.org/
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    rtl8221b_write_reg(rtl8221b_addr,30,0x697A,(val & 0b1111111111000000)+rtl_speed);
    rtl8221b_write_reg(rtl8221b_addr,30,0x6a04,0x0503);
    switch (rtl_speed) {
        case 0:
        case 2:
        default:
            rtl8221b_write_reg(rtl8221b_addr,30,0x6f10,0xd455);
            break;
        case 1:
        case 3:
            rtl8221b_write_reg(rtl8221b_addr,30,0x6f10,0xd433);
            break;
    }
    rtl8221b_write_reg(rtl8221b_addr,30,0x6f11,0x8020);
    //update compatibility value
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x75B5);
    rtl8221b_write_reg(rtl8221b_addr,30,0x75B5,(val & 0b1111111111111000)+0x8);
}

uint32_t lastCheckMs = 0;
uint32_t lastRTLCheckMs = 0;
uint32_t lastRTLSettingCheckMs = 0;
bool RTL_RST = true;
bool SET_RTL_SETTINGS = false;


//This function resets the PHY until it gets a lock, no idea why I need todo this.
void handle_rtl_reset(){
    uint32_t msSinceBoot = to_ms_since_boot(get_absolute_time());

    if (!RTL_RST && msSinceBoot - lastRTLCheckMs > 400){
        gpio_put(PHY_RST_PIN,true);
        RTL_RST=true;
        lastRTLSettingCheckMs = msSinceBoot;
        SET_RTL_SETTINGS = true;
    }
    if (SET_RTL_SETTINGS && msSinceBoot - lastRTLSettingCheckMs > 100){
        set_rtl_speed();
        SET_RTL_SETTINGS =false;
    }

    if (msSinceBoot - lastCheckMs > 5000){
        lastCheckMs = to_ms_since_boot(get_absolute_time());
        uint16_t val = rtl8221b_read_reg(0,30,0x758D);
        if(val& 0b0000000000000100){
            gpio_put(RTL_LINK_PIN, true);
        }else{
            // sets speed to last speed
            gpio_put(RTL_LINK_PIN, false);
            gpio_put(PHY_RST_PIN,false);
            RTL_RST = false;
            lastRTLCheckMs = to_ms_since_boot(get_absolute_time());
        }
    }
}
uint32_t loop_count;
void loop2() {
    //debug_print("core 2 Started");
    tud_task();
    PD_UFP.run(); // Power Delivery on Core 2
    if (tud_cdc_n_connected(1)) {
        con = 1;
        usb_cdc_console_process();
    }else{
        con = 0;
    }
    handle_rtl_reset();
    if(gpio_get_out_level(UART_ID.con_led_pin)!= con) {
        gpio_put(UART_ID.con_led_pin, con);
        if(con) {
            debug_print("CDC Console Connected");
//            static char clear[5] = {0x1b,0x5b,0x32,0x4a,0};
//            cdc_print_to_usb(clear);
//            cdc_print_to_usb(">");
        }else {
            debug_print("CDC Console Disconnected");
        }
    }
#ifndef NDEBUG
    loop_count++;
    if (loop_count >= INT32_MAX-2){
        loop_count = 0;
    }
    if(loop_count % 45000 == 0) {
        debug_print_mdio();
        debug_print("");
    }
#endif
}

void loop() {
    uart.process();
    rx_pin_timeout++;
//    console_print("core 1 loop");
    if (rx_pin_timeout > 5000) {
        rx_pin_cnt = 0;
        rx_pin_timeout = 0;
    }
}

_Noreturn void core1_entry()
{
	tusb_init();
    debug_print("core2");
    core1 = true;
    debug_print("enter core2 loop");
    cdc_init();

    while (true) {
        loop2();
    }
}
int itf;
#ifdef NDEBUG
void debug_print(const char* request,bool new_line) {}
#else
#if true
void debug_print(const char * input,bool new_line ) {
    console_print(input,new_line);
}
#else
void debug_print(const char* request) {}
#endif
#endif
void console_print(const char * input,bool new_line) {
    //if there is console data and we can grab the mutex
//    const cdc_response_t resp ={
//            .uart_buffer = UART_DATA.uart_buffer,
//            .uart_pos=&UART_DATA.uart_pos,
//            .uart_mtx=UART_DATA.uart_mtx,
//    };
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
	//set_sys_clock_khz(250000, false);
    set_sys_clock_48mhz();

#ifndef NDEBUG
	stdio_semihosting_init();
#endif
    gpio_init(HW_UART_RX);
    gpio_init(HW_UART_TX);
    gpio_set_function(HW_UART_RX, GPIO_FUNC_UART);
    gpio_set_function(HW_UART_TX, GPIO_FUNC_UART);
    // Set up our UART with the required speed.
    uart_init(uart0, 115200);
    // Clear the screen with
    // Esc     the ASCII Escape character, value 0x1B.
    // [       the ASCII left square brace character, value 0x5B.
    // 2       the ASCII character for numeral 2, value 0x32.
    // J       the ASCII character for the letter J, value 0x4A.
    static char clear[5] = {0x1b,0x5b,0x32,0x4a,0};
    console_print(clear);
    console_print("Initializing");
    //link LEDs
    gpio_init(RTL_LINK_PIN);
    gpio_set_dir(RTL_LINK_PIN, GPIO_OUT);
    gpio_pull_down(RTL_LINK_PIN);

//    //SFP Pwr Control
    gpio_init(SFP_EN_PIN);
    gpio_set_dir(SFP_EN_PIN, GPIO_OUT);
    gpio_put(SFP_EN_PIN,true);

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
    gpio_put(PHY_RST_PIN,true);


    uart.set_gpio_state();
    console_print("SFP Pins Set");
    uart.init();
    console_print("Uart Initialized");
    // Reset second core to prevent lockup in debug. And wait
	multicore_reset_core1();
    sleep_ms(50);
    gpio_put(PHY_RST_PIN,true);
    sleep_ms(10);
    console_print("RTL8221 Reset");

	multicore_launch_core1(core1_entry);
	while (true) {
        loop();
	}

	return 0;
}
#pragma clang diagnostic pop
