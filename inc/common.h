//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_COMMON_H
#define PICO_SFP_UART_COMMON_H
#include "stdint.h"


struct gpio_default_state {
    uint8_t pin;
    uint8_t pull_en;
    uint8_t pull_dir;
};


static uint16_t mdio_write_sm_addr, mdio_read_sm_addr;

void console_print(const char * inputl,bool newline=true);
void debug_print(const char* request);

#endif //PICO_SFP_UART_COMMON_H
