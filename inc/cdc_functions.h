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

typedef struct cmd_linked_list{
    uint16_t key_start_pos;
    uint16_t key_end_pos;
    uint16_t value_start_pos;
    uint16_t value_end_pos;
    bool started;
    bool is_string;
    bool is_end;
} cmd_linked_list;

typedef struct {
    cdc_line_coding_t usb_lc;
    cdc_line_coding_t uart_lc;
    mutex_t lc_mtx;
    uint8_t uart_buffer[CDC_BUFFER_SIZE];
    uint32_t uart_head_pos;
    uint32_t uart_tail_pos;
    mutex_t uart_mtx;
    uint8_t usb_buffer[128];
    uint8_t cmd_buffer[CDC_BUFFER_SIZE];
    uint32_t cmd_pos;
    cmd_linked_list cmd_list[128];
    uint8_t cmd_list_pos;
} console_data_t;

void uart_buf_get(uint8_t * data);
void uart_buf_put(uint8_t val);
bool uart_buf_empty() ;



void usb_console_read_bytes();
void usb_console_write_bytes();
void usb_console_write_byte(uint8_t value);
void usb_cdc_console_process();
void console_read_bytes();

void cdc_init();
void reset_cmd_list();
void cdc_run_command();
void cdc_i2c_get();
void cdc_i2c_set();
void mdio_helper(bool write);
void cdc_set_uart_pin(bool is_rx);
void cdc_set_tx_pin();
void cdc_set_rx_pin();
void cdc_mdio_read();
void cdc_rtl_reset();
void cdc_set_serdes_mode();
void cdc_clear_serdes_speed();
void cdc_set_eth_speed();
void cdc_clear_eth_speed();
void cdc_mdio_write();
void cdc_update_fw();
void cdc_help();
void cdc_get_rtl_mode();
void cdc_enable_sfp();
void cdc_disable_sfp();
void cdc_cycle_sfp();
void cdc_get_rtl_info();
void cdc_rtl_led_status();
void cdc_version();
void cdc_eeprom_save();
void cdc_eeprom_read();
void cdc_carriage();
void cdc_print_to_usb(const char *input_buf);
void cdc_print_to_usb_len(const char *input_buf,uint32_t size);
void hex_to_str (int iVal,char *output_buf);

[[maybe_unused]] void append_string(char* buffer,const char* string);
void append_string_len(char *buffer, const char *string,uint32_t len);
void hex_to_str_16 (uint16_t iVal,char *output_buf);

[[maybe_unused]] void hex_to_str_32 (uint32_t iVal,char *output_buf);

#endif
#endif //PICO_SFP_UART_CDC_FUNCTIONS_H
