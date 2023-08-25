
#if !defined(_CDC_FUNC_H_)
#define _CDC_FUNC_H_

#include "pico-sdk/src/common/pico_stdlib/include/pico/stdlib.h"
#include "pico-sdk/src/rp2_common/pico_stdio/include/pico/stdio.h"
#include "mdio.h"
#include "config.h"


void cdc_run_command(uint8_t *buffer,cdc_response_t resp);
void cdc_i2c_get(uint8_t *buffer,cdc_response_t resp);
void cdc_i2c_set(uint8_t *buffer,cdc_response_t resp);
void mdio_helper(uint8_t *buffer,cdc_response_t resp,bool write);
void cdc_mdio_read(uint8_t *buffer,cdc_response_t resp);
void cdc_mdio_write(uint8_t *buffer,cdc_response_t resp);
void cdc_update_fw(uint8_t *buffer,cdc_response_t resp);
void cdc_help(uint8_t *buffer,cdc_response_t resp);
void cdc_test(uint8_t *buffer,cdc_response_t resp);
void cdc_carriage(cdc_response_t resp);
void cdc_print_to_usb(cdc_response_t resp,const char * input_buf);
void cdc_print_to_usb_len(cdc_response_t resp,const char * input_buf,uint32_t size);
void hex_to_str (int iVal,char *output_buf);
void append_string(char* buffer,const char* string);
void hex_to_str_16 (uint16_t iVal,char *output_buf);
void hex_to_str_32 (uint32_t iVal,char *output_buf);

#endif