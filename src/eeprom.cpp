//
// Created by john on 9/2/24.
//

#include <algorithm>
#include <cstring>
#include "eeprom.h"
#include "config.h"
#include "common.h"

eeprom_c::eeprom_c() = default;

bool eeprom_c::save(uint8_t addr, uint8_t data) {
    uint8_t packet[2] = {addr, data}; // NOLINT(*-avoid-c-arrays)
    return i2c_write_timeout_us(PD_I2C_INST, 0b1010000,
                                static_cast<uint8_t *>(packet), 2, false,
                                50000) > 0;
}

bool eeprom_c::save_speed_register(uint8_t addr, speed_reg data) {
    uint8_t packet[3] = {addr, 0,0};
    uint16_t transfer_data = (uint16_t )data;// NOLINT(*-avoid-c-arrays)
    memcpy(&packet[1],&transfer_data,2);
    return i2c_write_timeout_us(PD_I2C_INST, 0b1010000,
                                static_cast<uint8_t *>(packet), 3, false,
                                50000) > 0;
}
bool eeprom_c::save_array(uint8_t addr, const uint8_t* data,uint8_t len) {
    uint8_t packet[7] = {0}; // NOLINT(*-avoid-c-arrays)
    packet[0]=addr;
    uint8_t transfer_size = 6;
    uint8_t transer_pos = 0;
    transfer_size = std::min(len, transfer_size);
    memcpy(&packet[1],data+transer_pos,transfer_size);
    bool success = i2c_write_timeout_us(PD_I2C_INST, 0b1010000,
                                        static_cast<uint8_t *>(packet), transfer_size+1, false,
                                        50000) > 0;
    sleep_us(100);
    len-= transfer_size;
    transer_pos+=transfer_size;
    while(len > 6){
        memset(&packet,0,7);
        packet[0]=addr+transer_pos;
        transfer_size = std::min(len, transfer_size);
        memcpy(&packet[1],data+transer_pos,transfer_size);
        success = (i2c_write_timeout_us(PD_I2C_INST, 0b1010000,
                                            static_cast<uint8_t *>(packet), transfer_size+1, false,
                                            50000) > 0)&&success;
        sleep_us(100);
        len-= transfer_size;
        transer_pos+=transfer_size;
    }

    return success;
}

uint8_t eeprom_c::read(uint8_t addr) {
  uint8_t data = addr;
  i2c_write_timeout_us(PD_I2C_INST, 0b1010000, &data, 1, true, 50000);
  i2c_read_timeout_us(PD_I2C_INST, 0b1010000, &data, 1, false, 50000);
  return data;
}

uint16_t eeprom_c::read_uint16(uint8_t addr) {
    uint8_t data = addr;
    i2c_write_timeout_us(PD_I2C_INST, 0b1010000, &data, 1, true, 50000);
    uint8_t r_value[2] = {};
    i2c_read_timeout_us(PD_I2C_INST, 0b1010000, reinterpret_cast<uint8_t *>(&r_value), 2, false, 50000);
    uint16_t r_data = (r_value[1] << 8) + (r_value[0]);
    return r_data;
}

