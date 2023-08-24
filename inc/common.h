//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_COMMON_H
#define PICO_SFP_UART_COMMON_H
#include "stdint.h"
static uint16_t mdio_write_sm_addr, mdio_read_sm_addr;

void console_print(const char * input);
void debug_print(const char* request);
void gpio_callback(unsigned int gpio, unsigned long events);

#endif //PICO_SFP_UART_COMMON_H
