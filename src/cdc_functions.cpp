#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-init-variables"
#include "config.h"
#include <algorithm>
#include <cstdint>
#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-narrowing-conversions"
#include "cdc_functions.h"
#include "i2c_functions.h"
#include "pico/bootrom.h"
#include "version.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string> // NOLINT(*-include-cleaner)
#include <vector> // NOLINT(*-include-cleaner)
#include "hardware/structs/vreg_and_chip_reset.h"
#include "inc/lib/PD_UFP.h"


board_type operator|(board_type lhs, board_type rhs) { // NOLINT(*-overloaded-operator)
    return static_cast<board_type>(
            static_cast<std::underlying_type_t<board_type>>(lhs) |
            static_cast<std::underlying_type_t<board_type>>(rhs)
    );
}

board_type operator&(board_type lhs, board_type rhs) {// NOLINT(*-overloaded-operator)
    return static_cast<board_type>(
            static_cast<std::underlying_type_t<board_type>>(lhs) &
            static_cast<std::underlying_type_t<board_type>>(rhs)
    );
}

[[maybe_unused]] uint8_t cdc_handler::uart_buf_get() {
  if (this->CONSOLE_DATA.uart_head_pos > this->CONSOLE_DATA.uart_tail_pos) {
    if (this->CONSOLE_DATA.uart_head_pos == 0) {
      this->CONSOLE_DATA.uart_head_pos = CDC_BUFFER_SIZE;
    } else {
      this->CONSOLE_DATA.uart_head_pos--;
    }
    if (this->CONSOLE_DATA.uart_head_pos == 0) {
      this->CONSOLE_DATA.uart_head_pos = CDC_BUFFER_SIZE;
    } else {
      this->CONSOLE_DATA.uart_head_pos--;
    }
  }
  return static_cast<uint8_t>(
      this->CONSOLE_DATA.uart_buffer[(this->CONSOLE_DATA.uart_head_pos + 1) %
                                     CDC_BUFFER_SIZE] == 0);
}

void cdc_handler::uart_buf_put(uint8_t val) {
  if (this->CONSOLE_DATA.uart_head_pos == CDC_BUFFER_SIZE) {
    this->CONSOLE_DATA.uart_head_pos = 0;
  } else {
    this->CONSOLE_DATA.uart_head_pos++;
  }
  this->CONSOLE_DATA
      .uart_buffer[(this->CONSOLE_DATA.uart_head_pos - 1) % CDC_BUFFER_SIZE] =
      val;
}

/// Returns true if the buffer is empty
bool cdc_handler::uart_buf_empty() {
  return this->CONSOLE_DATA.uart_head_pos == this->CONSOLE_DATA.uart_tail_pos;
}

void cdc_handler::usb_console_read_bytes() {
  uint32_t len = tud_cdc_n_available(1);
  if (len > 0) {
    len = MIN(len, CDC_BUFFER_SIZE - this->CONSOLE_DATA.cmd_pos);
    if (len > 0) {
      // console is always on 1
      tud_cdc_n_read(
          1, reinterpret_cast<void(*)>(this->CONSOLE_DATA.usb_buffer.data()),
          len); // NOLINT(*-pro-type-reinterpret-cast)
    }
  }
  if (mutex_try_enter(&this->CONSOLE_DATA.uart_mtx, nullptr)) {
    for (auto &ptr : this->CONSOLE_DATA.usb_buffer) {
      if(ptr ==0){
        break;
      }
      if (ptr == 3 || ptr == 4) { // if we get a control c then clear the buffer by setting position to zero
        for (int i = 0; i < this->CONSOLE_DATA.cmd_pos; i++) { //remove character from screen as well
          uart_buf_put(8);
          uart_buf_put(32);
          uart_buf_put(8);
        }
        this->CONSOLE_DATA.cmd_list_pos = 0;
        this->CONSOLE_DATA.cmd_pos = 0;
      }
      // if we get backspace or backspace that looks like delete
      if (ptr == 127 || ptr== 31) {
        ptr = 8; // sometimes backspace looks like delete.
      }

      if ((ptr == 8) || (ptr == 13) // \r
                 || (ptr >= 32 &&
                     ptr < 127)) // <space> and all characters not delete
      {
        // copy character to command buffer and send it back out to the console
        this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] =
            ptr; // load the command into cmd buffer

        // if last section was "--" then it's a key value, set start position
        if (this->CONSOLE_DATA.cmd_pos > 2 &&
            this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos - 1] ==
                45 &&
            this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos - 2] ==
                45) {
          this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
              .key_start_pos = this->CONSOLE_DATA.cmd_pos;
        }
        // If it is not backspace
        if (ptr != 8) {
          uart_buf_put(ptr); // add to uart buffer

          // if it is a space then we are separating commands or key from value
          if ((isspace(ptr) != 0) || ptr == '\r') {
            this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] = 0;
            if (this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                    .key_start_pos > 0) {
              this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                  .key_end_pos = this->CONSOLE_DATA.cmd_pos;
            } else {
              this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                  .value_end_pos = 0;
              if (this->CONSOLE_DATA.cmd_pos > 0) {
                this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                    .value_end_pos = this->CONSOLE_DATA.cmd_pos;
              }
            }
            // if it's a new line then when set the end and don't care about any
            // other characters for now.
            if (ptr != '\r') {
              if (this->CONSOLE_DATA.cmd_list_pos < 128) {
                this->CONSOLE_DATA.cmd_list_pos++;
              }
            } else {
              this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                  .is_end = true;
              break;
            }
          } else {
            // if it's not a space, and we have not stored a value yet. Store a
            // value
            if (this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                        .key_start_pos == 0 &&
                this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] !=
                    45 &&
                !this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                     .started) {
              this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                  .value_start_pos = this->CONSOLE_DATA.cmd_pos;
              this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos]
                  .started = true;
            }
          }
          this->CONSOLE_DATA.cmd_pos++;
        } else {
          // remove backspace from command buffer
          this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] = 0;
          // if we are not at zero then go back one position
          if (this->CONSOLE_DATA.cmd_pos > 0) {
            this->CONSOLE_DATA.cmd_pos--;
          }
          // check if it's not zero, if it is remove it
          if (this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] != 0) {
            this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_pos] = 0;
            // add a space and another backspace, backspace moves
            // the cursor back one, space removes the character
            // then we move it back one again
            uart_buf_put(8);
            uart_buf_put(32);
            uart_buf_put(8);
          }
        }
      }
    }
    mutex_exit(&this->CONSOLE_DATA.uart_mtx);
  }
  this->CONSOLE_DATA.usb_buffer.fill(0);
}

void cdc_handler::usb_console_write_bytes() {

  if (!uart_buf_empty() &&
      mutex_try_enter(&this->CONSOLE_DATA.uart_mtx, nullptr)) {
    uint32_t count;
    // set the end to our head
    uint16_t end = this->CONSOLE_DATA.uart_head_pos;

    // if the head is less than the tail we have loopedset end to end of buffer
    if (end < this->CONSOLE_DATA.uart_tail_pos) {
      end = CDC_BUFFER_SIZE;
    }

    // transfer from tail to end
    count = tud_cdc_n_write(
        1, &this->CONSOLE_DATA.uart_buffer[this->CONSOLE_DATA.uart_tail_pos],
        end - this->CONSOLE_DATA.uart_tail_pos);

    // set new tail position
    memset(&this->CONSOLE_DATA.uart_buffer[this->CONSOLE_DATA.uart_tail_pos], 0,
           count);
    this->CONSOLE_DATA.uart_tail_pos =
        (this->CONSOLE_DATA.uart_tail_pos + count) % CDC_BUFFER_SIZE;

    // if we didn't clean out the circular buffer than finish it.
    if (this->CONSOLE_DATA.uart_tail_pos == 0 &&
        this->CONSOLE_DATA.uart_head_pos != 0) {
      count = tud_cdc_n_write(
          1, &this->CONSOLE_DATA.uart_buffer[this->CONSOLE_DATA.uart_tail_pos],
          this->CONSOLE_DATA.uart_head_pos - this->CONSOLE_DATA.uart_tail_pos);
      // if we didn't transfer it all then set the tail postition
      memset(&this->CONSOLE_DATA.uart_buffer[this->CONSOLE_DATA.uart_tail_pos],
             0, count);
      this->CONSOLE_DATA.uart_tail_pos =
          (this->CONSOLE_DATA.uart_tail_pos + count) % CDC_BUFFER_SIZE;
    }

    mutex_exit(&this->CONSOLE_DATA.uart_mtx);

    if (count > 0) {
      tud_cdc_n_write_flush(1);
    }
  }
}
#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-simplify-subscript-expr"
void cdc_handler::process_arguments() {
  //  bool read_as_hex = false;
  array<uint8_t, 50> arg_buffer = {};
  uint8_t base = 10;
  uint8_t arg_pos = 1;
  if (this->CONSOLE_DATA.cmd_list[0].is_end) {
        return;
  }
  while (arg_pos < 128) {
    base = 10;
    arg_buffer.fill(0);
    memcpy(
        arg_buffer.data(),
        &this->CONSOLE_DATA
             .cmd_buffer[this->CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
        MIN(this->CONSOLE_DATA.cmd_list[arg_pos].value_end_pos -
                this->CONSOLE_DATA.cmd_list[arg_pos].value_start_pos,
            50));
    // skip any options
    //    if (this->CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0) {
    //      if (strcmp("--hexlength",
    //                  reinterpret_cast<const char *>(arg_buffer.data()))==0) {
    //        read_as_hex = true;
    //        continue;
    //      }
    //      arg_pos++;
    //      continue;
    //    }

    // has something not a number in here, assume hex
    for (auto ptr : arg_buffer) {
      if ((ptr > 57 || ptr < 48) && ptr != 0) {
        base = 16;
        break;
      }
    }

    // if there is an x assume hex value and skip first 2 characters
    if (arg_buffer[1] == 'x') {
      this->data[this->data_pos] = static_cast<uint16_t>(strtol(
          reinterpret_cast<const char *>(&arg_buffer.data()[2]), nullptr, 16));
    } else {
      this->data[this->data_pos] = static_cast<uint16_t>(
          strtol(reinterpret_cast<const char *>(&arg_buffer.data()[0]), nullptr,
                 base));
    }

    data_pos++;
    // if this command was "the end" then no more parsing required
    if (this->CONSOLE_DATA.cmd_list[arg_pos].is_end) {
      break;
    }
    arg_pos++;
  }
}
#pragma clang diagnostic pop

void cdc_handler::usb_cdc_console_process() {
  // if you set your baud to the magic baud reboot into bootloader mode, one of
  // many methods to provide access to update
  tud_cdc_n_get_line_coding(1, &this->CONSOLE_DATA.usb_lc);
  if (this->CONSOLE_DATA.usb_lc.bit_rate ==
      PICO_STDIO_USB_RESET_MAGIC_BAUD_RATE) {
    reset_usb_boot(0, PICO_STDIO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK);
  }
  // read the waiting bytes from usb
  usb_console_read_bytes();
  // if we got a command, proccess it
  if (this->CONSOLE_DATA.cmd_list[this->CONSOLE_DATA.cmd_list_pos].is_end) {
    this->data.fill(0);
    this->data_pos = 0;
    process_arguments();
    run_command();
    cdc_carriage();
  }
  // write any result
  usb_console_write_bytes();
}

size_t strnlen(const char *str, size_t max_len) {
  const char *end = static_cast<const char *>(memchr(str, '\0', max_len));
  if (end == nullptr) {
    return max_len;
  }
  return end - str;
}

void cdc_handler::reset_cmd_list() {
  // Clear the command list
  for (uint8_t cmd_reset_i = 0;
       cmd_reset_i < this->CONSOLE_DATA.cmd_list_pos + 1; cmd_reset_i++) {
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].is_end = false;
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].key_end_pos = 0;
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].key_start_pos = 0;
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].value_start_pos = 0;
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].value_end_pos = 0;
    this->CONSOLE_DATA.cmd_list[cmd_reset_i].started = false;
  }
  // Reset command list position
  this->CONSOLE_DATA.cmd_list_pos = 0;

  // reset command position
  this->CONSOLE_DATA.cmd_pos = 0;

  // clear command buffer
  this->CONSOLE_DATA.cmd_buffer.fill(0);
}

void cdc_handler::run_command() {
  cdc_print_to_usb("\n");
  for (int i = 0; i < cmds.size(); ++i) {
    if (!strcmp(
            cmds.at(i).get_cmd().c_str(),
            reinterpret_cast<const char *>(
                &this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_list[0]
                                                   .value_start_pos]))) {
      if (board_type::none == (this->current_board_type | cmds.at(i).get_function_visibility())) {
        continue;
      }
      if(data_pos < cmds.at(i).get_min_args()){
          cdc_print_to_usb(cmds.at(i).get_cmd().c_str());
          cdc_print_to_usb(" requires ");
          char str[10]; // NOLINT(*-avoid-c-arrays)
          // sprintf() to print num to str buffer
          sprintf(str, "%d", cmds.at(i).get_min_args());
          cdc_print_to_usb_len(reinterpret_cast<char*>(str),10);
          cdc_print_to_usb(" arguments\r\n ");
          reset_cmd_list();
          return;
      }
      cdc_function cdc_command = cmds.at(i).get_func();
      (*this.*cdc_command)();
      reset_cmd_list();
      return;
    }
  }
  cdc_print_to_usb("Command not found");
  reset_cmd_list();
}
void cdc_handler::cmd_help() {
  if (!this->CONSOLE_DATA.cmd_list[0].is_end) {
    // copy command to buffer
    for (int i = 0; i < cmds.size(); ++i) {
      if (!strcmp(
              cmds.at(i).get_cmd().c_str(),
              reinterpret_cast<const char *>(
                  &this->CONSOLE_DATA.cmd_buffer[this->CONSOLE_DATA.cmd_list[1]
                                                     .value_start_pos]))) {
        if ((this->current_board_type | cmds.at(i).get_function_visibility()) == board_type::none) {
          continue;
        }
        cdc_print_to_usb("\r\n");
        cdc_print_to_usb(cmds.at(i).get_help().c_str());
        return;
      }
    }
  }
  for (int i = 0; i < cmds.size(); ++i) {
    if ((this->current_board_type | cmds.at(i).get_function_visibility()) == board_type::none) {
      continue;
    }
    cdc_print_to_usb(cmds.at(i).get_cmd().c_str());
    cdc_print_to_usb("\r\n ");
    cdc_print_to_usb(cmds.at(i).get_help().c_str());
    cdc_print_to_usb("\r\n");
    if (i < cmds.size() - 1) {
      cdc_print_to_usb("\r\n");
    }
  }
}

void cdc_handler::
    cmd_update_fw() { // NOLINT(*-convert-member-functions-to-static)
  // reboot to bootsel
  reset_usb_boot(0, 0);
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-pro-type-reinterpret-cast"
void cdc_handler::mdio_helper(bool write) {
  char output_string[128]; // NOLINT(*-avoid-c-arrays)
  memset(static_cast<char *>(output_string), 0, 128);
  if (write) {
    rtl8221b_write_reg(0, data[0], data[1], data[2]);
    append_string_len(static_cast<char *>(output_string), "Success\r\n", 128);
  } else {
    uint16_t reg =
        rtl8221b_read_reg(0, data[0], data[1]); // NOLINT(*-init-variables)
    hex_to_str_16(reg, static_cast<char *>(output_string));
    append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  }
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
}
#pragma clang diagnostic pop

void cdc_handler::cmd_mdio_read() { this->mdio_helper(false); }
void cdc_handler::cmd_mdio_write() {
  // reboot to bootsel
  this->mdio_helper(true);
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "altera-id-dependent-backward-branch"
void cdc_handler::i2c_helper(bool write) {
  i2c_request request;
  hid_i2c_packet i2CPacket;
  i2CPacket.request = 7;
  i2CPacket.address = data[0];
  uint8_t chip_address = data[0];   // NOLINT(*-init-variables)
  uint8_t eeprom_address = data[1]; // NOLINT(*-init-variables)
  uint32_t total_length;
  char output_string[128]; // NOLINT(*-avoid-c-arrays)
  memset(static_cast<char *>(output_string), 0, 128);
  if (write) {
    i2CPacket.address = chip_address;
    i2CPacket.eeprom_addr = eeprom_address;
    total_length = data_pos - 1;
    i2CPacket.length = total_length;
    i2CPacket.status = 0; // write command
    memcpy(i2CPacket.buffer, &data[2], data_pos - 2);
    request.hid_packet = &i2CPacket;
    i2c_command(request, 2); // I2C write address so we read the correct section
    append_string_len(static_cast<char *>(output_string), "\r\n", 128);
    if (request.hid_packet->status == 1) {
      append_string_len(static_cast<char *>(output_string), "Success", 7);
    } else {
      append_string_len(static_cast<char *>(output_string), "Error: Write failed", 5);
    }
  } else {
    total_length = data[2];
    i2CPacket.status = 0; // write the address
    i2CPacket.address = chip_address;
    i2CPacket.eeprom_addr = eeprom_address;
    i2CPacket.length = 1;
    request.hid_packet = &i2CPacket;
    i2c_command(request, 2); // I2C write address so we read the correct section
    if(request.hid_packet->status == 2){
      append_string_len(static_cast<char *>(output_string), "Error: Read failed",20);
      cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
      return;
    }
    uint16_t buffer_size = HID_SIZE;
    uint16_t requested_length = total_length;
    buffer_size = std::min<int>(requested_length, buffer_size);
    append_string_len(static_cast<char *>(output_string), "\r\n", 2);
    while (requested_length >= buffer_size &&
           requested_length > 0) { // NOLINT(*-id-dependent-backward-branch)
      i2CPacket = (const hid_i2c_packet){0};
      request.hid_packet = &i2CPacket;
      i2CPacket.request = 7;
      i2CPacket.address = chip_address;
      i2CPacket.eeprom_addr = eeprom_address;
      i2CPacket.status = 1;
      i2CPacket.length = buffer_size;
      i2c_command(request, 2);
      if(request.hid_packet->status == 2){
        append_string_len(static_cast<char *>(output_string), "Error: Read failed",18);
        cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
        return;
      }
      char hex[4]; // NOLINT(*-avoid-c-arrays)
      for (int i = 0; i < buffer_size;
           i++) { // NOLINT(*-id-dependent-backward-branch)
        hex_to_str(request.hid_packet
                       ->buffer[i], // NOLINT(*-pro-bounds-constant-array-index)
                   static_cast<char *>(hex));
        append_string_len(static_cast<char *>(output_string), " ", 1);
        append_string_len(static_cast<char *>(output_string),
                          static_cast<char *>(hex), 4);
        if ((i + 1) % 16 == 0) {
          append_string_len(static_cast<char *>(output_string), "\r\n", 128);
          cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
          memset(static_cast<char *>(output_string), 0, 128);
        }
      }
      requested_length -= buffer_size;
      buffer_size = std::min<int>(requested_length, buffer_size);
    }
  }
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
  // cdc_print_to_usb("test\request\n>");
}
#pragma clang diagnostic pop

void cdc_handler::cmd_i2c_get() { this->i2c_helper(false); }

void cdc_handler::cmd_i2c_set() { this->i2c_helper(true);  }

void cdc_handler::cmd_set_uart_pin(bool is_rx) {
  uart.set_uart_pin(is_rx, data[0]);
  cdc_print_to_usb("success\r\n");
}

void cdc_handler::cmd_set_tx_pin() { this->cmd_set_uart_pin(false); }

void cdc_handler::cmd_set_rx_pin() { this->cmd_set_uart_pin(true); }

[[maybe_unused]] void cdc_handler::cmd_gdisable_pull() {
  gpio_disable_pulls(data[0]);
  cdc_print_to_usb("success\r\n");
}

[[maybe_unused]] void cdc_handler::cmd_gpull_dir() {
  gpio_disable_pulls(data[0]);
  if (data[1] == 1) { // NOLINT(*-branch-clone)
    gpio_pull_up(data[0]);
  } else {
    gpio_pull_down(data[0]);
  }
  cdc_print_to_usb("success\r\n");
}

[[maybe_unused]] void cdc_handler::cmd_gstate() {
  cdc_print_to_usb("GPIO_FUNC:");
  char str[10]; // NOLINT(*-avoid-c-arrays)
  // sprintf() to print num to str buffer
  sprintf(str, "%d", gpio_get_function(data[0]));
  cdc_print_to_usb_len(static_cast<char *>(str), 10);
  cdc_print_to_usb("\r\n");
  cdc_print_to_usb("GPIO_OUT:");
  // sprintf() to print num to str buffer
  sprintf(str, "%d", gpio_get_out_level(data[0]));
  cdc_print_to_usb_len(static_cast<char *>(str), 10);
  cdc_print_to_usb("\r\n");
  cdc_print_to_usb("GPIO_DIR:");
  // sprintf() to print num to str buffer
  sprintf(str, "%d", gpio_get_dir(data[0]));
  cdc_print_to_usb_len(static_cast<char *>(str), 10);
  cdc_print_to_usb("\r\n");
  cdc_print_to_usb("GPIO_DRIVE:");
  // sprintf() to print num to str buffer
  sprintf(str, "%d", gpio_get_drive_strength(data[0]));
  cdc_print_to_usb_len(static_cast<char *>(str), 10);
}
void cdc_handler::cmd_set_serdes_mode() {
  uint8_t speed = data[0];
  cdc_print_to_usb(" Setting serdes mode to ");

  switch (speed) {
  case 1:
    this->speed_reg_ptr->serdes_active = 1;
    this->speed_reg_ptr->serdes_mode = 0;
    cdc_print_to_usb("2.5G (Auto) \r\n");
    break;
  case 2:
    this->speed_reg_ptr->serdes_active = 1;
    this->speed_reg_ptr->serdes_mode = 2;
    cdc_print_to_usb("2.5G (manual) \r\n");
    break;
  case 3:
      this->speed_reg_ptr->serdes_active = 1;
      this->speed_reg_ptr->serdes_mode = 3;
      cdc_print_to_usb("10/100/1000 (manual) \r\n");
    break;
  default:
    this->speed_reg_ptr->serdes_active = 0;
    this->speed_reg_ptr->serdes_mode = 0;
    cdc_print_to_usb("cleared \r\n");
    break;
  }
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}
void cdc_handler::cmd_clear_serdes_mode() {
  cdc_print_to_usb(" clearing serdes mode \r\n");
  this->speed_reg_ptr->serdes_active = 0;
  this->speed_reg_ptr->serdes_mode = 0;
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}

void cdc_handler::cmd_set_serdes_speed() {
    uint8_t speed = data[0];
    cdc_print_to_usb(" Setting serdes speed to ");
    switch (speed) {
        case 1:
            this->speed_reg_ptr->eth_active = 1;
            this->speed_reg_ptr->eth_speed = 0;
            cdc_print_to_usb("10M \r\n");
            break;
        case 2:
            this->speed_reg_ptr->eth_active = 1;
            this->speed_reg_ptr->eth_speed = 1;
            cdc_print_to_usb("100M \r\n");
            break;
        case 3:
            this->speed_reg_ptr->eth_active = 1;
            this->speed_reg_ptr->eth_speed = 2;
            cdc_print_to_usb("1G \r\n");
            break;
        case 4:
            this->speed_reg_ptr->eth_active = 1;
            this->speed_reg_ptr->eth_speed = 3;
            cdc_print_to_usb("2.5G \r\n");
            break;
        default:
            this->speed_reg_ptr->eth_active = 0;
            this->speed_reg_ptr->eth_speed = 0;
            cdc_print_to_usb("cleared \r\n");
            break;
    }
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}
void cdc_handler::cmd_clear_serdes_speed() {
    cdc_print_to_usb(" clearing serdes mode \r\n");
  this->speed_reg_ptr->serdes_active = 0;
  this->speed_reg_ptr->serdes_mode = 0;
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}
void cdc_handler::cmd_set_eth_speed() {
  uint8_t speed = data[0];
  cdc_print_to_usb(" Setting eth speed to ");
  switch (speed) {
  case 1:
    this->speed_reg_ptr->eth_active = 1;
    this->speed_reg_ptr->eth_speed = 0;
    cdc_print_to_usb("10M \r\n");
    break;
  case 2:
    this->speed_reg_ptr->eth_active = 1;
    this->speed_reg_ptr->eth_speed = 1;
    cdc_print_to_usb("100M \r\n");
    break;
  case 3:
    this->speed_reg_ptr->eth_active = 1;
    this->speed_reg_ptr->eth_speed = 2;
    cdc_print_to_usb("1G \r\n");
    break;
  case 4:
    this->speed_reg_ptr->eth_active = 1;
    this->speed_reg_ptr->eth_speed = 5;
    cdc_print_to_usb("2.5G \r\n");
    break;
  default:
    this->speed_reg_ptr->eth_active = 0;
    this->speed_reg_ptr->eth_speed = 0;
    cdc_print_to_usb("cleared \r\n");
    break;
  }
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}
void cdc_handler::cmd_clear_eth_speed() {
  cdc_print_to_usb(" clearing eth speed \r\n");
  this->speed_reg_ptr->eth_active = 0;
  this->speed_reg_ptr->eth_speed = 0;
  eeprom_c::save_speed_register(*this->speed_reg_ptr);
  set_rtl_speed(*this->speed_reg_ptr);
}

void cdc_handler::
    cmd_rtl_reset() { // NOLINT(*-convert-member-functions-to-static)
  gpio_put(PHY_RST_PIN, false);
  busy_wait_ms(100);
  gpio_put(PHY_RST_PIN, true);
}

void cdc_handler::cmd_disable_sfp() {
  disable_sfp();
  cdc_print_to_usb("SFP Power Disabled\r\n>");
}

void cdc_handler::cmd_enable_sfp() {
  set_sfp_enable_ms();
  cdc_print_to_usb("SFP Power Enabled\r\n>");
}

void cdc_handler::cmd_cycle_sfp() {
  disable_sfp();
  set_sfp_enable_ms();
  cdc_print_to_usb("SFP Power Cycled\r\n>");
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "hicpp-signed-bitwise"
void cdc_handler::cmd_get_rtl_info() {
  uint const rtl8221b_addr = 0;
  uint16_t val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x697A);
  uint8_t const mode = val & 0b0000000000011111;
  cdc_print_to_usb("SDS option mode(0x697A.5:0):");
  switch (mode) {
  case 0:
    cdc_print_to_usb(" 2500Base-X+SGMII\r\n");
    break;
  case 1:
    cdc_print_to_usb(" HiSGMII+SGMII\r\n");
    break;
  case 2:
    cdc_print_to_usb(" 2500Base-X\r\n");
    break;
  case 3:
    cdc_print_to_usb(" HiSGMII\r\n");
    break;
  default:
    cdc_print_to_usb(" Unknown\r\n");
    break;
  }

  val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x6A04) & 0b0000011100000000;
  cdc_print_to_usb("MDIO select(0x6A04.10:8):");
  switch (val >> 8) {
  case 0b100:
    cdc_print_to_usb(" SGMII\r\n");
    break;
  case 0b101:
    cdc_print_to_usb(" HiSGMII/2500BASE-X\r\n");
    break;
  default:
    cdc_print_to_usb(" Unknown\r\n");
    break;
  }
  val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758C) & 0b0000000000000001;
  cdc_print_to_usb("SERDES Signal Detect(0x758C.0):");
  if (val != 0) {
    cdc_print_to_usb(" Yes\r\n");
  } else {
    cdc_print_to_usb(" No\r\n");
  }
  val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758D);
  cdc_print_to_usb("SERDES Link(0x758D.3):");
  if ((val & 0b0000000000000010) != 0) {
    cdc_print_to_usb(" Up\r\n");
  } else {
    cdc_print_to_usb(" Down\r\n");
  }
  cdc_print_to_usb("SERDES All Channel OK (0x758D.2):");
  if ((val & 0b0000000000000100) != 0) {
    cdc_print_to_usb(" Yes\r\n");
  } else {
    cdc_print_to_usb(" No\r\n");
  }
  cdc_print_to_usb("SERDES Link Change (0x758D.1):");
  if ((val & 0b0000000000001000) != 0) {
    cdc_print_to_usb(" Up\r\n");
  } else {
    cdc_print_to_usb(" Down\r\n");
  }
  val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x7580) & 0b1000000000011111;
  cdc_print_to_usb("SERDES Mode:");
  switch (val & 0b0000000000011111) {
  case 0b00010:
    cdc_print_to_usb(" SGMII\r\n");
    break;
  case 0b10010:
    cdc_print_to_usb(" HiSGMII\r\n");
    break;
  case 0b10110:
    cdc_print_to_usb(" 2500BASE-X\r\n");
    break;
  case 0b11111:
    cdc_print_to_usb(" Off\r\n");
    break;
  default:
    cdc_print_to_usb(" Unknown\r\n");
    break;
  }
  val = rtl8221b_read_reg(rtl8221b_addr, 31, 0xA434) & 0b0000011000110100;
  cdc_print_to_usb("Eth Link:");
  if ((val & 0b0000000000000100) >> 2 == 1) {
    cdc_print_to_usb(" Up\r\n");
  } else {
    cdc_print_to_usb(" Down\r\n");
    cdc_print_to_usb("Eth Mode:");
    cdc_print_to_usb(" Down");
    return;
  }
  cdc_print_to_usb("Eth Mode:");
  switch ((val & 0b0000011000000000) >> 9) {
  case 0b00:
    switch ((val & 0b0000000000110000) >> 4) {
    case 0b00:
      cdc_print_to_usb(" 10M");
      break;
    case 0b01:
      cdc_print_to_usb(" 100M");
      break;
    case 0b10:
      cdc_print_to_usb(" 1G");
      break;
    default:
      cdc_print_to_usb(" Unknown");
      break;
    }
    break;
  case 0b01:
    cdc_print_to_usb(" 2.5G");
    break;
  default:
    cdc_print_to_usb(" Unknown");
    break;
  }
}
#pragma clang diagnostic pop

void cdc_handler::cmd_rtl_led_status() {
  char output_string[128]; // NOLINT(*-avoid-c-arrays)
  memset(static_cast<char *>(output_string), 0, 128);
  uint16_t reg = rtl8221b_read_reg(0, 31, 0xD030);
  hex_to_str_16(reg, static_cast<char *>(output_string));
  append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
  reg = rtl8221b_read_reg(0, 31, 0xD032);
  hex_to_str_16(reg, static_cast<char *>(output_string));
  append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
  reg = rtl8221b_read_reg(0, 31, 0xD034);
  hex_to_str_16(reg, static_cast<char *>(output_string));
  append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
  reg = rtl8221b_read_reg(0, 31, 0xD036);
  hex_to_str_16(reg, static_cast<char *>(output_string));
  append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
  reg = rtl8221b_read_reg(0, 31, 0xD040);
  hex_to_str_16(reg, static_cast<char *>(output_string));
  append_string_len(static_cast<char *>(output_string), "\r\n", 128);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 128);
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-function-cognitive-complexity"
void cdc_handler::debug_print_mdio(){
  static char clear[5] = {0x1b, 0x5b, 0x32, 0x4a, 0}; // NOLINT(*-avoid-c-arrays)
  console_print(static_cast<char *>(clear));
  if ((this->current_board_type & board_type::sfp_buddy) != board_type::none) {
    uint const rtl8221b_addr = 0;
    char stor[15]; // NOLINT(*-avoid-c-arrays)
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x697A);
    debug_print("Link(0x697A.15):", false);
    if ((val & 0x8000) != 0) {
      debug_print(" Yes");
    } else {
      debug_print(" No");
    }
    uint8_t const mode = val & 0b0000000000011111;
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
      hex_to_str_16(mode, static_cast<char *>(stor));
      debug_print(static_cast<char *>(stor));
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
      hex_to_str_16(val >> 8, static_cast<char *>(stor));
      debug_print(static_cast<char *>(stor));
      break;
    }
    val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758C) & 0b0000000000000001;
    debug_print("SERDES Signal Detect(0x758C.0):", false);
    if (val != 0) {
      debug_print(" Yes");
    } else {
      debug_print(" No");
    }
    val = rtl8221b_read_reg(rtl8221b_addr, 30, 0x758D);
    debug_print("SERDES Link(0x758D.3):", false);
    if ((val & 0b0000000000000010) != 0) {
      debug_print(" Up");
    } else {
      debug_print(" Down");
    }
    debug_print("SERDES All Channel OK (0x758D.2):", false);
    if ((val & 0b0000000000000100) != 0) {
      debug_print(" Yes");
    } else {
      debug_print(" No");
    }
    debug_print("SERDES Link Change (0x758D.1):", false);
    if ((val & 0b0000000000001000) != 0) {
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
    default:
      debug_print(" Unknown ", false);
      hex_to_str_16(val & 0b0000000000011111, static_cast<char *>(stor));
      debug_print(static_cast<char *>(stor));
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
        hex_to_str_16((val & 0b0000011000000000) >> 9, static_cast<char *>(stor));
        debug_print(static_cast<char *>(stor));
        break;
      }
      break;
    case 0b01:
      debug_print(" 2.5G");
      break;
    default:
      debug_print(" Unknown ", false);
      hex_to_str_16((val & 0b0000011000000000) >> 9, static_cast<char *>(stor));
      debug_print(static_cast<char *>(stor));
      break;
    }
  }
  debug_print("Pin Status:");
  uart.print_pin_state();
}

#ifndef NDEBUG
void cdc_handler::debug_clear_crc() {
  eeprom_c::save(10,0);
}
#endif
#pragma clang diagnostic pop

void cdc_handler::cmd_eeprom_save() {
  return;
  eeprom_ptr->save(0, data[0]);
  char output_string[10]; // NOLINT(*-avoid-c-arrays)
  append_string_len(static_cast<char *>(output_string), "data:", 10);
  hex_to_str(data[0], output_string);
  append_string_len(static_cast<char *>(output_string), "\r\n", 10);
  cdc_print_to_usb_len(static_cast<char *>(output_string), 10);
  cdc_print_to_usb("success\r\n");
}
void cdc_handler::cmd_eeprom_read() {
  char output_string[10]; // NOLINT(*-avoid-c-arrays)
  uint8_t request_reg = data[0];
  uint8_t const reg = eeprom_c::read(request_reg);
  hex_to_str(reg, output_string);
  append_string_len(output_string, "\r\n", 10);
  cdc_print_to_usb_len(output_string, 10);
  cdc_print_to_usb("success\r\n");
}


void cdc_handler::cmd_led_toggle() {
    if(data[0]>2|| data[0] == 0){
        cdc_print_to_usb(" Only LED 1 or 2 is valid\r\n");
        return;
    }
    toggle_led(data[0]);
}

void cdc_handler::cmd_led_on() {
    if(data[0]>2|| data[0] == 0){
        cdc_print_to_usb(" Only LED 1 or 2 is valid\r\n");
        return;
    }
    set_led_on(data[0]);
}

void cdc_handler::cmd_led_off() {
    if(data[0]>2|| data[0] == 0){
        cdc_print_to_usb(" Only LED 1 or 2 is valid\r\n");
        return;
    }
    set_led_off(data[0]);
}

void cdc_handler::cmd_led_reset() {
    if(data[0]>2 || data[0] == 0){
        cdc_print_to_usb(" Only LED 1 or 2 is valid\r\n");
        return;
    }
    reset_led(data[0]);
}

void cdc_handler::cmd_id() {
    if(this->id.length()> 0) {
        cdc_print_to_usb("Current ID is: ");
        cdc_print_to_usb(this->id.c_str());
    }else{
        cdc_print_to_usb("Current ID is not currently set ");
    }
    cdc_print_to_usb("\r\n");
}

void cdc_handler::cmd_clear_id() {
    this->id=std::string();
    eeprom_c::save(10,0);
    cdc_print_to_usb(" ID cleared \r\n");
}

void cdc_handler::set_speed_reg_ptr(struct ::speed_reg *reg) {
  this->speed_reg_ptr = reg;
}

void cdc_handler::cmd_set_id() {
    array<uint8_t, 50> arg_buffer = {};
    arg_buffer.fill(0);
    memcpy(
            arg_buffer.data(),
            &this->CONSOLE_DATA
                    .cmd_buffer[this->CONSOLE_DATA.cmd_list[1].value_start_pos],
            MIN(this->CONSOLE_DATA.cmd_list[1].value_end_pos -
                this->CONSOLE_DATA.cmd_list[1].value_start_pos,
                50));
    uint8_t prev_len = this->id.length();
    char str[10]; // NOLINT(*-avoid-c-arrays)
    cdc_print_to_usb("Prev Length:");
    sprintf(str, "%d\r\n", prev_len);

    //find the first zero indicating end of string
    int index = -1;
    for (int i = 0; i < 50; i++) {
        if (arg_buffer[i] == 0) {
            index = i;
            break;
        }
    }

    this->id=std::string(std::begin(arg_buffer), &arg_buffer[index]);

    // copy the string to a packet buffer for transfer
    uint8_t packet[52] = {0}; // NOLINT(*-avoid-c-arrays)
    uint8_t len = this->id.length()+1;
    packet[0]=this->id.length();
    memcpy(&packet[1],this->id.c_str(),this->id.length());

    //if the old string was longer then we use the old length
    if(this->id.length()<prev_len){
        len = prev_len;
    }

    //save the id to eeprom
    eeprom_c::save_array(20,reinterpret_cast<uint8_t *>(packet),len);

    //if the size is different some issue happened, show failure
    uint8_t save_size = eeprom_c::read(20);

    //we don't seem to save properly every time so save until we do or we fail too many times
    if(save_size != this->id.length()){
        this->id = std::string();
        cdc_print_to_usb(" ID Failed to save \r\n");
    }else {
        //clear remaining space

        cdc_print_to_usb(" ID Set \r\n");
    }
}

void cdc_handler::cmd_flash_id() {
    if(this->id.length() ==0){
        return;
    }
    array<uint8_t, 50> arg_buffer = {};
    arg_buffer.fill(0);
    memcpy(
            arg_buffer.data(),
            &this->CONSOLE_DATA
                    .cmd_buffer[this->CONSOLE_DATA.cmd_list[1].value_start_pos],
            MIN(this->CONSOLE_DATA.cmd_list[1].value_end_pos -
                this->CONSOLE_DATA.cmd_list[1].value_start_pos,
                50));
    std::string given_id_string = std::string(std::begin(arg_buffer), std::end(arg_buffer));
    if(this->id.compare(given_id_string) == 0 ){
        flash_led(1);
        flash_led(2);
    }
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-convert-member-functions-to-static"
void cdc_handler::cmd_disable_rtl_timeout() {
    disable_rtl_timeout();
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-convert-member-functions-to-static"
void cdc_handler::cmd_enable_rtl_timeout() {
    enable_rtl_timeout();
}

void cdc_handler::cmd_pd_state() {
  extern class PD_UFP_c PD_UFP;
  PD_STATUS_s stat = PD_UFP.get_status();
  cdc_print_to_usb("\r\n");
  cdc_print_to_usb("PD Init: ");
  if (stat.status_initialized) {
    cdc_print_to_usb(" Yes");
  } else {
    cdc_print_to_usb(" No");
  }
  cdc_print_to_usb("\r\n");

  cdc_print_to_usb("PD Attached: ");
  if (stat.status_attached) {
    cdc_print_to_usb(" Yes");
  } else {
    cdc_print_to_usb(" No");
  }
  cdc_print_to_usb("\r\n");
  cdc_print_to_usb("PD Status: ");
  if (stat.status_src_cap_received) {
    cdc_print_to_usb("Capabilities Received");
  }else if (stat.wait_src_cap) {
    cdc_print_to_usb("Waiting Source Capabilities");
  }else if (stat.wait_ps_rdy) {
    cdc_print_to_usb("Waiting Power Ready");
  }else if (stat.send_request) {
    cdc_print_to_usb("Power Request Sent");
  }else if (PD_UFP.is_power_ready()) {
    cdc_print_to_usb("Ready");
    cdc_print_to_usb("\r\n");
    char str[10] = {};
    cdc_print_to_usb("PD Current:");
    snprintf(reinterpret_cast<char *>(str), 10, "%lu", PD_UFP.get_current() *10);
    cdc_print_to_usb_len(str,10);
    cdc_print_to_usb(" ma");
    cdc_print_to_usb("\r\n");
    cdc_print_to_usb("PD Voltage:");
    snprintf(reinterpret_cast<char *>(str), 10, "%f", PD_UFP.get_voltage()*0.050f);
    cdc_print_to_usb_len(str,10);
    cdc_print_to_usb(" V");
  }

}

void cdc_handler::cmd_eeprom_state() {
  cdc_print_to_usb("Serdes Mode: ");
  if (!speed_reg_ptr->serdes_active) {
    cdc_print_to_usb("Default\r\n");
  }else {
    switch (speed_reg_ptr->serdes_mode) {
      case 0:
        cdc_print_to_usb("2.5G (Auto) \r\n");
        break;
      case 2:
        cdc_print_to_usb("2.5G (manual) \r\n");
        break;
      case 3:
        cdc_print_to_usb("10/100/1000 (manual) \r\n");
      default:
        cdc_print_to_usb(" EEPROM CORRUPTED\r\n");
    }
  }

  cdc_print_to_usb("Eth Mode: ");
  if (!speed_reg_ptr->eth_active) {
    cdc_print_to_usb("Default\r\n");
  }else {
    switch (speed_reg_ptr->eth_speed) {
      case 0:
        cdc_print_to_usb("10M \r\n");
        break;
      case 1:
        cdc_print_to_usb("100M \r\n");
        break;
      case 2:
        cdc_print_to_usb("1G \r\n");
        break;
      case 3:
        cdc_print_to_usb("2.5G \r\n");
        break;
      default:
        cdc_print_to_usb(" EEPROM CORRUPTED\r\n");
        break;
    }
  }
  cdc_print_to_usb("ID: ");
  cdc_print_to_usb(this->id.c_str());
  cdc_print_to_usb("\r\n");

}
#pragma clang diagnostic pop

void cdc_handler::cdc_init() {
  mutex_init(&this->CONSOLE_DATA.lc_mtx);
  mutex_init(&this->CONSOLE_DATA.uart_mtx);
  reset_cmd_list();
}

void cdc_handler::cmd_version() {

  const char version[] = MAJOR_VERSION // NOLINT(*-avoid-c-arrays)
      "." MINOR_VERSION "." BUILD_VERSION;
  cdc_print_to_usb_len(
      version, sizeof(version)); // NOLINT(*-pro-bounds-array-to-pointer-decay,
                                 // *-no-array-decay)
}

void cdc_handler::cdc_carriage() {
  // after we process command add a new line and a > to end to signify we can
  // take a command
  cdc_print_to_usb("\r\n>");
}

void cdc_handler::cdc_print_to_usb(const char *input_buf) {
  uint32_t const input_len = strnlen(input_buf, BUFFER_SIZE);
  cdc_print_to_usb_len(input_buf, input_len);
}

void cdc_handler::cdc_print_to_usb_len(const char *input_buf, uint32_t size) {
  // if we will overrun the buffer then reset the pointer location
  mutex_enter_blocking(&this->CONSOLE_DATA.uart_mtx);
  uint16_t i = 0; // NOLINT(*-identifier-length)
  const auto *ptr = input_buf;
  while (i < size) {
    uart_buf_put(*ptr);
    i++;
    ptr++; // NOLINT(*-pro-bounds-pointer-arithmetic)
    if (*ptr == 0) {
      break;
    }
  }
  mutex_exit(&this->CONSOLE_DATA.uart_mtx);
  uart_puts(uart0, input_buf); // NOLINT(*-pro-type-cstyle-cast)
}

void cdc_handler::load_id() {
    // create buffer for id
    array<uint8_t, 50> arg_buffer = {};
    arg_buffer.fill(0);

    //read size from eeprom
    auto id_size = eeprom_c::read(10);

    //if id size greater than 50 assume corruption and don't load
    if(id_size >50){
        id_size =0;
    }
    if( id_size == 0){
        this->id = std::string();
        return;
    }
    //load from eeprom
    for(uint8_t i=0;i<id_size;i++){
        auto id_char = eeprom_c::read(10+i+1);
        arg_buffer[i]= id_char;
    }

    //set ID
    this->id=std::string(std::begin(arg_buffer), std::end(arg_buffer));
}

/*
 * Append String
 * Takes in the buffer you are writing too and the additional string
 * Adds a null to the end of the current buffer
 * */
[[maybe_unused]] void append_string(char *buffer, const char *string) {
  append_string_len(buffer, string, BUFFER_SIZE);
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-pro-bounds-pointer-arithmetic"
void append_string_len(char *buffer, const char *string, uint32_t len) {
  uint32_t const input_len = strnlen(string, MIN(len, BUFFER_SIZE));
  uint32_t const current_pos = strnlen(buffer, MIN(len, BUFFER_SIZE));
  char *ptr = &buffer[current_pos];
  memmove(ptr, string, input_len);
  ptr += input_len;
  ptr++;
  *ptr = 0;
}
#pragma clang diagnostic pop

void hex_to_str(int iVal, char *output_buf) {
  char sHex[3]; // NOLINT(*-avoid-c-arrays)
  sHex[2] = '\0';
  for (int i = 1; i >= 0; --i) {
    char c = iVal & 0x0F; // NOLINT(*-signed-bitwise, *-identifier-length)
    if (c >= 10) {
      c += 'A' - 10;
    } else {
      c += '0';
    }
    sHex[i] = c; // NOLINT(*-pro-bounds-constant-array-index)
    iVal >>= 4;  // NOLINT(*-signed-bitwise)
  }
  memmove(output_buf, static_cast<char *>(sHex), 3);
}

void hex_to_str_16(uint16_t iVal, char *output_buf) {
  char sHex[5]; // NOLINT(*-avoid-c-arrays)
  sHex[4] = '\0';
  for (int i = 3; i >= 0; --i) {
    char c = iVal & 0x0F; // NOLINT(*-identifier-length, *-signed-bitwise)
    if (c >= 10) {
      c += 'A' - 10;
    } else {
      c += '0';
    }
    sHex[i] = c; // NOLINT(*-pro-bounds-constant-array-index)
    iVal >>= 4;  // NOLINT(*-signed-bitwise)
  }
  memmove(output_buf, static_cast<char *>(sHex), 5);
}

[[maybe_unused]] void hex_to_str_32(uint32_t iVal, char *output_buf) {
  char sHex[9]; // NOLINT(*-avoid-c-arrays)
  sHex[8] = '\0';
  for (int i = 8; i >= 0; --i) {
    char c = iVal & 0x0F; // NOLINT(*-identifier-length, *-signed-bitwise)
    if (c >= 10) {
      c += 'A' - 10;
    } else {
      c += '0';
    }
    sHex[i] = c; // NOLINT(*-pro-bounds-constant-array-index)
    iVal >>= 4;  // NOLINT(*-signed-bitwise)
  }
  memmove(output_buf, static_cast<char *>(sHex), 9);
}
#pragma clang diagnostic pop
#pragma clang diagnostic pop