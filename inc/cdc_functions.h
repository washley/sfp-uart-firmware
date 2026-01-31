#pragma clang diagnostic push
//
// Created by john on 8/25/23.
//

#ifndef PICO_SFP_UART_CDC_FUNCTIONS_H
#define PICO_SFP_UART_CDC_FUNCTIONS_H

extern "C" {
#include "config.h"
}

#include "stdlib.h"
#include "stdio.h"
#include <array>
#include <string>
#include <vector>

#include "mdio.h"
#include "uart_handler.h"
using namespace std; // NOLINT(*-build-using-namespace)

using cmd_linked_list = struct cmd_linked_list {
    uint16_t key_start_pos;
    uint16_t key_end_pos;
    uint16_t value_start_pos;
    uint16_t value_end_pos;
    bool started;
    bool is_string;
    bool is_end;
} __attribute__((aligned(16))) __attribute__((packed));

using console_data_t = struct console_data_t {
    cdc_line_coding_t usb_lc{};
    cdc_line_coding_t uart_lc{};
    mutex_t lc_mtx{};
    array<uint8_t, CDC_BUFFER_SIZE> uart_buffer;
    uint32_t uart_head_pos{};
    uint32_t uart_tail_pos{};
    mutex_t uart_mtx{};
    array<uint8_t, STD_BUF> usb_buffer;
    array<uint8_t, CDC_BUFFER_SIZE> cmd_buffer;
    uint32_t cmd_pos{};
    array<cmd_linked_list, STD_BUF> cmd_list;
    uint8_t cmd_list_pos{};
};

enum class board_type : std::uint8_t {
    none = 0b00000000,
    all = 0b00000001,
    sfp_buddy = 0b00000010,
    sfp2 = 0b00000100,
    reserved = 0b11111000
};


class cdc_handler;

using cdc_function = void (cdc_handler::*)();

using cdc_function_package = struct cdc_function_package {
    cdc_function_package(std::string c, std::string h, // NOLINT(*-easily-swappable-parameters,
                         // *-identifier-length)
                         cdc_function f, board_type s, uint8_t min_arguments) // NOLINT(*-identifier-length)
        : cmd(c), help(h), func(f), function_visibility(s), min_args(min_arguments) {
    }

    [[nodiscard]] std::string get_cmd() const { return this->cmd; };
    [[nodiscard]] std::string get_help() const { return this->help; };
    [[nodiscard]] cdc_function get_func() const { return this->func; };

    [[nodiscard]] board_type get_function_visibility() const { return this->function_visibility; };

    [[nodiscard]] uint8_t get_min_args() const { return this->min_args; };

private:
    std::string cmd{};
    std::string help{};
    cdc_function func{};
    board_type function_visibility = board_type(1);
    uint8_t min_args = 0;
} __attribute__((aligned(BYTE_ALIGN)));

class cdc_handler {
private:
    std::string id = {0};
    console_data_t CONSOLE_DATA{};
    array<uint16_t, 4> data;
    uint8_t data_pos = 0;
    const std::vector<cdc_function_package> cmds = {
        // NOLINT(*-avoid-const-or-ref-data-members)
        cdc_function_package(
            "i2cget",
            "[CHIP-ADDRESS] [DATA-ADDRESS] [LEN] gets 1 or more bytes from a i2c "
            "address",
            &cdc_handler::cmd_i2c_get, board_type::all, 3),
        cdc_function_package("i2cset",
                             "[CHIP-ADDRESS] [DATA-ADDRESS] [DATA] ... sets 1 or "
                             "more bytes to a i2c ",
                             &cdc_handler::cmd_i2c_set, board_type::all, 3),
        cdc_function_package(
            "mdio_write", "[MMD] [REGISTER] [VALUE] sets the register to value",
            &cdc_handler::cmd_mdio_write, board_type::all, 3),
        cdc_function_package("mdio_read", "[MMD] [REGISTER] reads the register ",
                             &cdc_handler::cmd_mdio_read, board_type::all, 2),
        cdc_function_package("set_rx_pin",
                             "[PIN] Sets the rx pin for uart\r\n    Valid values "
                             "are 0-9 with 2-9 being pins on the SFP socket",
                             &cdc_handler::cmd_set_rx_pin, board_type::all, 1),
        cdc_function_package("set_tx_pin",
                             "[PIN] Sets the tx pin for uart\r\n    Valid values "
                             "are 0-9 with 2-9 being pins on the SFP socket",
                             &cdc_handler::cmd_set_tx_pin, board_type::all, 1),
        cdc_function_package("rtl_reset", "Resets media converter IC",
                             &cdc_handler::cmd_rtl_reset, board_type::sfp_buddy, 0),
        cdc_function_package(
            "rtl_set_serdes_mode",
            "Set the mode of the media converter.\r\n    1 for auto \r\n    2 "
            "for manual 2.5g\r\n 3 for 10/100/1000 manual \r\n   any other entry resets",
            &cdc_handler::cmd_set_serdes_mode, board_type::sfp_buddy, 1),
        cdc_function_package(
            "rtl_clear_serdes_mode",
            "Reset the mode of the media converter to default values(auto)",
            &cdc_handler::cmd_clear_serdes_mode, board_type::sfp_buddy, 0),
        cdc_function_package("rtl_set_eth_speed",
                             "Set the speed of the ethernet port.\r\n    1 for "
                             "10M \r\n    2 for \r\n    100M\r\n    3 for "
                             "1G\r\n    4 for 2.5g\r\n    any other entry resets",
                             &cdc_handler::cmd_set_eth_speed, board_type::sfp_buddy, 1),
        cdc_function_package(
            "rtl_clear_eth_speed",
            "Reset speed of ethernet to default values(auto negotiate)",
            &cdc_handler::cmd_clear_eth_speed, board_type::sfp_buddy, 0),
        cdc_function_package(
            "rtl_get_info",
            "Get the current speed and link status of the media converter",
            &cdc_handler::cmd_get_rtl_info, board_type::sfp_buddy, 0),
        cdc_function_package("rtl_get_leds", "Get the current led status",
                             &cdc_handler::cmd_rtl_led_status, board_type::sfp_buddy, 0),
        cdc_function_package("enable_sfp", "Enables power to the SFP Module",
                             &cdc_handler::cmd_enable_sfp, board_type::all, 0),
        cdc_function_package("disable_sfp", "Disables power to the SFP Module",
                             &cdc_handler::cmd_disable_sfp, board_type::all, 0),
        cdc_function_package("cycle_sfp", "Power cycles the SFP Module",
                             &cdc_handler::cmd_cycle_sfp, board_type::all, 0),
        cdc_function_package("update_fw", "reboots device into msc flash mode",
                             &cdc_handler::cmd_update_fw, board_type::all, 0),
        cdc_function_package("pin_info", "outputs current state of SFP pins",
                             &cdc_handler::debug_print_mdio, board_type::all, 0),
        cdc_function_package("toggle_led",
                             "[1|2] toggle control of LED either for CDC console or active link, is reset on poweroff",
                             &cdc_handler::cmd_led_toggle, board_type::all, 1),
        cdc_function_package("led_off",
                             "[1|2] turn off LED either for CDC console or active link, is reset on poweroff",
                             &cdc_handler::cmd_led_off, board_type::all, 1),
        cdc_function_package("led_on",
                             "[1|2] turn on LED either for CDC console or active link, is reset on poweroff",
                             &cdc_handler::cmd_led_on, board_type::all, 1),
        cdc_function_package("reset_led", "returns functionality of LED to original settings",
                             &cdc_handler::cmd_led_reset, board_type::all, 1),
        cdc_function_package("id", "retrieve ID assigned to this device",
                             &cdc_handler::cmd_id, board_type::all, 0),
        cdc_function_package("set_id", "[id] set ID assigned to this device",
                             &cdc_handler::cmd_set_id, board_type::all, 1),
        cdc_function_package("clear_id", "clears ID assigned to this device",
                             &cdc_handler::cmd_clear_id, board_type::all, 0),
        cdc_function_package("flash_id", "[id] If the id matches then it will flash the CDC light 5 times",
                             &cdc_handler::cmd_flash_id, board_type::all, 1),
        //            cdc_function_package("set_rtl_timeout", "[timeout] set rtl reboot time to [timeout] ms",
        //                                 &cdc_handler::cmd_set_rtl_timeout, board_type::all, 1),
        cdc_function_package("disable_rtl_timeout", "disables rtl reboot time",
                             &cdc_handler::cmd_disable_rtl_timeout, board_type::all, 0),
        cdc_function_package("enable_rtl_timeout", "Sets the rtl reboot time to 15 seconds",
                             &cdc_handler::cmd_enable_rtl_timeout, board_type::all, 0),
        // cdc_function_package(
        //     "save_eeprom", "", &cdc_handler::cmd_eeprom_save, board_type::all, 1),
        cdc_function_package(
            "read_eeprom", "", &cdc_handler::cmd_eeprom_read, board_type::all, 1),
        cdc_function_package(
"pd_state", "Get the current state of PD negotiation", &cdc_handler::cmd_pd_state, board_type::all, 0),
        cdc_function_package(
    "eeprom_state", "Gets the curent EEprom Registers", &cdc_handler::cmd_eeprom_state, board_type::all, 0),
        cdc_function_package("version", "get SFP-BUDDY version",
                             &cdc_handler::cmd_version, board_type::all, 0),
        cdc_function_package("help", "prints help for commands",
                             &cdc_handler::cmd_help, board_type::all, 0),
#ifndef NDEBUG
        cdc_function_package("clear_crc", "DEBUG: removed CRC from eeprom for testing",
                     &cdc_handler::debug_clear_crc, board_type::all, 0),
#endif
    };

    uint8_t uart_buf_get();

    board_type current_board_type = board_type::none;
    speed_reg *speed_reg_ptr;

    void uart_buf_put(uint8_t val);

    bool uart_buf_empty();

    void usb_console_read_bytes();

    void usb_console_write_bytes();

    void usb_console_write_byte(uint8_t value);

    void console_read_bytes();

    void reset_cmd_list();

    void run_command();

    void i2c_helper(bool write);

    void cmd_i2c_get();

    void cmd_i2c_set();

    void mdio_helper(bool write);

    void cmd_set_uart_pin(bool is_rx);

    void cmd_set_tx_pin();

    void cmd_set_rx_pin();

    void cmd_mdio_read();

    void cmd_rtl_reset();

    void cmd_set_serdes_mode();

    void cmd_clear_serdes_mode();

    void cmd_set_serdes_speed();

    void cmd_clear_serdes_speed();

    void cmd_set_eth_speed();

    void cmd_clear_eth_speed();

    void cmd_mdio_write();

    void cmd_update_fw();

    void cmd_help();

    void cmd_gdisable_pull();

    void cmd_gstate();

    void cmd_gpull_dir();

    void cmd_get_rtl_mode();

    void cmd_enable_sfp();

    void cmd_disable_sfp();

    void cmd_cycle_sfp();

    void cmd_get_rtl_info();

    void cmd_rtl_led_status();

    void cmd_led_toggle();

    void cmd_led_on();

    void cmd_led_off();

    void cmd_led_reset();

    void cmd_id();

    void cmd_set_id();

    void cmd_flash_id();

    void cmd_eeprom_save();

    void cmd_eeprom_read();

    void cmd_set_rtl_timeout();

    void cmd_disable_rtl_timeout();

    void cmd_enable_rtl_timeout();

    void cmd_pd_state();

    void cmd_eeprom_state();

    void cdc_carriage();

    void debug_print_mdio();

#ifndef NDEBUG
    void debug_clear_crc();
#endif


public:
    cdc_handler() = default;

    void cmd_version();

    void load_id();

    void set_board_type(board_type boardType) { this->current_board_type = boardType; }
    [[nodiscard]] board_type get_board_type() const { return this->current_board_type; }

    void cdc_init();

    void cdc_print_to_usb(const char *input_buf);

    void cdc_print_to_usb_len(const char *input_buf, uint32_t size);

    void usb_cdc_console_process();

    void process_arguments();

    void cmd_clear_id();
    void set_speed_reg_ptr(struct speed_reg *reg);
};

void hex_to_str(int iVal, char *output_buf);

[[maybe_unused]] void append_string(char *buffer, const char *string);

void append_string_len(char *buffer, const char *string, uint32_t len);

void hex_to_str_16(uint16_t iVal, char *output_buf);

[[maybe_unused]] void hex_to_str_32(uint32_t iVal, char *output_buf);

#endif // PICO_SFP_UART_CDC_FUNCTIONS_H

#pragma clang diagnostic pop
