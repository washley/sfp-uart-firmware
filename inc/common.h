//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_COMMON_H
#define PICO_SFP_UART_COMMON_H
#include "stdint.h"
#include "eeprom.h"


struct gpio_default_state {
    uint8_t pin;
    uint8_t pull_en;
    uint8_t pull_dir;
};
struct gpio_translation {
    uint8_t local_pin;
    uint8_t sfp_pin;
    char name[15] = "";
};
struct speed_reg{
    speed_reg(){};
    speed_reg(char data){
        this->serdes_mode = (data >> 6) & 0x3;
        this->serdes_active = (data >> 5) & 0x1;
        this->eth_speed = (data >> 2) & 0x7;
        this->eth_active = (data >> 1) & 0x1;
    };
    explicit operator char() const { return (eth_active << 1) + (eth_speed << 2) + (serdes_active << 5) + (serdes_active << 6);}
    uint8_t serdes_mode: 2; // 1st 3 bits are serdes_speed/ rate adapter mode
    uint8_t serdes_active: 1; // is serdes register active
    uint8_t eth_speed: 3; // next 3 bits are ethernet speed
    uint8_t eth_active: 1; // is ethernet speed active
    uint8_t : 1; // unused
};


static uint16_t mdio_write_sm_addr, mdio_read_sm_addr;
static eeprom_c *eeprom_ptr;

void console_print(const char * inputl,bool newline=true);
void debug_print(const char* request,bool new_line=true);
void set_rtl_speed();

#endif //PICO_SFP_UART_COMMON_H
