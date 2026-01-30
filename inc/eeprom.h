//
// Created by john on 9/2/24.
//

#ifndef PICO_SFP_UART_EEPROM_H
#define PICO_SFP_UART_EEPROM_H

#include "hardware/i2c.h"
#include "common.h"

/** EEPROM LAYOUT
 * Addr  BIT   0          1          2          3          4          5          6          7
 * 0         Serdes Mode     | Serdes Active|        Eth Speed             |  Eth Active | Unused  |
 * 1         Serdes Speed    |  Unused                                                             |
 * 2         Unused
 * 3         Unused
 * 4         Unused
 * 5         Unused
 * 6         Unused
 * 7         Unused
 * 8         Unused
 * 9         Unused
 * 10        CRC8 0-9
 * 11        ID String LEN
 * 12+       ID String Char
 */
using speed_reg_t = struct speed_reg;
class eeprom_c {

public:
  static const int TABLE[256];

  explicit eeprom_c();

  static bool save(uint8_t addr, uint8_t data);

  static bool save_array(uint8_t addr, const uint8_t *data, uint8_t len);

  static bool save_speed_register(speed_reg data);

  static bool read_registers(speed_reg *reg);

  static uint8_t read(uint8_t addr);

  static uint16_t read_uint16(uint8_t addr);

  static uint8_t CRC8(uint8_t buffer[], int start, int end);
};

#endif // PICO_SFP_UART_EEPROM_H
