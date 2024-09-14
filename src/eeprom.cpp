//
// Created by john on 9/2/24.
//

#include "eeprom.h"
#include "config.h"

eeprom_c::eeprom_c() = default;

bool eeprom_c::save(uint8_t addr, uint8_t data) {
  uint8_t packet[2] = {addr, data}; // NOLINT(*-avoid-c-arrays)
  return i2c_write_timeout_us(PD_I2C_INST, 0b1010000,
                              static_cast<uint8_t *>(packet), 2, false,
                              50000) > 0;
}

uint8_t eeprom_c::read(uint8_t addr) {
  uint8_t data = addr;
  i2c_write_timeout_us(PD_I2C_INST, 0b1010000, &data, 1, true, 50000);
  i2c_read_timeout_us(PD_I2C_INST, 0b1010000, &data, 1, false, 50000);
  return data;
}
