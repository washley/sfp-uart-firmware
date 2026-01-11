//
// Created by john on 8/24/23.
//
#include "common.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"

#ifndef PICO_SFP_UART_MDIO_H
#define PICO_SFP_UART_MDIO_H

// inline pio_sm_config mdio_write_program_get_default_config(uint addr);
// inline pio_sm_config mdio_read_program_get_default_config(uint addr);
void rtl8221b_sm_init();

// inline void mdio_write_init(pio pio, uint sm, uint addr, uint gpio);
//
// inline void mdio_read_init(pio pio, uint sm, uint addr, uint gpio);

#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-identifier-length"
void rtl8221b_write_mdio(uint addr, uint8_t op, uint reg, uint val);
#pragma clang diagnostic pop

void rtl8221b_write_reg(uint phy_addr, uint addr, uint reg, uint val);

void rtl8221b_write_reg_22(uint phy_addr, uint addr, uint reg, uint val);

uint16_t rtl8221b_read_reg_22(uint phy_addr, uint addr, uint reg);

uint16_t rtl8221b_read_mdio(uint addr, uint reg);

uint16_t rtl8221b_read_reg(uint phy_addr, uint addr, uint reg);
#endif // PICO_SFP_UART_MDIO_H
