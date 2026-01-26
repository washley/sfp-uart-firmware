#pragma clang diagnostic push
#pragma ide diagnostic ignored "fuchsia-default-arguments-declarations"
#pragma ide diagnostic ignored                                                 \
    "cppcoreguidelines-avoid-non-const-global-variables"
#pragma ide diagnostic ignored "misc-non-private-member-variables-in-classes"
#pragma ide diagnostic ignored "altera-struct-pack-align"
//
// Created by john on 8/7/23.
//

#ifndef PICO_SFP_UART_COMMON_H
#define PICO_SFP_UART_COMMON_H
#include "eeprom.h"
#include <cstdint>

struct gpio_default_state {
  uint8_t pin;
  uint8_t pull_en;
  uint8_t pull_dir;
};

struct gpio_translation { // NOLINT(*-pro-type-member-init)
  uint8_t local_pin{};
  uint8_t sfp_pin{};
  char name[15] = ""; // NOLINT(*-avoid-c-arrays)
};

struct speed_reg {
  speed_reg() = default;
#pragma clang diagnostic push
#pragma ide diagnostic ignored "hicpp-signed-bitwise"
  explicit speed_reg(uint16_t data)
      : serdes_speed((data >> 8) & 0x3),serdes_mode((data >> 6) & 0x3), serdes_active((data >> 5) & 0x1),
        eth_speed((data >> 2) & 0x7), eth_active((data >> 1) & 0x1) {};
#pragma clang diagnostic pop
#pragma clang diagnostic push
#pragma ide diagnostic ignored "hicpp-signed-bitwise"
  explicit operator uint16_t () const {
    return (eth_active << 1) + (eth_speed << 2) + (serdes_active << 5) +
           (serdes_active << 6) + (serdes_speed << 8);
  }
#pragma clang diagnostic pop
  uint8_t serdes_mode : 2;   // 1st 3 bits are serdes_speed/ rate adapter mode
  uint8_t serdes_active : 1; // is serdes register active
  uint8_t eth_speed : 3;     // next 3 bits are ethernet speed
  uint8_t eth_active : 1;    // is ethernet speed active
  uint8_t : 1;               // unused
  uint8_t serdes_speed: 2;               // serdes_speed
  uint8_t : 6;
};

static uint16_t mdio_write_sm_addr, mdio_read_sm_addr;
using eeprom_c_t = class eeprom_c;
static eeprom_c_t *eeprom_ptr;

void console_print(const char *inputl, bool newline = true);
void debug_print([[maybe_unused]] const char *request,
                 [[maybe_unused]] bool new_line = true);
void set_rtl_speed(speed_reg reg);
void set_sfp_enable_ms();
void disable_sfp();
void cycle_rtl_pcs_lbk();
void debug_print_exception(uint exc_return, uint ipsr, const struct sw_saved_regs_t* sw_saved_regs);
// disconnect LED from main function and set state to given state
void set_led(uint8_t led,bool state);
// will reconnect LED to its main function
void reset_led(uint16_t led);
//will turn on led 1 or 2 directly and disconnect the main function
void set_led_on(uint16_t led);
//will turn on led 1 or 2 directly and disconnect the main function
void set_led_off(uint16_t led);
//will toggle led 1 or 2 directly and disconnect the main function
void toggle_led(uint16_t led);
void flash_led(uint16_t led);
void set_link_led();
void set_cdc_led();
void clear_link_led();
void clear_cdc_led();
void set_rtl_timeout(uint32_t timeout);
void disable_rtl_timeout();
void enable_rtl_timeout();


[[maybe_unused]] void toggle_link_led();

[[maybe_unused]] void toggle_cdc_led();


#endif // PICO_SFP_UART_COMMON_H

#pragma clang diagnostic pop