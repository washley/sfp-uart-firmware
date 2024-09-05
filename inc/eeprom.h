//
// Created by john on 9/2/24.
//

#ifndef PICO_SFP_UART_EEPROM_H
#define PICO_SFP_UART_EEPROM_H


#include "hardware/i2c.h"

class eeprom_c {
    i2c_inst_t *i2CInst;
    public:
        explicit eeprom_c();
        bool save(uint8_t addr, uint8_t data);
        uint8_t read(uint8_t addr);

};


#endif //PICO_SFP_UART_EEPROM_H
