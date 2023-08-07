//
// Created by john on 8/7/23.
//

#include "i2c_functions.h"
#include "common.h"
#include "cdc_functions.h"

static uint8_t i2c_state = STATUS_IDLE;
const unsigned long i2c_func = I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;

// Invoked when received GET_REPORT control request
// Application must fill buffer report's content and return its length.
// Return zero will cause the stack to STALL request
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t* buffer, uint16_t reqlen)
{
    (void) instance;
    (void) report_id;
    (void) report_type;
    (void) buffer;
    (void) reqlen;
    return 0;
}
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

void i2c_command(hid_i2c_packet const* request) {
    hid_i2c_packet out={
            .request=request->request,
            .address=request->address,
            .eeprom_addr = request->eeprom_addr
    };
    memset(out.buffer,0,HID_SIZE-5 -1);
    debug_print("\r\n\r\nRequest: \r\n");
    debug_i2c_command(request);
    debug_print("\r\nResponse: \r\n");
    switch (request->request) {
        case CMD_ECHO:
            tud_hid_report(0, (void*) &out, sizeof(out));
        case CMD_SET_DELAY:
            if (request->buffer[0] == 0) {
                i2c_set_baudrate(I2C_INST, 100000);  // Use default: 100kHz
            } else {
                int baudrate = 1000000 / request->status;
                if (baudrate > 400000) baudrate = 400000;  // Limit to 400kHz
                i2c_set_baudrate(I2C_INST, baudrate);
            }
            tud_hid_report(0, (void*) &out, sizeof(out));
        case CMD_GET_STATUS:
            tud_hid_report(0, (void*) &i2c_state, sizeof(i2c_state));
        case CMD_I2C_IO:
        case CMD_I2C_IO + CMD_I2C_BEGIN:
        case CMD_I2C_IO + CMD_I2C_END:
        case CMD_I2C_IO + CMD_I2C_BEGIN + CMD_I2C_END:
        {
            bool nostop = !(request->request & CMD_I2C_END);
            if(nostop){
                debug_print("Ain't No Breaks\r\n");
            }else{
                debug_print("We Should Stop\r\n");
            }
            //sprintf(buffer, "%s i2c %s at 0x%02x, len = %d, stop = %d\r\n", (stage != CONTROL_STAGE_SETUP) ? "[D]" : "[S]", (request->wValue & I2C_M_RD)?"rd":"wr", request->wIndex, request->wLength, stop);
            //debug_print(buffer);

            if (request->length > sizeof(out.buffer)) {
                return;  // Prevent buffer overflow in case host sends us an impossible request
            }

            if (request->status & I2C_M_RD) {
                // Reading from I2C device
                int res = i2c_read_timeout_us(I2C_INST, request->address, out.buffer, request->length, nostop,50000);
                if (res == PICO_ERROR_GENERIC) {
                    out.status = STATUS_ADDRESS_NAK;
                } else {
                    out.status = STATUS_ADDRESS_ACK;
                }
            } else if (request->length == 0) {  // Writing with length of 0, this is used for bus scanning, do dummy read
                uint8_t dummy = 0x00;
                int     res   = i2c_read_timeout_us(I2C_INST, request->address, (void*) &dummy, 1, nostop,50000);
                if (res == PICO_ERROR_GENERIC) {
                    out.status = STATUS_ADDRESS_NAK;
                } else {
                    out.status = STATUS_ADDRESS_ACK;
                }
            }else if (!(request->status & I2C_M_RD)) {  // I2C write operation
                uint8_t buffer[HID_SIZE-4];
                memcpy(&buffer[1],request->buffer,HID_SIZE-5);
                buffer[0] = request->eeprom_addr; //add the eeprom address to the front of the command
                int res = i2c_write_timeout_us(I2C_INST, request->address, buffer, request->length, nostop,50000);
                if (res == PICO_ERROR_GENERIC) {
                    out.status = STATUS_ADDRESS_NAK;
                } else {
                    out.status = STATUS_ADDRESS_ACK;
                }
            }
            debug_i2c_command(&out);
            tud_hid_report(0, (void*) &out, sizeof(out));

            return;
        }
        default:
            break;
    }
}


// Invoked when received SET_REPORT control request or
// received data on OUT endpoint ( Report ID = 0, Type = 0 )
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t const* buffer, uint16_t bufsize)
{
    char hex[10];
    debug_print("\r\n");
    for(int i=0;i<HID_SIZE;i++){
        hex_to_str(buffer[i],hex);
        debug_print(" 0x");
        debug_print(hex);
        if(i%7==1){
            debug_print("\r\n");
        }
    }
    i2c_command((hid_i2c_packet*) buffer);
}