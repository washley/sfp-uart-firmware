//
// Created by john on 8/25/23.
//

#ifndef PICO_SFP_UART_CDC_FUNCTIONS_H
#define PICO_SFP_UART_CDC_FUNCTIONS_H

#if !defined(_CDC_FUNC_H_)
#define _CDC_FUNC_H_

extern "C" {
    #include "config.h"
}
#include "pico-sdk/src/common/pico_stdlib/include/pico/stdlib.h"
#include "pico-sdk/src/rp2_common/pico_stdio/include/pico/stdio.h"

#include "mdio.h"
#include "uart_handler.h"

typedef struct {
    cdc_line_coding_t usb_lc;
    cdc_line_coding_t uart_lc;
    mutex_t lc_mtx;
    uint8_t uart_buffer[CDC_BUFFER_SIZE];
    uint32_t uart_pos;
    mutex_t uart_mtx;
    uint8_t usb_buffer[128];
    uint32_t usb_pos;
    mutex_t usb_mtx;
} console_data_t;


void usb_console_read_bytes();
void usb_console_write_bytes();
void usb_cdc_console_process();
void console_read_bytes();

void cdc_init();
void cdc_run_command(uint8_t *buffer,cdc_response_t resp);
void cdc_i2c_get(uint8_t *buffer,cdc_response_t resp);
void cdc_i2c_set(uint8_t *buffer,cdc_response_t resp);
void mdio_helper(uint8_t *buffer,cdc_response_t resp,bool write);
void cdc_set_tx_pin(uint8_t *buffer,cdc_response_t resp);
void cdc_set_rx_pin(uint8_t *buffer,cdc_response_t resp);
void cdc_mdio_read(uint8_t *buffer,cdc_response_t resp);
void cdc_rtl_reset(uint8_t *buffer,cdc_response_t resp);
void set_rtl_speed(uint8_t *buffer,cdc_response_t resp);
void cdc_mdio_write(uint8_t *buffer,cdc_response_t resp);
void cdc_update_fw(uint8_t *buffer,cdc_response_t resp);
void cdc_help(uint8_t *buffer,cdc_response_t resp);
void cdc_set_rtl_mode(uint8_t *buffer,cdc_response_t resp);
void cdc_get_rtl_mode(uint8_t *buffer,cdc_response_t resp);
void cdc_gdisable_pull(uint8_t *buffer,cdc_response_t resp);
void cdc_gpull_dir(uint8_t *buffer,cdc_response_t resp);
void cdc_gstate(uint8_t *buffer,cdc_response_t resp);
void cdc_test(uint8_t *buffer,cdc_response_t resp);
void cdc_carriage(cdc_response_t resp);
void cdc_print_to_usb(cdc_response_t resp,const char * input_buf);
void cdc_print_to_usb_len(cdc_response_t resp,const char * input_buf,uint32_t size);
void hex_to_str (int iVal,char *output_buf);
void append_string(char* buffer,const char* string);
void hex_to_str_16 (uint16_t iVal,char *output_buf);
void hex_to_str_32 (uint32_t iVal,char *output_buf);

#endif
#endif //PICO_SFP_UART_CDC_FUNCTIONS_H
