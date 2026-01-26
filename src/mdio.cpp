#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
#pragma ide diagnostic ignored "readability-suspicious-call-argument"
#pragma ide diagnostic ignored "llvm-include-order"
//
// Created by john on 8/24/23.
//
#include "mdio.h"
#include "config.h"
#include "pico/stdlib.h"
uint rtl8221b_mdio_clock(bool read, uint bit) {
  busy_wait_us(1);
  gpio_put(MDC_PIN, false);
  if (!read) {
    if (bit != 0) {
      gpio_set_dir(MDIO_PIN, GPIO_IN);
    } else {
      gpio_set_dir(MDIO_PIN, GPIO_OUT);
      gpio_put(MDIO_PIN, false);
    }
  }
  busy_wait_us(1);
  gpio_put(MDC_PIN, true);
  asm("nop"); // NOLINT(*-no-assembler)
  if (read) {
    bit = static_cast<uint>(gpio_get(MDIO_PIN));
  }
  return bit;
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
#pragma ide diagnostic ignored "readability-identifier-length"
uint16_t rtl8221b_read_mdio(uint addr, uint st, uint op, uint reg) {

  // PRE_32
  for (int i = 0; i < 32; i++) {
    rtl8221b_mdio_clock(false, 1);
  }

  // ST
  for (int i = 0; i < 2; i++) {
    uint const bit = (st >> (1 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // OP
  for (int i = 0; i < 2; i++) {
    auto bit = (op >> (1 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // PA5
  for (int i = 0; i < 5; i++) {
    uint const bit = (addr >> (4 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // RA5
  for (int i = 0; i < 5; i++) {
    uint const bit = (reg >> (4 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // TA
  gpio_set_dir(MDIO_PIN, GPIO_IN);
  rtl8221b_mdio_clock(true, 0);
  rtl8221b_mdio_clock(true, 0);

  uint16_t data = 0;

  for (int i = 0; i < 16; i++) {
    data <<= 1;

    data |= rtl8221b_mdio_clock(true, 0);
  }
  gpio_put(MDC_PIN, false);
  gpio_set_dir(MDIO_PIN, GPIO_IN);

  return data;
}
#pragma clang diagnostic pop

#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-identifier-length"
void rtl8221b_write_mdio(uint addr, uint st, uint op, uint reg, uint val) {

  // PRE_32
  for (int i = 0; i < 32; i++) {
    rtl8221b_mdio_clock(false, 1);
  }

  // ST
  for (int i = 0; i < 2; i++) {
    uint const bit = (st >> (1 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // OP
  for (int i = 0; i < 2; i++) {
    uint const bit = (op >> (1 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // PA5
  for (int i = 0; i < 5; i++) {
    uint const bit = (addr >> (4 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // RA5
  for (int i = 0; i < 5; i++) {
    uint const bit = (reg >> (4 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // TA
  rtl8221b_mdio_clock(false, 1);
  rtl8221b_mdio_clock(false, 0);

  for (int i = 0; i < 16; i++) {
    uint const bit = (val >> (15 - i)) & 0x01;

    rtl8221b_mdio_clock(false, bit);
  }

  // gpio_set_dir(MDIO_PIN, GPIO_IN);
  // for (int i = 0; i < 40; i++) {
  //   rtl8221b_mdio_clock(false, 1);
  // }
  sleep_us(1);
  gpio_put(MDC_PIN, false);
  busy_wait_us(1);
  gpio_set_dir(MDIO_PIN, GPIO_IN);
}
#pragma clang diagnostic pop

void rtl8221b_write_reg(uint phy_addr, uint addr, uint reg, uint val) {
  rtl8221b_write_mdio(phy_addr, 0, 0, addr,
                      reg); // write to register 13 the address we want
  rtl8221b_write_mdio(phy_addr, 0, 1, addr,
                      val); // write to register 14 the register we want
}

uint16_t rtl8221b_read_reg(uint phy_addr, uint addr, uint reg) {
  rtl8221b_write_mdio(phy_addr, 0, 0, addr,
                      reg); // write to register 13 the address we want
  uint16_t const val = rtl8221b_read_mdio(
      phy_addr, 0, 3, addr); // write to register 14 the actual value
  return val;
}

void rtl8221b_write_reg_22(uint phy_addr, uint addr, uint reg, uint val) {
  rtl8221b_write_mdio(phy_addr, 1, 1, 13,
                      addr); // write to register 13 the address we want
  rtl8221b_write_mdio(phy_addr, 1, 1, 14,
                      reg); // write to register 14 the register we want
  rtl8221b_write_mdio(
      phy_addr, 1, 1, 13,
      0x4000 + addr); // write to register 13 b'01000000' + the address
  rtl8221b_write_mdio(phy_addr, 1, 1, 14,
                      val); // write to register 14 the actual value
}

uint16_t rtl8221b_read_reg_22(uint phy_addr, uint addr, uint reg) {
  rtl8221b_write_mdio(phy_addr, 1, 1, 13,
                      addr); // write to register 13 the address we want
  rtl8221b_write_mdio(phy_addr, 1, 1, 14,
                      reg); // write to register 14 the register we want
  rtl8221b_write_mdio(
      phy_addr, 1, 1, 13,
      0x4000 + addr); // write to register 13 b'01000000' + the address
  uint16_t const val = rtl8221b_read_mdio(
      phy_addr, 1, 3, 14); // write to register 14 the actual value
  return val;
}

#pragma clang diagnostic pop