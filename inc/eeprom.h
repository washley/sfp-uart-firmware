//
// Created by john on 9/2/24.
//

#ifndef PICO_SFP_UART_EEPROM_H
#define PICO_SFP_UART_EEPROM_H

#include "hardware/i2c.h"
#include "common.h"
using speed_reg_t = struct speed_reg;
class eeprom_c {

public:
    explicit eeprom_c();

    static bool save(uint8_t addr, uint8_t data);

    static bool save_array(uint8_t addr, const uint8_t *data, uint8_t len);

    static bool save_speed_register(uint8_t addr, speed_reg data);

    static uint8_t read(uint8_t addr);

    static uint16_t read_uint16(uint8_t addr);
};

#endif // PICO_SFP_UART_EEPROM_H
