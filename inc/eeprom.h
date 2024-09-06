//
// Created by john on 9/2/24.
//

#ifndef PICO_SFP_UART_EEPROM_H
#define PICO_SFP_UART_EEPROM_H

#include "hardware/i2c.h"

class eeprom_c {

public:
  explicit eeprom_c();
  static bool save(uint8_t addr, uint8_t data);
  static uint8_t read(uint8_t addr);
};

#endif // PICO_SFP_UART_EEPROM_H
