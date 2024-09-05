#pragma clang diagnostic push
#pragma ide diagnostic ignored "cppcoreguidelines-narrowing-conversions"
#include "cdc_functions.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include "pico/bootrom.h"
#include "i2c_functions.h"
#include "version.h"

const char * cmds [] = { "i2cget",
                         "i2cset",
                         "mdio_write",
                         "mdio_read",
                         "set_rx_pin",
                         "set_tx_pin",
                         "rtl_reset",
                         "rtl_set_serdes_mode",
                         "rtl_clear_serdes_mode",
                         "rtl_set_eth_speed",
                         "rtl_clear_eth_speed",
                         "rtl_get_info",
                         "rtl_get_leds",
                         "enable_sfp",
                         "disable_sfp",
                         "cycle_sfp",
                         "update_fw",
//                         "save_eeprom",
//                         "read_eeprom",
                         "version",
                         "help"
};
extern uint8_t rtl_serdes_mode;

const char * cmds_help [] = { "[CHIP-ADDRESS] [DATA-ADDRESS] [LEN] gets 1 or more bytes from a i2c address \n     --hexlength if you want length to be a hex value",
                              "[CHIP-ADDRESS] [DATA-ADDRESS] [DATA] ... sets 1 or more bytes to a i2c address",
                              "[MMD] [REGISTER] [VALUE] sets the register to value",
                              "[MMD] [REGISTER] reads the register ",
                              "[PIN] Sets the rx pin for uart\r\n    Valid values are 0-9 with 2-9 being pins on the SFP socket",
                              "[PIN] Sets the tx pin for uart\r\n    Valid values are 0-9 with 2-9 being pins on the SFP socket",
                              "Resets media converter IC",
                              "Set the mode of the media converter.\r\n    1 for manual \r\n    2 for auto\r\n    any other entry resets",
                              "Reset the mode of the media converter to default values(auto)",
                              "Set the speed of the ethernet port.\r\n    1 for 10M \r\n    2 for 100M\r\n    3 for 1G\r\n    4 for 2.5g\r\n    any other entry resets",
                              "Reset speed of ethernet to default values(auto negotiate)",
                              "Get the current speed and link status of the media converter",
                              "Get the current led status",
                              "Enables power to the SFP Module",
                              "Disables power to the SFP Module",
                              "Power cycles the SFP Module",
                              "reboots device into msc flash mode",
//                              "",
//                              "",
                              "get SFP-BUDDY version",
                              "prints help for commands"
};



void (*func_ptr[])() = {cdc_i2c_get,
                        cdc_i2c_set,
                        cdc_mdio_write,
                        cdc_mdio_read,
                        cdc_set_rx_pin,
                        cdc_set_tx_pin,
                        cdc_rtl_reset,
                        cdc_set_serdes_mode,
                        cdc_clear_serdes_speed,
                        cdc_set_eth_speed,
                        cdc_clear_eth_speed,
                        cdc_get_rtl_info,
                        cdc_rtl_led_status,
                        cdc_enable_sfp,
                        cdc_disable_sfp,
                        cdc_cycle_sfp,
                        cdc_update_fw,
                        cdc_eeprom_save,
                        cdc_eeprom_read,
                        cdc_version,
                        cdc_help
};


int cmd_len = sizeof(cmds)/sizeof(cmds[0]);

console_data_t CONSOLE_DATA;

[[maybe_unused]] uint8_t uart_buf_get(){
    if(CONSOLE_DATA.uart_head_pos > CONSOLE_DATA.uart_tail_pos) {
        if (CONSOLE_DATA.uart_head_pos == 0) {
            CONSOLE_DATA.uart_head_pos = CDC_BUFFER_SIZE;
        } else {
            CONSOLE_DATA.uart_head_pos--;
        }
        if (CONSOLE_DATA.uart_head_pos == 0) {
            CONSOLE_DATA.uart_head_pos = CDC_BUFFER_SIZE;
        } else {
            CONSOLE_DATA.uart_head_pos--;
        }
    }
    return CONSOLE_DATA.uart_buffer[(CONSOLE_DATA.uart_head_pos + 1)% CDC_BUFFER_SIZE] == 0;
}

void uart_buf_put(uint8_t val){
    if(CONSOLE_DATA.uart_head_pos  == CDC_BUFFER_SIZE){
        CONSOLE_DATA.uart_head_pos = 0;
    }else{
        CONSOLE_DATA.uart_head_pos++;
    }
    CONSOLE_DATA.uart_buffer[(CONSOLE_DATA.uart_head_pos - 1)% CDC_BUFFER_SIZE] = val;
}

/// Returns true if the buffer is empty
bool uart_buf_empty() {
    return CONSOLE_DATA.uart_head_pos == CONSOLE_DATA.uart_tail_pos;
}

void usb_console_read_bytes()
{
    uint32_t len = tud_cdc_n_available(1);
    if (len) {
        len = MIN(len, CDC_BUFFER_SIZE - CONSOLE_DATA.cmd_pos);
        if (len) {
            // console is always on 1
            tud_cdc_n_read(1, CONSOLE_DATA.usb_buffer, len);
        }
    }
    uint8_t *ptr = CONSOLE_DATA.usb_buffer;
    if(mutex_try_enter(&CONSOLE_DATA.uart_mtx, nullptr)) {
        while (*ptr) {
            //if we get backspace or backspace that looks like delete
            if (*ptr == 127) {
                *ptr = 8;//sometimes backspace looks like delete.
            }else if (
                    (*ptr==8)
                    || (*ptr == 13) // \r
                    || (*ptr >= 32 && *ptr < 127)) // <space> and all characters not delete
            {
                // copy character to command buffer and send it back out to the console
                CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos] = *ptr;  //load the command into cmd buffer


                // if last section was "--" then its a key value, set start position
                if(CONSOLE_DATA.cmd_pos> 2
                    && CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos-1]==45
                   && CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos-2]==45){
                    CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].key_start_pos=CONSOLE_DATA.cmd_pos;
                }
                // If it is not backspace
                if(*ptr!=8){
                    uart_buf_put(*ptr); // add to uart buffer

                    // if it is a space then we are separating commands or key from value
                    if(isspace(*ptr) || *ptr == '\r') {
                        CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos] = 0;
                        if(CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].key_start_pos > 0){
                            CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].key_end_pos = CONSOLE_DATA.cmd_pos;
                        }else {
                            CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].value_end_pos = 0;
                            if(CONSOLE_DATA.cmd_pos > 0) {
                                CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].value_end_pos =  CONSOLE_DATA.cmd_pos;
                            }
                        }
                        // if its a new line then when set the end and don't care about any other characters for now.
                        if(*ptr == '\r') {
                            CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].is_end = true;
                            break;
                        }else {
                            if (CONSOLE_DATA.cmd_list_pos < 128) {
                                CONSOLE_DATA.cmd_list_pos++;
                            }
                        }
                    }else{
                        //if its not a space and we have not stored a value yet. Store a value
                        if(CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].key_start_pos == 0 && CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos]!=45 &&
                           !CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].started){
                            CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].value_start_pos = CONSOLE_DATA.cmd_pos;
                            CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].started = true;
                        }
                    }
                    CONSOLE_DATA.cmd_pos++;
                }else {
                    // remove backspace from command buffer
                    CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos] = 0;
                    // if we are not at zero then go back one position
                    if(CONSOLE_DATA.cmd_pos > 0){
                        CONSOLE_DATA.cmd_pos--;
                    }
                    // check if its not zero, if it is remove it
                    if(CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos]!= 0){
                        CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_pos] = 0;
                        // add a space and another backspace, backspace moves
                        // the cursor back one, space removes the character
                        // then we move it back one again
                        uart_buf_put(8);
                        uart_buf_put(32);
                        uart_buf_put(8);
                    }
                }
            }
            ptr++;
        }
        mutex_exit(&CONSOLE_DATA.uart_mtx);
    }
    memset(CONSOLE_DATA.usb_buffer,0,128);
}

void usb_console_write_bytes()
{

    if (!uart_buf_empty() &&
        mutex_try_enter(&CONSOLE_DATA.uart_mtx, nullptr)) {
        uint32_t count;
        // set the end to our head
        uint16_t end = CONSOLE_DATA.uart_head_pos;

        // if the head is less than the tail we have looped set end to end of buffer
        if (end < CONSOLE_DATA.uart_tail_pos)
            end = CDC_BUFFER_SIZE;

        //transfer from tail to end
        count = tud_cdc_n_write(1, &CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_tail_pos],end-CONSOLE_DATA.uart_tail_pos);

        //set new tail position
        memset(&CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_tail_pos], 0,count);
        CONSOLE_DATA.uart_tail_pos = (CONSOLE_DATA.uart_tail_pos + count) % CDC_BUFFER_SIZE;

        //if we didn't clean out the circular buffer then finish it.
        if(CONSOLE_DATA.uart_tail_pos ==0 && CONSOLE_DATA.uart_head_pos != 0){
            count = tud_cdc_n_write(1, &CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_tail_pos],CONSOLE_DATA.uart_head_pos-CONSOLE_DATA.uart_tail_pos);
            //if we didn't transfer it all then set the tail postition
            memset(&CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_tail_pos], 0,
                   count);
            CONSOLE_DATA.uart_tail_pos = (CONSOLE_DATA.uart_tail_pos + count) % CDC_BUFFER_SIZE;

        }

        mutex_exit(&CONSOLE_DATA.uart_mtx);

        if (count)
            tud_cdc_n_write_flush(1); 
    }
}

void usb_cdc_console_process() {
    //if you set your baud to the magic baud reboot into bootloader mode, one of many methods to provide access to update
    tud_cdc_n_get_line_coding(1, &CONSOLE_DATA.usb_lc);
    if(CONSOLE_DATA.usb_lc.bit_rate == PICO_STDIO_USB_RESET_MAGIC_BAUD_RATE){
        reset_usb_boot(0, PICO_STDIO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK);
    }
    // read the waiting bytes from usb
    usb_console_read_bytes();
    //if we got a command, proccess it
    if(CONSOLE_DATA.cmd_list[CONSOLE_DATA.cmd_list_pos].is_end){
        cdc_run_command();
        cdc_carriage();
    }
    //write any result
    usb_console_write_bytes();
}

size_t strnlen(const char *str, size_t max_len)
{
    const char * end = (const char *)memchr(str, '\0', max_len);
    if (end == nullptr)
        return max_len;
    else
        return end - str;
}

void reset_cmd_list(){
    // Clear the command list
    for(uint8_t cmd_reset_i =0; cmd_reset_i< CONSOLE_DATA.cmd_list_pos+1; cmd_reset_i++){
        CONSOLE_DATA.cmd_list[cmd_reset_i].is_end = false;
        CONSOLE_DATA.cmd_list[cmd_reset_i].key_end_pos = 0;
        CONSOLE_DATA.cmd_list[cmd_reset_i].key_start_pos = 0;
        CONSOLE_DATA.cmd_list[cmd_reset_i].value_start_pos = 0;
        CONSOLE_DATA.cmd_list[cmd_reset_i].value_end_pos = 0;
        CONSOLE_DATA.cmd_list[cmd_reset_i].started = false;
    }
    // Reset command list position
    CONSOLE_DATA.cmd_list_pos = 0;

    //reset command position
    CONSOLE_DATA.cmd_pos = 0;

    //clear command buffer
    memset(CONSOLE_DATA.cmd_buffer,0,CDC_BUFFER_SIZE);
}

void cdc_run_command(){
    cdc_print_to_usb("\n");
    for(int i = 0; i < cmd_len; ++i)
    {
        if(!strcmp(cmds[i],
                   reinterpret_cast<const char *>(&CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[0].value_start_pos])))
        {
            (*func_ptr[i])();
            reset_cmd_list();
            return;
        }
    }
    cdc_print_to_usb("Command not found");
    reset_cmd_list();
}
void cdc_help(){
    if(!CONSOLE_DATA.cmd_list[0].is_end) {
        //copy command to buffer
        for (int i = 0; i < cmd_len; ++i) {
            if (!strcmp(cmds[i],
                        reinterpret_cast<const char *>(&CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[1].value_start_pos]))) {
                cdc_print_to_usb("\r\n");
                cdc_print_to_usb(cmds_help[i]);
                return;
            }
        }
    }
    for(int i = 0; i < cmd_len; ++i)
    {
        cdc_print_to_usb(cmds[i]);
        cdc_print_to_usb("\r\n");
        cdc_print_to_usb(cmds_help[i]);
        cdc_print_to_usb( "\r\n");
        if(i<cmd_len-1) {
            cdc_print_to_usb( "\r\n");
        }
    }
}

void cdc_update_fw(){
    // reboot to bootsel
    reset_usb_boot(0, 0);
}

void mdio_helper(bool write){
    uint8_t arg_buffer[50];
    uint16_t data[4];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        if(data_pos == 0){
            base =10;
        }
        //if there is an x assume hex value and skip first 2 characters
        if(arg_buffer[1]=='x') {
            data[data_pos] = (uint16_t) strtol((const char*)&arg_buffer[2], nullptr, base);
        }else {
            data[data_pos] = (uint16_t) strtol((const char*)&arg_buffer[0], nullptr, base);
        }

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end){
            break;
        }
        arg_pos++;
    }

    if(data_pos < 2 && write) {
        cdc_print_to_usb( "mdio_write requires 2 arguments \r\n>");
        return;
    }else if(data_pos < 1 && !write){
        cdc_print_to_usb("mdio_read requires 1 arguments\r\n>");
        return;
    }
    char output_string[128];
    memset(output_string,0,128);
    if(write){
        rtl8221b_write_reg(0,data[0],data[1],data[2]);
        append_string_len(output_string,"Success\r\n",128);
    }else{
        uint16_t r = rtl8221b_read_reg(0,data[0],data[1]);
        hex_to_str_16(r,output_string);
        append_string_len(output_string,"\r\n",128);
    }
    cdc_print_to_usb_len( output_string,128);

}

void cdc_mdio_read(){
    mdio_helper(false);
}
void cdc_mdio_write(){
    // reboot to bootsel
    mdio_helper(true);
}

void i2c_helper(bool write){
    uint8_t read_as_hex = false;
    uint8_t arg_buffer[50];
    uint16_t data[300];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            memset(arg_buffer,0,50);
            memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].key_start_pos],
                   MIN(CONSOLE_DATA.cmd_list[arg_pos].key_end_pos - CONSOLE_DATA.cmd_list[arg_pos].key_start_pos, 50));
            if(!strcmp("--hexlength", reinterpret_cast<const char *>(arg_buffer))) {
                read_as_hex = true;
                continue;
            }
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        if(!read_as_hex && data_pos == 2 && !write){
            base = 10;
        }
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint16_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end){
            break;
        }
        arg_pos++;
    }

    if(data_pos < 2){
        if(write)
            cdc_print_to_usb("i2cset requires atleast 3 arguments \r\n>");
        else
            cdc_print_to_usb("i2cget requires 3 arguments\r\n>");
        return;
    }
    i2c_request r;
    hid_i2c_packet p;
    p.request = 7;
    p.address = data[0];
    uint8_t chip_address =  data[0];
    uint8_t eeprom_address = data[1];
    uint32_t total_length;
    char output_string[128];
    memset(output_string,0,128);
    if(write) {
        p.address =  chip_address;
        p.eeprom_addr = eeprom_address;
        total_length = data_pos -1;
        p.length = total_length;
        p.status = 0; //write command
        memcpy(p.buffer,&data[2],data_pos-2);
        r.hid_packet = &p;
        i2c_command(r,2); // I2C write address so we read the correct section
        append_string_len(output_string,"\r\n",128);
        if(r.hid_packet->status == 1){
            append_string_len(output_string,"Success",7);
        }else{
            append_string_len(output_string,"Error",5);
        }
    }else {
        total_length = data[2];
        p.status = 0; //write the address
        p.address = chip_address;
        p.eeprom_addr = eeprom_address;
        p.length = 1;
        r.hid_packet = &p;
        i2c_command(r,2); // I2C write address so we read the correct section

        uint8_t buffer_size = sizeof(r.hid_packet->buffer);
        uint16_t requested_length = total_length;
        if(requested_length < buffer_size) {
            buffer_size = requested_length;
        }
        append_string_len(output_string,"\r\n",2);
        while(requested_length>=buffer_size && requested_length >0 ) {
            p = (const hid_i2c_packet){ 0 };
            r.hid_packet = &p;
            p.request = 7;
            p.address = chip_address;
            p.eeprom_addr = eeprom_address;
            p.status = 1;
            p.length = buffer_size;
            i2c_command(r, 2);
            char hex[4];
            for (int i = 0; i < buffer_size; i++) {
                hex_to_str(r.hid_packet->buffer[i], hex);
                append_string_len(output_string," ",1);
                append_string_len(output_string,hex,4);
                if ((i + 1) % 16 == 0) {
                    append_string_len(output_string,"\r\n",128);
                    cdc_print_to_usb_len( output_string,128);
                    memset(output_string,0,128);
                }
            }
            requested_length -= buffer_size;
            if(requested_length < buffer_size) {
                buffer_size = requested_length;
            }
        }
    }
    cdc_print_to_usb_len( output_string,128);
    //cdc_print_to_usb("test\r\n>");
}

void cdc_i2c_get(){
    i2c_helper(false);
}

void cdc_i2c_set(){
    // reboot to bootsel
    i2c_helper(true);
}

void cdc_set_uart_pin(bool is_rx){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 1){
        cdc_print_to_usb("set_tx requires 1 arguments\r\n>");
        return;
    }
    uart.set_uart_pin(is_rx,data[0]);
    cdc_print_to_usb("success\r\n");
}

void cdc_set_tx_pin(){
    cdc_set_uart_pin(false);
}

void cdc_set_rx_pin(){
    cdc_set_uart_pin(true);
}

[[maybe_unused]] void cdc_gdisable_pull(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 1){
        cdc_print_to_usb("gpio disable pull requires 1 arguments\r\n>");
        return;
    }
    gpio_disable_pulls(data[0]);
    cdc_print_to_usb("success\r\n");
}

[[maybe_unused]] void cdc_gpull_dir(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 2){
        cdc_print_to_usb("gpio set pull requires 2 arguments\r\n>");
        return;
    }
    gpio_disable_pulls(data[0]);
    if(data[1]==1){
        gpio_pull_up(data[0]);
    }else{
        gpio_pull_down(data[0]);
    }
    cdc_print_to_usb("success\r\n");
}

[[maybe_unused]] void cdc_gstate(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos , 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 1){
        cdc_print_to_usb("gpio state requires 1 arguments\r\n>");
        return;
    }
    cdc_print_to_usb("GPIO_FUNC:");
    char str[10];
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_function(data[0]));
    cdc_print_to_usb_len(str,10);
    cdc_print_to_usb("\r\n");
    cdc_print_to_usb("GPIO_OUT:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_out_level(data[0]));
    cdc_print_to_usb_len(str,10);
    cdc_print_to_usb("\r\n");
    cdc_print_to_usb("GPIO_DIR:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_dir(data[0]));
    cdc_print_to_usb_len(str,10);
    cdc_print_to_usb("\r\n");
    cdc_print_to_usb("GPIO_DRIVE:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_drive_strength(data[0]));
    cdc_print_to_usb_len(str,10);
}
void cdc_set_serdes_mode(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 1){
        cdc_print_to_usb("set_rtl_speed requires 1 arguments\r\n>");
        return;
    }
    uint8_t  speed = data[0];
    cdc_print_to_usb(" Setting serdes mode to ");
    auto eeprom_reg = (speed_reg)eeprom_ptr->read(0);
    auto speedReg =speed_reg(eeprom_reg);
    switch (speed) {
        case 1:
            speedReg.serdes_active = 1;
            speedReg.serdes_mode = 0;
            cdc_print_to_usb("2.5G manual \r\n");
            break;
        case 2:
            speedReg.serdes_active = 1;
            speedReg.serdes_mode = 2;
            cdc_print_to_usb("2.5G (Auto) \r\n");
            break;
        default:
            speedReg.serdes_active = 0;
            speedReg.serdes_mode = 0;
            cdc_print_to_usb("cleared \r\n");
            break;

    }
    eeprom_ptr->save(0,(char)speedReg);
    set_rtl_speed();
}
void cdc_clear_serdes_speed(){
    cdc_print_to_usb(" clearing serdes mode \r\n");
    auto eeprom_reg = (speed_reg)eeprom_ptr->read(0);
    auto speedReg =speed_reg(eeprom_reg);
    speedReg.serdes_active = 0;
    speedReg.serdes_mode = 0;
    eeprom_ptr->save(0,(char)speedReg);
    set_rtl_speed();
}
void cdc_set_eth_speed(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    if(data_pos < 1){
        cdc_print_to_usb("set_rtl_speed requires 1 arguments\r\n>");
        return;
    }
    uint8_t  speed = data[0];
    cdc_print_to_usb(" Setting eth speed to ");
    auto eeprom_reg = (speed_reg)eeprom_ptr->read(0);
    auto speedReg =speed_reg(eeprom_reg);
    switch (speed) {
        case 1:
            speedReg.eth_active = 1;
            speedReg.eth_speed = 0;
            cdc_print_to_usb("10M \r\n");
            break;
        case 2:
            speedReg.eth_active = 1;
            speedReg.eth_speed = 1;
            cdc_print_to_usb("100M \r\n");
            break;
        case 3:
            speedReg.eth_active = 1;
            speedReg.eth_speed = 2;
            cdc_print_to_usb("1G \r\n");
            break;
        case 4:
            speedReg.eth_active = 1;
            speedReg.eth_speed = 5;
            cdc_print_to_usb("2.5G \r\n");
            break;
        default:
            speedReg.eth_active = 0;
            speedReg.eth_speed = 0;
            cdc_print_to_usb("cleared \r\n");
            break;

    }
    eeprom_ptr->save(0,(char)speedReg);
    set_rtl_speed();
}
void cdc_clear_eth_speed(){
    cdc_print_to_usb(" clearing eth speed \r\n");
    auto eeprom_reg = (speed_reg)eeprom_ptr->read(0);
    auto speedReg =speed_reg(eeprom_reg);
    speedReg.eth_active = 0;
    speedReg.eth_speed = 0;
    eeprom_ptr->save(0,(char)speedReg);
    set_rtl_speed();
}

void cdc_rtl_reset(){
    gpio_put(PHY_RST_PIN,false);
    sleep_ms(100);
    gpio_put(PHY_RST_PIN,true);
}

void cdc_disable_sfp(){
    gpio_disable_pulls(SFP_EN_PIN);
    gpio_set_dir(SFP_EN_PIN,GPIO_OUT);
    gpio_put(SFP_EN_PIN,false);
    cdc_print_to_usb("SFP Power Disabled\r\n>");
}

void cdc_enable_sfp(){
    gpio_set_dir(SFP_EN_PIN,GPIO_IN);
    gpio_pull_up(SFP_EN_PIN);
    cdc_print_to_usb("SFP Power Enabled\r\n>");
}

void cdc_cycle_sfp(){
    gpio_disable_pulls(SFP_EN_PIN);
    gpio_set_dir(SFP_EN_PIN,GPIO_OUT);
    gpio_put(SFP_EN_PIN,false);
    sleep_ms(100);
    gpio_set_dir(SFP_EN_PIN,GPIO_IN);
    gpio_pull_up(SFP_EN_PIN);
    cdc_print_to_usb("SFP Power Cycled\r\n>");
}

void cdc_get_rtl_info(){
    uint rtl8221b_addr = 0;
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    uint8_t mode = val &0b0000000000011111;
    cdc_print_to_usb("SDS option mode(0x697A.5:0):");
    switch(mode){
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

    val = rtl8221b_read_reg(rtl8221b_addr,30,0x6A04) & 0b0000011100000000;
    cdc_print_to_usb("MDIO select(0x6A04.10:8):");
    switch(val >> 8){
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
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758C) & 0b0000000000000001;
    cdc_print_to_usb("SERDES Signal Detect(0x758C.0):");
    if(val){
        cdc_print_to_usb(" Yes\r\n");
    }else{
        cdc_print_to_usb(" No\r\n");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758D);
    cdc_print_to_usb("SERDES Link(0x758D.3):");
    if(val& 0b0000000000000010){
        cdc_print_to_usb(" Up\r\n");
    }else{
        cdc_print_to_usb(" Down\r\n");
    }
    cdc_print_to_usb("SERDES All Channel OK (0x758D.2):");
    if(val& 0b0000000000000100){
        cdc_print_to_usb(" Yes\r\n");
    }else{
        cdc_print_to_usb(" No\r\n");
    }
    cdc_print_to_usb("SERDES Link Change (0x758D.1):");
    if(val& 0b0000000000001000){
        cdc_print_to_usb(" Up\r\n");
    }else{
        cdc_print_to_usb(" Down\r\n");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x7580) & 0b1000000000011111;
    cdc_print_to_usb("SERDES Mode:");
    switch(val& 0b0000000000011111){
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
    val = rtl8221b_read_reg(rtl8221b_addr,31,0xA434) & 0b0000011000110100;
    cdc_print_to_usb("Eth Link:");
    if((val& 0b0000000000000100) >> 2 == 1){
        cdc_print_to_usb(" Up\r\n");
    }else{
        cdc_print_to_usb(" Down\r\n");
    }
    cdc_print_to_usb("Eth Mode:");
    switch((val& 0b0000011000000000) >> 9){
        case 0b00:
            switch((val& 0b0000000000110000) >> 4){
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

void cdc_rtl_led_status(){
    char output_string[128];
    memset(output_string,0,128);
    uint16_t r = rtl8221b_read_reg(0,31,0xD030);
    hex_to_str_16(r,output_string);
    append_string_len(output_string,"\r\n",128);
    cdc_print_to_usb_len( output_string,128);
    r = rtl8221b_read_reg(0,31,0xD032);
    hex_to_str_16(r,output_string);
    append_string_len(output_string,"\r\n",128);
    cdc_print_to_usb_len( output_string,128);
    r = rtl8221b_read_reg(0,31,0xD034);
    hex_to_str_16(r,output_string);
    append_string_len(output_string,"\r\n",128);
    cdc_print_to_usb_len( output_string,128);
    r = rtl8221b_read_reg(0,31,0xD036);
    hex_to_str_16(r,output_string);
    append_string_len(output_string,"\r\n",128);
    cdc_print_to_usb_len( output_string,128);
    r = rtl8221b_read_reg(0,31,0xD040);
    hex_to_str_16(r,output_string);
    append_string_len(output_string,"\r\n",128);
    cdc_print_to_usb_len( output_string,128);
}

void cdc_eeprom_save(){
    uint8_t arg_buffer[50];
    uint8_t data[5];
    uint8_t base = 16;
    uint8_t arg_pos = 1;
    uint8_t data_pos = 0;
    while (arg_pos < 128) {
        // skip any options
        if(CONSOLE_DATA.cmd_list[arg_pos].key_start_pos != 0){
            arg_pos++;
            continue;
        }
        memset(arg_buffer,0,50);
        memcpy(arg_buffer, &CONSOLE_DATA.cmd_buffer[CONSOLE_DATA.cmd_list[arg_pos].value_start_pos],
               MIN(CONSOLE_DATA.cmd_list[arg_pos].value_end_pos - CONSOLE_DATA.cmd_list[arg_pos].value_start_pos, 50));
        //if there is an x assume hex value and skip first 2 characters
        data[data_pos] = (uint8_t)strtol(reinterpret_cast<const char *>(arg_buffer), nullptr, base);

        base = 16;
        data_pos++;
        // if this command was "the end" then no more parsing required
        if(CONSOLE_DATA.cmd_list[arg_pos].is_end || data_pos >=4){
            break;
        }
        arg_pos++;
    }
    eeprom_ptr->save(0,data[0]);
    char output_string[10];
    append_string_len(output_string,"data:",10);
    hex_to_str(data[0],output_string);
    append_string_len(output_string,"\r\n",10);
    cdc_print_to_usb_len( output_string,10);
    cdc_print_to_usb("success\r\n");
}
void cdc_eeprom_read(){
    char output_string[10];
    uint8_t r = eeprom_ptr->read(0);
    hex_to_str(r,output_string);
    append_string_len(output_string,"\r\n",10);
    cdc_print_to_usb_len( output_string,10);
    cdc_print_to_usb("success\r\n");
}

void cdc_init() {
    mutex_init(&CONSOLE_DATA.lc_mtx);
    mutex_init(&CONSOLE_DATA.uart_mtx);
    reset_cmd_list();
}

void cdc_version() {

    const char version[] = MAJOR_VERSION "." MINOR_VERSION "." BUILD_VERSION ;
    cdc_print_to_usb_len(version,sizeof(version));
}

void cdc_carriage(){
    // after we process command add a new line and a > to end to signify we can take a command
    cdc_print_to_usb("\r\n>");
}
void hex_to_str (int iVal,char *output_buf)
{
    char sHex[3];
    sHex[2] = '\0';
    for (int i = 1; i >= 0; --i)
    {
        char c = iVal & 0x0F;
        if ( c >= 10 ) c += 'A' - 10;
        else c += '0';
        sHex[i] = c;
        iVal >>= 4;
    }
    memmove(output_buf,sHex,3);
}
/*
 * Append String
 * Takes in the buffer you are writing too and the additional string
 * Adds a null to the end of the current buffer
 * */
[[maybe_unused]] void append_string(char *buffer, const char *string) {
    append_string_len(buffer,string,BUFFER_SIZE);
}

void append_string_len(char *buffer, const char *string,uint32_t len){
    uint32_t input_len = strnlen(string,MIN(len,BUFFER_SIZE));
    uint32_t current_pos = strnlen(buffer,MIN(len,BUFFER_SIZE));
    char *ptr = &buffer[current_pos];
    memmove(ptr,string,input_len);
    ptr+=input_len;
    ptr++;
    *ptr = 0;
}

void hex_to_str_16 (uint16_t iVal,char *output_buf)
{
    char sHex[5];
    sHex[4] = '\0';
    for (int i = 3; i >= 0; --i)
    {
        char c = iVal & 0x0F;
        if ( c >= 10 ) c += 'A' - 10;
        else c += '0';
        sHex[i] = c;
        iVal >>= 4;
    }
    memmove(output_buf,sHex,5);
}

[[maybe_unused]] void hex_to_str_32 (uint32_t iVal,char *output_buf)
{
    char sHex[9];
    sHex[8] = '\0';
    for (int i = 8; i >= 0; --i)
    {
        char c = iVal & 0x0F;
        if ( c >= 10 ) c += 'A' - 10;
        else c += '0';
        sHex[i] = c;
        iVal >>= 4;
    }
    memmove(output_buf,sHex,9);
}

void cdc_print_to_usb(const char *input_buf) {
    uint32_t input_len = strnlen(input_buf,BUFFER_SIZE);
    cdc_print_to_usb_len(input_buf,input_len);
}

void cdc_print_to_usb_len(const char * input_buf,uint32_t size){
    //if we will overrun the buffer then reset the pointer location
    mutex_enter_blocking(&CONSOLE_DATA.uart_mtx);
    uint16_t i = 0;
    auto *ptr = input_buf;
    while(i < size){
        uart_buf_put(*ptr);
        i++;
        ptr++;
        if(*ptr == 0){
            break;
        }

    }
    mutex_exit(&CONSOLE_DATA.uart_mtx);
    uart_puts(uart0, input_buf);
}


#pragma clang diagnostic pop