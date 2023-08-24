//
// Created by john on 8/24/23.
//
#include "pico/stdlib.h"
#include "mdio.h"
#include "config.h"
#include "mdio-write.pio.h"

#define mdio_write_wrap_target 0
#define mdio_write_wrap 4
static uint mdio_write_addr, mdio_read_addr;

//static const uint16_t mdio_write_program_instructions[] = {
//        //     .wrap_target
//        0xe03f,  //  0: set    x, 31           side 0
//        0xe101,  //  1: set    pins, 1         side 0 [1]
//        0x1141,  //  2: jmp    x--, 1          side 1 [1]
//        0x6101,  //  3: out    pins, 1         side 0 [1]
//        0x1103,  //  4: jmp    3               side 1 [1]
//        //     .wrap
//};
//
//static const struct pio_program mdio_write_program = {
//        .instructions = mdio_write_program_instructions,
//        .length = 5,
//        .origin = -1,
//};
//
//inline pio_sm_config mdio_write_program_get_default_config(uint addr) {
//    pio_sm_config c = pio_get_default_sm_config();
//    sm_config_set_wrap(&c, addr + mdio_write_wrap_target, addr + mdio_write_wrap);
//    sm_config_set_sideset(&c, 1, false, false);
//    return c;
//}

#define mdio_read_wrap_target 13
#define mdio_read_wrap 13

static const uint16_t mdio_read_program_instructions[] = {
        0xe03f,  //  0: set    x, 31           side 0
        0xe101,  //  1: set    pins, 1         side 0 [1]
        0x1141,  //  2: jmp    x--, 1          side 1 [1]
        0xf02d,  //  3: set    x, 13           side 1
        0x6101,  //  4: out    pins, 1         side 0 [1]
        0x1144,  //  5: jmp    x--, 4          side 1 [1]
        0xe180,  //  6: set    pindirs, 0      side 0 [1]
        0xf101,  //  7: set    pins, 1         side 1 [1]
        0xa142,  //  8: nop                    side 0 [1]
        0xf12f,  //  9: set    x, 15           side 1 [1]
        0xa042,  // 10: nop                    side 0
        0x4001,  // 11: in     pins, 1         side 0
        0x114a,  // 12: jmp    x--, 10         side 1 [1]
        //     .wrap_target
        0xf081,  // 13: set    pindirs, 1      side 1
        //     .wrap
};

static const struct pio_program mdio_read_program = {
        .instructions = mdio_read_program_instructions,
        .length = 14,
        .origin = -1,
};

inline pio_sm_config mdio_read_program_get_default_config(uint addr) {
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, addr + mdio_read_wrap_target, addr + mdio_read_wrap);
    sm_config_set_sideset(&c, 1, false, false);
    return c;
}

//inline void mdio_write_init(PIO pio, uint sm, uint addr, uint gpio) {
//    pio_gpio_init(pio, gpio);
//    pio_gpio_init(pio, gpio + 1);
//    pio_sm_config c = mdio_write_program_get_default_config(addr);
//    sm_config_set_out_pins(&c, gpio, 1);
//    sm_config_set_set_pins(&c, gpio, 1);
//    sm_config_set_sideset_pins(&c, gpio + 1);
//    pio_sm_set_consecutive_pindirs(pio, sm, gpio, 2, true);
//    sm_config_set_out_shift(&c, false, true,
//                            16);  // pull half-words, MSB first, auto
//    sm_config_set_clkdiv(&c, 3);  // Run at 50/6 = <10MHz (4x data rate)
//    pio_sm_init(pio, sm, addr, &c);
//}

inline void mdio_read_init(PIO pio, uint sm, uint addr, uint gpio) {
    pio_gpio_init(pio, gpio);
    pio_gpio_init(pio, gpio + 1);
    pio_sm_config c = mdio_read_program_get_default_config(addr);
    sm_config_set_in_pins(&c, gpio);
    sm_config_set_out_pins(&c, gpio, 1);
    sm_config_set_set_pins(&c, gpio, 1);
    sm_config_set_sideset_pins(&c, gpio + 1);
    pio_sm_set_consecutive_pindirs(pio, sm, gpio, 2, true);
    sm_config_set_out_shift(&c, false, true,
                            16);  // pull half-words, MSB first, auto
    sm_config_set_in_shift(&c, false, true,
                           16);   // push half-words, MSB first, auto
    sm_config_set_clkdiv(&c, 3);  // Run at 50/6 = <10MHz (4x data rate)
    pio_sm_init(pio, sm, addr, &c);
}
void rtl8221b_sm_init(){
    mdio_write_sm_addr = pio_add_program(pio0, &mdio_write_program);
    mdio_read_sm_addr = pio_add_program(pio1, &mdio_read_program);
}

void rtl8221b_write_mdio(uint addr, uint reg, uint val) {
    uint16_t op = 0x5002 | (addr << 7) | (reg << 2);  // b0101aaaaarrrrr10
    mdio_write_init(pio0, MDIOWRITESM, mdio_write_sm_addr, MDIO_PIN);
    pio_sm_put(pio0, MDIOWRITESM, op << 16);
    pio_sm_put(pio0, MDIOWRITESM, (uint16_t) val << 16);
    pio_sm_set_enabled(pio0, MDIOWRITESM, true);
    sleep_us(40);
    pio_sm_set_enabled(pio0, MDIOWRITESM, false);
    //sleep_us(35); //give PIO time todo stuff
}

uint16_t rtl8221b_read_mdio(uint addr, uint reg) {
    uint16_t op = 0x6000 | (addr << 7) | (reg << 2);  // b0110aaaaarrrrr00
    mdio_read_init(pio1, MDIOREADSM, mdio_read_sm_addr, MDIO_PIN);
    pio_sm_put(pio1, MDIOREADSM, op << 16);
    pio_sm_set_enabled(pio1, MDIOREADSM, true);
    uint16_t val = (uint16_t) pio_sm_get_blocking(pio1, MDIOREADSM);
    pio_sm_set_enabled(pio1, MDIOREADSM, false);
    return val;
}

void rtl8221b_write_reg(uint phy_addr,uint addr, uint reg, uint val) {
    rtl8221b_write_mdio(phy_addr,13,addr); //write to register 13 the address we want
    rtl8221b_write_mdio(phy_addr,14,reg); //write to register 14 the register we want
    rtl8221b_write_mdio(phy_addr,13,0x4000+addr); //write to register 13 b'01000000' + the address
    rtl8221b_write_mdio(phy_addr,14,val); //write to register 14 the actual value
}

uint16_t rtl8221b_read_reg(uint phy_addr,uint addr, uint reg) {
    rtl8221b_write_mdio(phy_addr,13,addr); //write to register 13 the address we want
    rtl8221b_write_mdio(phy_addr,14,reg); //write to register 14 the register we want
    rtl8221b_write_mdio(phy_addr,13,0x4000+addr); //write to register 13 b'01000000' + the address
    uint16_t val = rtl8221b_read_mdio(phy_addr,14); //write to register 14 the actual value
    return val;
}

