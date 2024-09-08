//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_I2C_FUNCTIONS_H
#define PICO_SFP_UART_I2C_FUNCTIONS_H
#include "config.h"
#include "hardware/i2c.h"
#include "kernel_i2c_flags.h"
#include "pico/stdlib.h"
#include "tusb.h"

#define I2C_INST i2c0
#define SFP_I2C_SDA 16
#define SFP_I2C_SCL 17

/* commands from USB, must e.g. match command ids in kernel driver */
#define CMD_ECHO 0
#define CMD_GET_FUNC 1
#define CMD_SET_DELAY 2
#define CMD_GET_STATUS 3
#define CMD_I2C_IO 4
#define CMD_I2C_BEGIN 1 // flag fo I2C_IO
#define CMD_I2C_END 2   // flag fo I2C_IO

#define STATUS_IDLE 0
#define STATUS_ADDRESS_ACK 1
#define STATUS_ADDRESS_NAK 2

using hid_i2c_packet = struct TU_ATTR_PACKED {
  uint8_t request;                  /**< command request */
  uint8_t address;                  /**< command length */
  uint8_t length;                   /**< command length */
  uint8_t status;                   /**< command status bits */
  uint8_t eeprom_addr;              /**< address to read or write from eeprom*/
  //NOLINTNEXTLINE(*-avoid-c-arrays)
  uint8_t buffer[HID_SIZE - 5 - 1]; /**< data for request */
};

using raw_i2c_request = struct TU_ATTR_PACKED raw_i2c_request{
  uint8_t rhport;
  uint8_t stage;
  tusb_control_request_t const *request;

};
using i2c_request = struct TU_ATTR_PACKED i2c_request{
  hid_i2c_packet *hid_packet;
  raw_i2c_request *raw_request;

};

bool i2c_command(i2c_request request, int return_path);
#endif // PICO_SFP_UART_I2C_FUNCTIONS_H
