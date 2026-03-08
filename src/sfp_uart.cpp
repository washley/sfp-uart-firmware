#pragma clang diagnostic push
#pragma ide diagnostic ignored "fuchsia-statically-constructed-objects"
#pragma ide diagnostic ignored                                                 \
    "cppcoreguidelines-avoid-non-const-global-variables"
#include <sys/cdefs.h>
#include <valarray>
#include "hardware/structs/vreg_and_chip_reset.h"
// SPDX-License-Identifier: MIT
/*
 * Copyright 2023 John "Whinis" Turner
 * <e4246d8e86dbd44ab792be0a88180dcb@whinis.com>
 *
 * This file is based on a file originally part of the
 * https://github.com/Noltari/pico-uart-bridge project from the following author
 * Copyright 2021 Álvaro Fernández Rojas <noltari@gmail.com>
 */
#include "common.h"
#include "config.h"
#include "hardware/i2c.h"
#include "hardware/uart.h"
#include "i2c_functions.h"
#include "inc/lib/PD_UFP.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "uart_handler.h"

extern "C" {
#include "tusb.h"
#ifdef DEEP_DEBUG
#include "m0FaultDispatch.h"
#include <hardware/exception.h>
#endif
}

#include <cstdio>
#include <hardware/clocks.h>


static array<char, 5> clear = {0x1b, 0x5b, 0x32, 0x4a, 0}; // NOLINT(*-use-anonymous-namespace)

class PD_UFP_c PD_UFP;
class cdc_handler cdc;

#ifndef MIN
#define MIN(a, b) ((a > b) ? b : a)
#endif /* MIN */

extern uart_id_t UART_ID;
extern uart_data_t UART_DATA;
PIO_Uart uart;

bool core1 = false;
bool has_rtl = false;
uint8_t cdc_con = 0;

struct led_container {
    bool led_state{};
    bool led_active{};
    bool function_state{};
    uint16_t led_pin{};
    uint32_t time_since_flip = 0;
    uint32_t flips = 0;
}__attribute__((aligned(16))) __attribute__((packed));

std::array<led_container, 2> config_leds = {
    {
        {
            .led_state = false,
            .led_active = true,
            .function_state = false,
            .led_pin = UART_CON_PIN
        },
        {
            .led_state = false,
            .led_active = true,
            .function_state = false,
            .led_pin = RTL_LINK_PIN
        },
    }
};

enum class RTL_STATE_MACHINE { // NOLINT(*-enum-size)
    RTL_MODE_BOOT = 0,
    RTL_MODE_RESET = 1,
    RTL_MODE_SETTINGS = 2,
    RTL_MODE_LINK = 3,
    RTL_MODE_ACTIVE = 4,
    RTL_MODE_SERDES_RESET=5
};


enum class SFP_STATE_MACHINE { // NOLINT(*-enum-size)
    SFP_DISABLE = 0,
    SFP_BOD_DISABLE = 1,
    SFP_ENABLE = 2,
    SFP_BOD_ENABLE = 3
};

// part of RTL state machine, holds whenever checks should be made and current state
uint32_t lastCheckMs = 0;
uint32_t lastStateCheckMs = 0;
uint32_t send_welcome_ms = 0;
uint32_t next_check = 150;
RTL_STATE_MACHINE rtl_state = RTL_STATE_MACHINE::RTL_MODE_BOOT;
SFP_STATE_MACHINE sfp_state = SFP_STATE_MACHINE::SFP_DISABLE;
uint8_t rtl_serdes_mode = 2;
uint32_t sfp_reset_ms = 200;
uint32_t sfp_reset_timeout = 15000;
uint32_t loop_count;
speed_reg speed_reg_data = speed_reg(0);


_Noreturn void core1_entry();

#ifndef NDEBUG
#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-function-cognitive-complexity"
void debug_print_mdio() {
    console_print(clear.data());
    if (has_rtl && rtl_state != RTL_STATE_MACHINE::RTL_MODE_RESET) {
        uint const rtl8221b_addr = 0;
        char stor[15];
        uint16_t val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x697A);
        debug_print("Link(0x697A.15):", false);
        if (val & 0x8000) {
            debug_print(" Yes");
        } else {
            debug_print(" No");
        }
        uint8_t mode = val & 0b0000000000011111;
        debug_print("SDS option mode(0x697A.5:0):", false);
        switch (mode) {
            case 0:
                debug_print(" 2500Base-X+SGMII");
                break;
            case 1:
                debug_print(" HiSGMII+SGMII");
                break;
            case 2:
                debug_print(" 2500Base-X");
                break;
            case 3:
                debug_print(" HiSGMII");
                break;
            default:
                debug_print(" Unknown ", false);
                hex_to_str_16(mode, stor);
                debug_print(stor);
                break;
        }

        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x6A04) & 0b0000011100000000;
        debug_print("MDIO select(0x6A04.10:8):", false);
        switch (val >> 8) {
            case 0b100:
                debug_print(" SGMII");
                break;
            case 0b101:
                debug_print(" HiSGMII/2500BASE-X");
                break;
            default:
                debug_print(" Unknown ", false);
                hex_to_str_16(val >> 8, stor);
                debug_print(stor);
                break;
        }
        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758C) & 0b0000000000000001;
        debug_print("SERDES Signal Detect(0x758C.0):", false);
        if (val) {
            debug_print(" Yes");
        } else {
            debug_print(" No");
        }
        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758D);
        debug_print("SERDES Link(0x758D.3):", false);
        if (val & 0b0000000000000010) {
            debug_print(" Up");
        } else {
            debug_print(" Down");
        }
        debug_print("SERDES All Channel OK (0x758D.2):", false);
        if (val & 0b0000000000000100) {
            debug_print(" Yes");
        } else {
            debug_print(" No");
        }
        debug_print("SERDES Link Change (0x758D.1):", false);
        if (val & 0b0000000000001000) {
            debug_print(" Up");
        } else {
            debug_print(" Down");
        }
        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x7580) & 0b1000000000011111;
        debug_print("SERDES Mode:", false);
        switch (val & 0b0000000000011111) {
            case 0b00010:
                debug_print(" SGMII");
                break;
            case 0b10010:
                debug_print(" HiSGMII");
                break;
            case 0b10110:
                debug_print(" 2500BASE-X");
                break;
            case 0b11111:
                debug_print(" Off");
                break;
                break;
            default:
                debug_print(" Unknown ", false);
                hex_to_str_16(val & 0b0000000000011111, stor);
                debug_print(stor);
                break;
        }
        val = rtl8221b_read_reg(rtl8221b_addr, 31, 0xA434) & 0b0000011000110100;
        debug_print("Eth Link:", false);
        if ((val & 0b0000000000000100) >> 2 == 1) {
            debug_print(" Up");
        } else {
            debug_print(" Down");
        }
        debug_print("Eth Mode:", false);
        switch ((val & 0b0000011000000000) >> 9) {
            case 0b00:
                switch ((val & 0b0000000000110000) >> 4) {
                    case 0b00:
                        debug_print(" 10M");
                        break;
                    case 0b01:
                        debug_print(" 100M");
                        break;
                    case 0b10:
                        debug_print(" 1G");
                        break;
                    default:
                        debug_print(" Unknown ", false);
                        hex_to_str_16((val & 0b0000011000000000) >> 9, stor);
                        debug_print(stor);
                        break;
                }
                break;
            case 0b01:
                debug_print(" 2.5G");
                break;
            default:
                debug_print(" Unknown ", false);
                hex_to_str_16((val & 0b0000011000000000) >> 9, stor);
                debug_print(stor);
                break;
        }
    }
    debug_print("Pin Status:");
    uart.print_pin_state();
}

void debug_print_pd() {
    console_print(clear.data());

    char str[15];
    PD_STATUS_s stat = PD_UFP.get_status();

    debug_print("PD Init:", false);
    if (stat.status_initialized) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    debug_print("PD Attached:", false);
    if (stat.status_attached) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    debug_print("PD Cap Received:", false);
    if (stat.status_src_cap_received) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    debug_print("PD Wait Src Cap:", false);
    if (stat.wait_src_cap) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    debug_print("PD Wait PS Rdy:", false);
    if (stat.wait_ps_rdy) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    debug_print("PD Send Request:", false);
    if (stat.send_request) {
        debug_print(" Yes");
    } else {
        debug_print(" No");
    }

    if (PD_UFP.is_power_ready()) {
        debug_print("PD Current:", false);
        snprintf(reinterpret_cast<char *>(str), 10, "%lu", PD_UFP.get_current() *10);
        debug_print(str, false);
        debug_print(" ma");
        debug_print("PD Voltage:", false);
        snprintf(reinterpret_cast<char *>(str), 10, "%f", PD_UFP.get_voltage()*0.050f);
        debug_print(str, false);
        debug_print(" V");
    }
}
#endif
void cycle_rtl_soft_rst() {
    constexpr uint rtl8221b_addr = 0;
    uint16_t const val = rtl8221b_read_reg(rtl8221b_addr, 1, 0);
    rtl8221b_write_reg(rtl8221b_addr, 1, 0,
                       (val & 0b0111111111111111) + 1);
}

void set_rtl_leds() {
    // Set RTL LED Config
    rtl8221b_write_reg(0, 31, 0xD032, 0b0000000000000000); // LED0 On all speeds
    rtl8221b_write_reg(0, 31, 0xD034, 0b0000000000000000); // LED1 On 1000mbps
    rtl8221b_write_reg(0, 31, 0xD036, 0b0000000000000000); // LED2 On 2.5gbps
    uint16_t const val = rtl8221b_read_reg(0, 31, 0xD040);
    rtl8221b_write_reg(0, 31, 0xD040, (val & 0b1111111111100000)); // only LED0 blinks
}

void set_rtl_speed(const speed_reg reg) {
    constexpr uint rtl8221b_addr = 3;
    uint16_t val = 0;
    if (reg.serdes_active) {
        rtl_serdes_mode = reg.serdes_mode;
        rtl8221b_write_reg(
            rtl8221b_addr, 30, 0x75f3,
            0); // undocumented thingy according to
        // https://lore.kernel.org/lkml/30e4fb909f5fac1734562c9822e5d72b5c0497cf.1682163424.git.daniel@makrotopia.org/
        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x697A);
        rtl8221b_write_reg(rtl8221b_addr, 30, 0x697A,
                           (val & 0b1111111111100000) + rtl_serdes_mode);
        rtl8221b_write_reg(rtl8221b_addr, 30, 0x6a04, 0x0503);
        switch (rtl_serdes_mode) {
            case 0:
            case 2:
            default:
                rtl8221b_write_reg(rtl8221b_addr, 30, 0x6f10, 0xd455);
                break;
            case 1:
            case 3:
                rtl8221b_write_reg(rtl8221b_addr, 30, 0x6f10, 0xd433);
                break;
        }
        rtl8221b_write_reg(rtl8221b_addr, 30, 0x6f11, 0x8020);
        rtl8221b_write_reg(0, 30, 0x7588, 0x2); // disable HiSGMII rate neogitiation
        rtl8221b_write_reg(0, 30, 0x7589, 0x71D0);
        rtl8221b_write_reg(0, 30, 0x7587, 0x3);
    }
    // update compatibility value
    val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x75B5);
    rtl8221b_write_reg(rtl8221b_addr, 30, 0x75B5,
                       (val & 0b1111111111111000) + 0x8);
    if (reg.eth_active) {
        // set serdes speed
        val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x7582);
        uint16_t speed1 = reg.eth_speed & 0x3;
        uint16_t speed2 = 0;

        //set to 2.5g if 3
        if (speed1 == 3) {
            speed1 = 1;
            speed2 = 1;
        }

        val = (val & 0b1100111111111100) + speed1 + speed2;
        rtl8221b_write_reg(rtl8221b_addr, 30, 0x7852, val);

        //set eth speed
        val = rtl8221b_read_reg(rtl8221b_addr, 1, 0);
        uint16_t speed3 = 0;
        uint16_t speed4 = 0;
        if (reg.eth_speed >=2) { //if speed is 2.5g or 1g then set bit 6
            speed3 = 1 << 6;
        }
        if (reg.eth_speed%2) {
            speed4 = 1 <<13;
        }
        val = (val & 0b1101111110111111) + speed3 + speed4;
        if (reg.eth_speed == 3) {
            val = (val & 0b1111111111000011) + 0b011000; //set speed to 2.5g
        }
        rtl8221b_write_reg(rtl8221b_addr, 1, 0, val);
        val = rtl8221b_read_reg(rtl8221b_addr, 1, 0);
#ifndef NDEBUG
#endif

    }
    set_rtl_leds();
    cycle_rtl_soft_rst(); // soft reset apparently required.
    cycle_rtl_pcs_lbk();
}

void cycle_rtl_pcs_lbk() {
    constexpr uint rtl8221b_addr = 3;
    // cycle ETH link check
    // Disable PCS LBK
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr, 31, 0xA400);
    rtl8221b_write_reg(rtl8221b_addr, 31, 0xA400,
                       (val & 0b1011111111111111) | (1 << 14));
    while ((rtl8221b_read_reg(rtl8221b_addr, 31, 0xA434) & 0x4) == 0) {
        busy_wait_ms(1);
    }
    // enable PCS LBK
    val = rtl8221b_read_reg(rtl8221b_addr, 31, 0xA400);
    rtl8221b_write_reg(rtl8221b_addr, 31, 0xA400, (val & 0b1011111111111111));
    // Force ethernet up
    val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x697A);
    rtl8221b_write_reg(rtl8221b_addr, 30, 0x697A,
                       (val & 0b011111111111111) + (1 << 15));
}

// disconnect LED from main function and set state to given state
void set_led(uint8_t led, bool state) {
    if (led > config_leds.size()) {
        return;
    }
    led_container *current_led = &config_leds.at(led - 1);
    current_led->led_active = false;
    current_led->led_state = state;
}

// will reconnect LED to its main function
void reset_led(uint16_t led) {
    if (led > config_leds.size()) {
        return;
    }
    led_container *current_led = &config_leds.at(led - 1);
    current_led->led_active = true;
}

//will turn on led 1 or 2 directly and disconnect the main function
void set_led_on(uint16_t led) {
    set_led(led, true);
}

//will turn on led 1 or 2 directly and disconnect the main function
void set_led_off(uint16_t led) {
    set_led(led, false);
}

//will toggle led 1 or 2 directly and disconnect the main function
void toggle_led(uint16_t led) {
    led_container *current_led = &config_leds.at(led - 1);
    set_led(led, !current_led->led_state);
}

//will toggle led 1 or 2 directly and disconnect the main function
void flash_led(uint16_t led) {
    led_container *current_led = &config_leds.at(led - 1);
    current_led->flips = 10;
    current_led->time_since_flip = to_ms_since_boot(get_absolute_time());
    toggle_led(led);
}


void set_link_led() {
    led_container *current_led = &config_leds.at(1);
    current_led->function_state = true;
}

void set_cdc_led() {
    led_container *current_led = &config_leds.at(0);
    current_led->function_state = true;
}

void clear_link_led() {
    led_container *current_led = &config_leds.at(1);
    current_led->function_state = false;
}

void clear_cdc_led() {
    led_container *current_led = &config_leds.at(0);
    current_led->function_state = false;
}

[[maybe_unused]] void toggle_link_led() {
    led_container *current_led = &config_leds.at(1);
    current_led->function_state = !current_led->function_state;
}

[[maybe_unused]] void toggle_cdc_led() {
    led_container *current_led = &config_leds.at(0);
    current_led->function_state = !current_led->function_state;
}

[[maybe_unused]] void set_rtl_timeout(uint32_t timeout) {
    sfp_reset_timeout = timeout;
}

[[maybe_unused]] void disable_rtl_timeout() {
    sfp_reset_timeout = 0;
}

[[maybe_unused]] void enable_rtl_timeout() {
    sfp_reset_timeout = 30000;
}

void disable_serdes() {
    constexpr uint rtl8221b_addr = 0;
    uint16_t const val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x7581);
    rtl8221b_write_reg(rtl8221b_addr, 30, 0x7581,
                       (val & 0b1111111111111100));
}

void enable_serdes() {
    constexpr uint rtl8221b_addr = 0;
    uint16_t const val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x7581);
    rtl8221b_write_reg(rtl8221b_addr, 30, 0x7581,
                       (val & 0b1111111111111100)+3);
}


#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-pro-type-vararg"
#pragma ide diagnostic ignored "cert-err33-c"

// This function resets the PHY until it gets a lock, no idea why I need todo
// this.
void handle_rtl_reset() {
    char str[10]; // NOLINT(*-avoid-c-arrays)
    uint32_t const msSinceBoot = to_ms_since_boot(get_absolute_time());
    PD_STATUS pd_stat = PD_UFP.get_status();

    // if it's time to turn on the media stick and
    // either no PD is detected or its detected and active
    if (next_check > 0 && msSinceBoot - lastStateCheckMs > next_check &&
        (
            !pd_stat.status_attached
            || (
                pd_stat.status_attached &&
                PD_UFP.is_power_ready() != 0
            )
        )
    ) {
        uint16_t val = 0;
        bool update_check = false;
        if (rtl_state != RTL_STATE_MACHINE::RTL_MODE_BOOT && cdc.get_board_type()==board_type::none) {
            return;
        }
        switch (rtl_state) {
            // If we are in a reset state, then turn the RST pin high and go to wait for good state
            case RTL_STATE_MACHINE::RTL_MODE_RESET:
                debug_print("RTL Reset High");
                snprintf(reinterpret_cast<char *>(str), 10, "%lu", msSinceBoot);
                debug_print(str);
                debug_print("\r\n");
                gpio_put(PHY_RST_PIN, true);
                rtl_state = RTL_STATE_MACHINE::RTL_MODE_BOOT;
                next_check = 100;
                update_check = true;
                break;
            // If we have just turned on or after reset we check for a functioning device
            // This is done by checking for the ID not being zero or FFFF at MMD 1 register 3
            case RTL_STATE_MACHINE::RTL_MODE_BOOT: {
                // if we have set a board type then no more checks needed
                if (cdc.get_board_type()==board_type::none || cdc.get_board_type()==board_type::sfp_buddy) {
                    uint16_t const data = rtl8221b_read_reg(3, 1, 0x003);
                    if (cdc.get_board_type() == board_type::none) {
                        if (data == 0) {
                            // diable further RTL queries
                            next_check = 0;
                            cdc.set_board_type(board_type::sfp2);
                            console_print("Media Converter Missing, assuming SFP2");
                        } else {
                            cdc.set_board_type(board_type::sfp_buddy);
                            has_rtl = true;
                            console_print("Media Converter Found");
                        }
                        rtl_state = RTL_STATE_MACHINE::RTL_MODE_SETTINGS;
                    }else if(data != 0xFFFF) {
                        rtl_state = RTL_STATE_MACHINE::RTL_MODE_SETTINGS;
                    }
                }
                next_check = 10;
                update_check = true;
                break;
            }
            case RTL_STATE_MACHINE::RTL_MODE_SETTINGS: {
                rtl_state = RTL_STATE_MACHINE::RTL_MODE_LINK;
                update_check = true;
                debug_print("RTL Settings set");
                snprintf(reinterpret_cast<char *>(str), 10, "%lu", msSinceBoot);
                debug_print(str);
                debug_print("\r\n");
                set_rtl_speed(speed_reg_data);
                // Set RTL LED Config
                set_rtl_leds();

                break;
            }
            case RTL_STATE_MACHINE::RTL_MODE_LINK: {
                val = rtl8221b_read_reg(0, 30, 0x758D);
                //if we get a link
                if ((val & 0b0000000000000100) != 0) {
                    debug_print("Link Active");
                    snprintf(reinterpret_cast<char *>(str), 10, "%lu", msSinceBoot);
                    debug_print(str);
                    debug_print("\r\n");
                    set_link_led();
                    rtl_state = RTL_STATE_MACHINE::RTL_MODE_ACTIVE;
                    update_check = true;
                }
                break;
            }
            case RTL_STATE_MACHINE::RTL_MODE_ACTIVE:
                val = rtl8221b_read_reg(0, 30, 0x758D);
                // if link becomes inactive
                if ((val & 0b0000000000000100) == 0) {
                    debug_print("Link Inactive");
                    snprintf(reinterpret_cast<char *>(str), 10, "%lu", msSinceBoot);
                    debug_print(reinterpret_cast<char *>(str));
                    debug_print("\r\n");
                    clear_link_led();
                    rtl_state = RTL_STATE_MACHINE::RTL_MODE_LINK;
                    update_check = true;
                }
                break;
            case RTL_STATE_MACHINE::RTL_MODE_SERDES_RESET:
                enable_serdes();
                rtl_state = RTL_STATE_MACHINE::RTL_MODE_LINK;
                update_check = true;
                break;
            default:
                break;
        }
        //if we performed a function this round or are active
        if (update_check) {
            lastStateCheckMs = msSinceBoot;
            lastCheckMs = msSinceBoot;
        }
    }
    if (sfp_reset_timeout > 0 && msSinceBoot - lastCheckMs > sfp_reset_timeout) {
        lastCheckMs = to_ms_since_boot(get_absolute_time());
        if (rtl_state != RTL_STATE_MACHINE::RTL_MODE_ACTIVE) {
            debug_print("Reset SERDES Low");
            snprintf(reinterpret_cast<char *>(str), 10, "%lu", msSinceBoot);
            debug_print(str);
            debug_print("\r\n");
            clear_link_led();
            gpio_put(PHY_RST_PIN, false);
            rtl_state = RTL_STATE_MACHINE::RTL_MODE_RESET;
            lastStateCheckMs = msSinceBoot;
        }
    }
}

#pragma clang diagnostic pop

// function to disable the SFP power
void disable_sfp() {
    gpio_disable_pulls(SFP_EN_PIN);
    gpio_set_dir(SFP_EN_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)
    gpio_put(SFP_EN_PIN, false);
    sfp_state = SFP_STATE_MACHINE::SFP_DISABLE;
}

// function that allows other sections to start a SFP enable sequence
void set_sfp_enable_ms() {
    sfp_reset_ms = to_ms_since_boot(get_absolute_time());
}

// handles the states required to reset the SFP port
// First disables Brownout and then waits for a time and enables the

void handle_sfp_reset() {
    if (sfp_state == SFP_STATE_MACHINE::SFP_DISABLE && sfp_reset_ms > 0 && to_ms_since_boot(get_absolute_time()) -
        sfp_reset_ms > 10) {
        set_sys_clock_48mhz();
        vreg_and_chip_reset_hw->bod = (0x0e << VREG_AND_CHIP_RESET_BOD_VSEL_LSB) | 0;
        sfp_state = SFP_STATE_MACHINE::SFP_BOD_DISABLE;
    }
    if (sfp_state == SFP_STATE_MACHINE::SFP_BOD_DISABLE && sfp_reset_ms > 0 && to_ms_since_boot(get_absolute_time()) -
        sfp_reset_ms > 50) {
        gpio_set_dir(SFP_EN_PIN, GPIO_IN); // NOLINT(*-implicit-bool-conversion)
        gpio_pull_up(SFP_EN_PIN);
        console_print("SFP Enabled");
        sfp_state = SFP_STATE_MACHINE::SFP_ENABLE;
    }
    if (sfp_state == SFP_STATE_MACHINE::SFP_ENABLE && sfp_reset_ms > 0 && to_ms_since_boot(get_absolute_time()) -
        sfp_reset_ms > 100) {
        vreg_and_chip_reset_hw->bod = (0x0e << VREG_AND_CHIP_RESET_BOD_VSEL_LSB) | 1;
        set_sys_clock_pll(PLL_SYS_VCO_FREQ_HZ,PLL_SYS_POSTDIV1,PLL_SYS_POSTDIV2);
        sfp_reset_ms = 0;
        sfp_state = SFP_STATE_MACHINE::SFP_BOD_ENABLE;
    }
}

void handle_welcome_message() {
    if (send_welcome_ms > 0 && cdc_con == 1 && send_welcome_ms < to_ms_since_boot(get_absolute_time())) {
        cdc.cdc_print_to_usb(clear.data());
        cdc.cdc_print_to_usb("Media Buddy Command Console\r\n");
        cdc.cmd_version();
        cdc.cdc_print_to_usb("\r\n");
        cdc.cdc_print_to_usb(">");
        send_welcome_ms = 0;
    }
}


void loop2() {
    tud_task(); // all USB on core 2
#if ENABLE_PD == true
    PD_UFP.run(); // Power Delivery on Core 2
#endif


    if (tud_cdc_n_connected(1)) {
        cdc_con = 1;
        if (cdc_con == 1 && cdc_con != config_leds.at(0).function_state) {
            debug_print("CDC Console Connected");
            send_welcome_ms = to_ms_since_boot(get_absolute_time()) + 15;
        }
        cdc.usb_cdc_console_process();
    } else {
        if (cdc_con == 0 && cdc_con != config_leds.at(0).function_state) {
            debug_print("CDC Console Disconnected");
        }
        cdc_con = 0;
    }

    //set console access led
    if (cdc_con == 1) {
        set_cdc_led();
    } else {
        clear_cdc_led();
    }

    //state machine that handles resetting the RTL8221b
    handle_rtl_reset();

    //state machine that handles resetting the SFP module
    handle_sfp_reset();

    handle_welcome_message();

#ifndef NDEBUG
    loop_count++;
    if (loop_count >= INT32_MAX - 2) {
        loop_count = 0;
    }
    if (loop_count % 450 == 0) {
        debug_print_pd();
        debug_print("");
    }
#endif
}


void loop() {
    //core 1 only handles uart from sfp
    uart.process();

    //loop through our LEDs and set state if needed
    uint32_t current_time = to_ms_since_boot(get_absolute_time());
    std::for_each(config_leds.begin(), config_leds.end(), [&current_time](auto &current_led) {
        bool led_state = current_led.function_state;

        // if we are not on main function led_state is based off led_state not function_state
        if (!current_led.led_active) {
            led_state = current_led.led_state;
        }

        //if we have flips and have not flipped recently then flip and set state
        if (current_led.flips > 0 && (current_time - current_led.time_since_flip > 500)) {
            current_led.time_since_flip = current_time;

            //if flips is greater than 1 reduce it, should always be possible here
            if (current_led.flips > 0) {
                --current_led.flips;
            }
            if (current_led.flips == 0) {
                current_led.led_active = true;
            }

            //if we somehow got greater than 100 then set it to zero, something went very wrong
            if (current_led.flips > 100) {
                current_led.flips = 0;
            }

            //change led states and update state in reference
            led_state = !led_state;
            current_led.led_state = led_state;
        }

        if (gpio_get(current_led.led_pin) != led_state) {
            gpio_put(current_led.led_pin, led_state);
        }
    });
}

#ifdef DEEP_DEBUG
extern "C" {
void set_fault(void) {
    extern void __attribute__((used, naked)) HardFault_Handler(void);
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, HardFault_Handler);
}
}


#endif


#ifdef NDEBUG
void debug_print([[maybe_unused]] const char *request,
                 [[maybe_unused]] bool new_line) {
}
#else

void debug_print(const char *input, bool new_line) {
    console_print(input, new_line);
}

#endif

void console_print(const char *input, bool new_line) {
    // if the console has been started, print there too
    // But only if not in debug mode, odd things happen in debug releases
#ifdef NDEBUG
    if (core1) {
        cdc.cdc_print_to_usb(input);
    }
#endif
    uart_puts(uart0, input);
    if (new_line) {
#ifdef NDEBUG
        if (core1) {
            cdc.cdc_print_to_usb("\r\n");
        }
#endif
        uart_puts(uart0, "\r\n>");
    }
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "EndlessLoop"

[[noreturn]] int main() {
#ifdef DEEP_DEBUG
    set_fault();
#endif

#ifndef NDEBUG
    // if debug enable semihosting
    stdio_semihosting_init();
#endif

    // setup pins for debug UART on debug connector
    gpio_init(HW_UART_RX);
    gpio_init(HW_UART_TX);
    gpio_set_function(HW_UART_RX, GPIO_FUNC_UART);
    gpio_set_function(HW_UART_TX, GPIO_FUNC_UART);


    // Set up our UART with the required speed.
    uart_init(uart0, 115200);
    // Clear the screen with
    // Esc     the ASCII Escape character, value 0x1B.
    // [       the ASCII left square brace character, value 0x5B.
    // 2       the ASCII character for numeral 2, value 0x32.
    // J       the ASCII character for the letter J, value 0x4A.
    console_print(clear.data());
    console_print("Initializing");

    // link LED
    gpio_init(RTL_LINK_PIN);
    gpio_set_dir(RTL_LINK_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)
    gpio_pull_down(RTL_LINK_PIN);

    // SFP Pwr Control pin setup.
    gpio_init(SFP_EN_PIN);
    gpio_set_drive_strength(SFP_EN_PIN, GPIO_DRIVE_STRENGTH_8MA);
    gpio_disable_pulls(SFP_EN_PIN);
    gpio_set_dir(SFP_EN_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)
    gpio_put(SFP_EN_PIN, false);

    // Initiate I2c for screen, USB power delivery, and eeprom
    gpio_init(PD_I2C_SDA);
    gpio_set_function(PD_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SDA);

    gpio_init(PD_I2C_SCL);
    gpio_set_function(PD_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PD_I2C_SCL);

    // set accessory i2c to 1mhz
    i2c_init(PD_I2C_INST, 200000);

#if ENABLE_PD == true
    // initialize power delivery, accept any power up to 20v
    PD_UFP.init(PD_POWER_OPTION_MAX_20V);
    PD_UFP.set_output(1);

    console_print("PD Started");
#endif

    // Create eeprom instance
    auto eeprom_inst = eeprom_c();
    eeprom_ptr = &eeprom_inst;

    // setup i2c for sfp
    gpio_init(SFP_I2C_SDA);
    gpio_set_function(SFP_I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SDA);

    gpio_init(SFP_I2C_SCL);
    gpio_set_function(SFP_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(SFP_I2C_SCL);

    i2c_init(I2C_INST, 100000);

    console_print("SFP I2C Started");

    // Initialize MDIO Pins for communication with rtl8221b
    gpio_init(MDIO_PIN);
    gpio_init(MDC_PIN);

    gpio_set_dir(MDIO_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)
    gpio_set_dir(MDC_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)

    //initalize rtl reset pin as well, default to on
    gpio_init(PHY_RST_PIN);
    gpio_set_dir(PHY_RST_PIN, GPIO_OUT); // NOLINT(*-implicit-bool-conversion)
    gpio_put(PHY_RST_PIN, true);
    console_print("MDIO Started");

    // Load registers and ID if set.
    eeprom_c::read_registers(&speed_reg_data);
    cdc.load_id();
    cdc.set_speed_reg_ptr(&speed_reg_data);


    // setup default state for sfp pins


    uart.init();
    console_print("Uart Initialized");


    // Reset second core to prevent lockup in debug. And wait a bit
    multicore_reset_core1();
    busy_wait_ms(5);
    multicore_launch_core1(core1_entry);
    busy_wait_ms(15);



    while (true) {
        loop2();
    }
}

_Noreturn void core1_entry() {
#ifdef DEEP_DEBUG
    set_fault();
#endif
    tusb_init();
    debug_print("core2");
    core1 = true;
    debug_print("enter core2 loop");
    cdc.cdc_init();

    while (true) {
        loop();
    }
}
#pragma clang diagnostic pop

#pragma clang diagnostic pop
