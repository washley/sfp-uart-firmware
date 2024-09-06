#pragma clang diagnostic push
#pragma ide diagnostic ignored "misc-use-anonymous-namespace"
#pragma ide diagnostic ignored "misc-use-internal-linkage"
//
// Created by john on 8/7/23.
//

#include "cdc_functions.h"
#include "common.h"
#include "i2c_functions.h"

#include <algorithm>

static uint8_t i2c_state = STATUS_IDLE;
const uint32_t i2c_func = I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;

#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
// Invoked when received GET_REPORT control request
// Application must fill buffer report's content and return its length.
// Return zero will cause the stack to STALL request
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type, const uint8_t *buffer,
                               uint16_t reqlen) {
  (void)instance;
  (void)report_id;
  (void)report_type;
  (void)buffer;
  (void)reqlen;
  return 0;
}
#pragma clang diagnostic pop
#if false // NOLINT(*-avoid-unconditional-preprocessor-if)
#ifdef NDEBUG
void debug_i2c_command(hid_i2c_packet const* request) {}
#else
void debug_i2c_command(hid_i2c_packet const* request) {
    char hex[4];
    debug_print("\r\n");

    hex_to_str(request->request,hex);
    debug_print("Request: 0x");
    debug_print(hex);
    debug_print("\r\n");

    hex_to_str(request->address,hex);
    debug_print("Address: 0x");
    debug_print(hex);
    debug_print("\r\n");

    hex_to_str(request->length,hex);
    debug_print("Length: 0x");
    debug_print(hex);
    debug_print("\r\n");

    hex_to_str(request->status,hex);
    debug_print("Status: 0x");
    debug_print(hex);
    debug_print("\r\n");

    hex_to_str(request->eeprom_addr,hex);
    debug_print("EEprom Address: 0x");
    debug_print(hex);
    debug_print("\r\n");

    debug_print("Buffer: \r\n");
    for(int i=0;i<sizeof(request->buffer);i++){
        hex_to_str(request->buffer[i],hex);
        debug_print(" ");
        debug_print(hex);
        if((i+1)%8==0){
            debug_print("\r\n");
        }
    }
}
#endif
#else
void debug_i2c_command([[maybe_unused]] hid_i2c_packet const *request) {}
#endif

#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
#pragma ide diagnostic ignored "NullDereference"
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
                                tusb_control_request_t const *request) {
  if (request->bmRequestType_bit.type == TUSB_REQ_TYPE_VENDOR) {
    if (stage == CONTROL_STAGE_SETUP ||
        (stage == CONTROL_STAGE_DATA && ((request->bRequest & CMD_I2C_IO) != 0))) {
      i2c_request const cRequest{};
      cRequest.raw_request->request = request;
      cRequest.raw_request->rhport = rhport;
      cRequest.raw_request->stage = stage;
      return i2c_command(cRequest, 1);
    }
    return true;
  }
  if (stage != CONTROL_STAGE_SETUP){
    return true;
  }

  return false;
}
#pragma clang diagnostic pop
std::array<uint8_t,1024> i2c_buffer = {0};
#pragma clang diagnostic push
#pragma ide diagnostic ignored "readability-function-cognitive-complexity"
bool i2c_command(i2c_request packet_struct, int return_path) {
  uint8_t request = 0;
  uint16_t address = 0;
  uint16_t status = 0;
  uint16_t length = 0;
  hid_i2c_packet out;
  if (return_path == 0 || return_path == 2) {
    request = packet_struct.hid_packet->request;
    length = packet_struct.hid_packet->length;
    address = packet_struct.hid_packet->address;
    status = packet_struct.hid_packet->status;
    out.request = request;
    out.address = address;
    out.eeprom_addr = packet_struct.hid_packet->eeprom_addr;
    debug_print("\r\n\r\nRequest: \r\n");
    debug_i2c_command(packet_struct.hid_packet);
    debug_print("\r\nResponse: \r\n");
  } else if (return_path == 1) {
    request = packet_struct.raw_request->request->bRequest;
    length = packet_struct.raw_request->request->wLength;
    address = packet_struct.raw_request->request->wIndex;
    status = packet_struct.raw_request->request->wValue;
  } else {
    return false;
  }
  std::fill(i2c_buffer.begin(),i2c_buffer.end(),0);

  switch (request) {
    case CMD_ECHO:
      tud_hid_report(0, static_cast<void *>(&out), sizeof(out));
      if (return_path == 1) {
        return tud_control_xfer(packet_struct.raw_request->rhport,
                                packet_struct.raw_request->request,
                                static_cast<void *>(&status), sizeof(status));
      }
    case CMD_GET_FUNC:
      if (return_path == 1) {
        return tud_control_xfer(packet_struct.raw_request->rhport,
                                packet_struct.raw_request->request,
                                (void *)&i2c_func, sizeof(i2c_func)); // NOLINT(*-readability-casting)
      }
      break;
    case CMD_SET_DELAY:
      if (status == 0) {
        i2c_set_baudrate(I2C_INST, 100000); // Use default: 100kHz
      } else {
        int baudrate = 1000000 / status;
        baudrate = std::min(baudrate, 400000);
        i2c_set_baudrate(I2C_INST, baudrate);
      }
      if (return_path == 0) {
        tud_hid_report(0, static_cast<void *>(&out), sizeof(out));
      }else if (return_path == 1) {
        return tud_control_status(packet_struct.raw_request->rhport,
                                  packet_struct.raw_request->request);
      }
    case CMD_GET_STATUS:
      if (return_path == 0) {
        tud_hid_report(0, static_cast<void *>(&i2c_state), sizeof(i2c_state));
      }
      else if (return_path == 1) {
        return tud_control_xfer(packet_struct.raw_request->rhport,
                                packet_struct.raw_request->request,
                                static_cast<void *>(&i2c_state), sizeof(i2c_state));
      }else if (return_path == 2) {
        packet_struct.hid_packet->status = out.status;
        memcpy(static_cast<uint8_t *>(packet_struct.hid_packet->buffer), static_cast<uint8_t *>(i2c_buffer.data()), 256);
      }
    case CMD_I2C_IO:
    case CMD_I2C_IO + CMD_I2C_BEGIN:
    case CMD_I2C_IO + CMD_I2C_END:
    case CMD_I2C_IO + CMD_I2C_BEGIN + CMD_I2C_END: {
      bool nostop = (request & CMD_I2C_END) == 0;
      // For some reason the tinyi2c library seems backwards? It ends if you don't
      // give it end ?
      if (return_path == 1) {
        nostop = ((request & CMD_I2C_END) != 0);
      }

      if (nostop) {
        debug_print("Ain't No Breaks\r\n");
      } else {
        debug_print("We Should Stop\r\n");
      }
      // sprintf(buffer, "%s i2c %s at 0x%02x, len = %d, stop = %d\r\n", (stage !=
      // CONTROL_STAGE_SETUP) ? "[D]" : "[S]", (request->wValue &
      // I2C_M_RD)?"rd":"wr", request->wIndex, request->wLength, stop);
      // debug_print(buffer);

      if (length > sizeof(out.buffer)) {
        return false; // Prevent buffer overflow in case host sends us an
                      // impossible request
      }
      if (return_path != 1 ||
          packet_struct.raw_request->stage == CONTROL_STAGE_SETUP) {
        if ((status & I2C_M_RD) != 0) {
          // Reading from I2C device
          int res = i2c_read_timeout_us(I2C_INST, address, static_cast<uint8_t *>(i2c_buffer.data()), length,
                                        nostop, 50000);
          if (res == PICO_ERROR_GENERIC) {
            out.status = STATUS_ADDRESS_NAK;
          } else {
            out.status = STATUS_ADDRESS_ACK;
          }
        } else if (length == 0) { // Writing with length of 0, this is used for
                                  // bus scanning, do dummy read
          uint8_t dummy = 0x00;
          int const res = i2c_read_timeout_us(I2C_INST, address, (&dummy), 1,
                                        nostop, 50000);
          if (res == PICO_ERROR_GENERIC) {
            out.status = STATUS_ADDRESS_NAK;
          } else {
            out.status = STATUS_ADDRESS_ACK;
          }
        }
        if (return_path == 1 &&
            packet_struct.raw_request->stage == CONTROL_STAGE_SETUP) {
          tud_control_xfer(packet_struct.raw_request->rhport,
                           packet_struct.raw_request->request, static_cast<void *>(out.buffer),
                           length);
        }
      }
      if (return_path != 1 ||
          packet_struct.raw_request->stage == CONTROL_STAGE_DATA) {
        if ((status & I2C_M_RD) == 0) { // I2C write operation
          if (return_path != 1) {
            memcpy(&i2c_buffer[1], packet_struct.hid_packet->buffer,
                   HID_SIZE - 5);
            i2c_buffer[0] = packet_struct.hid_packet
                                ->eeprom_addr; // add the eeprom address to the
                                               // front of the command
          }
          int res = i2c_write_timeout_us(I2C_INST, address, static_cast<uint8_t *>(i2c_buffer.data()), length,
                                         nostop, 50000);
          if (res == PICO_ERROR_GENERIC) {
            out.status = STATUS_ADDRESS_NAK;
          } else {
            out.status = STATUS_ADDRESS_ACK;
          }
        }
        if (return_path == 0) {
          debug_i2c_command(&out);
          tud_hid_report(0, static_cast<void *>(&out), sizeof(out));
        } else if (return_path == 2) {
          packet_struct.hid_packet->status = out.status;
          memcpy(static_cast<uint8_t *>(packet_struct.hid_packet->buffer), static_cast<uint8_t *>(i2c_buffer.data()), 256);
          debug_i2c_command(&out);
        }
      }
      return true;
    }
    default:
      return false;
      break;
    }
  return false;
}
#pragma clang diagnostic pop

#pragma clang diagnostic push
#pragma ide diagnostic ignored "misc-unused-parameters"
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
#pragma ide diagnostic ignored "cppcoreguidelines-pro-bounds-pointer-arithmetic"
// Invoked when received SET_REPORT control request or
// received data on OUT endpoint ( Report ID = 0, Type = 0 )
[[maybe_unused]] void
tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                      hid_report_type_t report_type, uint8_t const *buffer,
                      uint16_t bufsize) // NOLINT(*-unused-parameters)
{
  char hex[10];
  debug_print("\r\n");
  for (int i = 0; i < HID_SIZE; i++) {
    hex_to_str(buffer[i], static_cast<char *>(hex));
    debug_print(" 0x");
    debug_print(static_cast<char *>(hex));
    if (i % 7 == 1) {
      debug_print("\r\n");
    }
  }
  i2c_request cRequest{};
  cRequest.hid_packet = (hid_i2c_packet *)buffer; // NOLINT(*-readability-casting)
  i2c_command(cRequest, 0);
}
#pragma clang diagnostic pop
#pragma clang diagnostic pop