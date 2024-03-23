#include "cdc_functions.h"
#include <cstring>
#include "pico/stdio.h"
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include "pico/bootrom.h"
#include "i2c_functions.h"

const char * cmds [] = { "i2cget",
                         "i2cset",
                         "mdio_write",
                         "mdio_read",
                         "set_rx",
                         "set_tx",
                         "rtl_reset",
                         "set_rtl_mode",
                         "set_rtl_speed",
                         "get_rtl_mode",
                         "update_fw",
                         "gdisable_pull",
                         "set_gpull_en",
                         "gstate"
#ifndef NDEBUG


#endif
                         , "help"
};
const char * cmds_help [] = { "[CHIP-ADDRESS] [DATA-ADDRESS] [LEN] gets 1 or more bytes from a i2c address \n --hexlength if you want length to be a hex value",
                        "[CHIP-ADDRESS] [DATA-ADDRESS] [DATA] ... sets 1 or more bytes to a i2c address",
                        "[MMD] [REGISTER] [VALUE] sets the register to value",
                        "[MMD] [REGISTER] reads the register ",
                        "[PIN] Sets the rx pin for uart",
                        "[PIN] Sets the tx pin for uart",
                        "test function",
                        "test function",
                        "test function",
                        "reboots device into msc flash mode",
                              "test function",
                              "test function",
                              "test function",
#ifndef NDEBUG


#endif
                        "prints help for commands"
};
void (*func_ptr[])(uint8_t *buffer,cdc_response_t resp) = {cdc_i2c_get,
                                                           cdc_i2c_set,
                                                           cdc_mdio_write,
                                                           cdc_mdio_read,
                                                           cdc_set_rx_pin,
                                                           cdc_set_tx_pin,
                                                           cdc_rtl_reset,
                                                           cdc_set_rtl_mode,
                                                           set_rtl_speed,
                                                           cdc_get_rtl_mode,
                                                           cdc_update_fw,
                                                           cdc_gdisable_pull,
                                                           cdc_gpull_dir,
                                                           cdc_gstate,
#ifndef NDEBUG


#endif
                                                           cdc_help};
int cmd_len = sizeof(cmds)/sizeof(cmds[0]);

console_data_t CONSOLE_DATA;
uint8_t cmd_buffer[BUFFER_SIZE];
uint16_t cmd_pos=0;


void usb_console_read_bytes()
{
    uint32_t len = tud_cdc_n_available(1);
    if (len &&
        mutex_try_enter(&CONSOLE_DATA.usb_mtx, nullptr)) {
        len = MIN(len, BUFFER_SIZE - CONSOLE_DATA.usb_pos);
        if (len) {
            uint32_t count;
            // console is always on 1
            count = tud_cdc_n_read(1, &CONSOLE_DATA.usb_buffer[CONSOLE_DATA.usb_pos], len);
            CONSOLE_DATA.usb_pos += count;
        }
        mutex_exit(&CONSOLE_DATA.usb_mtx);
    }
}

void usb_console_write_bytes()
{

    if (CONSOLE_DATA.uart_pos &&
        mutex_try_enter(&CONSOLE_DATA.uart_mtx, nullptr)) {
        uint32_t count;

        count = tud_cdc_n_write(1, CONSOLE_DATA.uart_buffer, CONSOLE_DATA.uart_pos);
        if (count < CONSOLE_DATA.uart_pos)
            memmove(CONSOLE_DATA.uart_buffer, &CONSOLE_DATA.uart_buffer[count],
                    CONSOLE_DATA.uart_pos - count);
        CONSOLE_DATA.uart_pos -= count;

        mutex_exit(&CONSOLE_DATA.uart_mtx);

        if (count)
            tud_cdc_n_write_flush(1);
    }
}

void usb_cdc_console_process() {
    mutex_enter_blocking(&CONSOLE_DATA.lc_mtx);
    tud_cdc_n_get_line_coding(1, &CONSOLE_DATA.usb_lc);
    if(CONSOLE_DATA.usb_lc.bit_rate == PICO_STDIO_USB_RESET_MAGIC_BAUD_RATE){
        reset_usb_boot(0, PICO_STDIO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK);
    }
    mutex_exit(&CONSOLE_DATA.lc_mtx);
//    usb_console_read_bytes();
//    usb_console_write_bytes();
}

void console_read_bytes() {
    //create some buffers to store the console data
    uint8_t cmd_changed = 0;
    //if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = CONSOLE_DATA.uart_buffer,
            .uart_pos=&CONSOLE_DATA.uart_pos,
            .uart_mtx=CONSOLE_DATA.uart_mtx,
    };
    if (CONSOLE_DATA.usb_pos &&
        mutex_try_enter(&CONSOLE_DATA.usb_mtx, nullptr)) {
        uint32_t count = 0;
        //copy the console data to command and output buffer and reset counter
        memmove(&cmd_buffer[cmd_pos], &CONSOLE_DATA.usb_buffer,
                CONSOLE_DATA.usb_pos);
        mutex_enter_blocking(&CONSOLE_DATA.uart_mtx);
        int i = 0;
        uint8_t *ptr = CONSOLE_DATA.usb_buffer;
        if(*ptr==127){ //sometimes backspace looks like delete.
            *ptr=8;
        }
        while (i < CONSOLE_DATA.usb_pos)
        {
            //we only want alphanumeric, backspace, space, and new line
            if (
                    (*ptr == 8)
                    ||(*ptr == 13)
                    ||(*ptr == 32)
                    ||(*ptr > 47 && *ptr < 58)
                    ||(*ptr > 64 && *ptr < 91)
                    ||(*ptr > 94 && *ptr < 123))
            {
                cmd_buffer[i+cmd_pos] = *ptr;  //load the command into
                i++;
            }
            ptr++;

            if (isspace(*ptr) || *ptr == '\r') //we have a space or enter so command is done
                break;
        }
        memmove(&CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_pos],CONSOLE_DATA.usb_buffer,CONSOLE_DATA.usb_pos);
        CONSOLE_DATA.uart_pos += CONSOLE_DATA.usb_pos;
        // If there is a backspace as the next character
        if(CONSOLE_DATA.usb_buffer[CONSOLE_DATA.usb_pos-1] == 8){
            // If there is atleast one character in the command buffer
            if(cmd_pos > 0) {
                // add a space and another backspace, backspace moves
                // the cursor back one, space removes the character
                // then we move it back one again
                CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_pos] = 32;
                CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_pos + 1] = 8;
                CONSOLE_DATA.uart_pos += 2;
            }else{
                // else, don't echo back the backspace character
                CONSOLE_DATA.uart_buffer[CONSOLE_DATA.uart_pos-1] = 0;
            }
        }
        mutex_exit(&CONSOLE_DATA.uart_mtx);
        cmd_pos += CONSOLE_DATA.usb_pos;
        cmd_changed = 1;
        CONSOLE_DATA.usb_pos = 0;
        // make sure command buffer ends with null terminator
        cmd_buffer[cmd_pos + 1] = 0;
        mutex_exit(&CONSOLE_DATA.usb_mtx);
    }
    if (cmd_changed ){
        uint32_t count = 0;
        // loop through received buffer looking for command, Grab write buffer mutex
        while (count < cmd_pos && count < BUFFER_SIZE) {
            // We received a backspace
            if(cmd_buffer[count] == 8){
                // Clear it from, the command buffer
                cmd_buffer[count] = 0;
                // if we have atleast 1 extra character then output a space on the buffer
                if(count>0){
                    cmd_buffer[count-1] = 0;
                    cmd_pos -= 2;
                }else{
                    cmd_pos = 0;
                }
                break;
            }
            // if we get a carriage return then end search
            if(cmd_buffer[count] == 13 && cmd_pos >0){
                cdc_run_command(cmd_buffer,resp);
                cmd_pos = 0;
                break;
            }
            count++;
        }
        if(cmd_buffer[count] == 13){
            // after we process command add a new line and a > to end to signify we can take a command
            cdc_carriage(resp);
        }
    }
}

size_t strnlen(const char *str, size_t max_len)
{
    const char * end = (const char *)memchr(str, '\0', max_len);
    if (end == nullptr)
        return max_len;
    else
        return end - str;
}

void cdc_run_command(uint8_t *buffer,cdc_response_t resp){
    uint8_t cmd[64];
    uint32_t count = 0;
    while (count < 64) {
        cmd[count] = buffer[count];
        if(cmd[count]==32||cmd[count]==13){
            cmd[count] = 0;
            break;
        }
        count++;
    }
    cdc_print_to_usb(resp,"\n");
    for(int i = 0; i < cmd_len; ++i)
    {
        if(!strcmp(cmds[i], (const char*)cmd))
        {
            (*func_ptr[i])(buffer,resp);
            return;
        }
    }
    cdc_print_to_usb(resp,"Command not found");
}
void cdc_help(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    uint8_t cmd_buffer[BUFFER_SIZE];
    while (count < BUFFER_SIZE) {
        if(buffer[count] == 0 || buffer[count] == 13){
            break;
        }
        if(buffer[count] == 32){
            cmd_buffer[count] = 0;
            for(int i = 0; i < cmd_len; ++i)
            {
                if(!strcmp(cmds[i], (const char*)cmd_buffer))
                {
                    cdc_print_to_usb(resp,"\r\n");
                    cdc_print_to_usb(resp,cmds_help[i]);
                }
            }
            return;
        }
        cmd_buffer[count] = buffer[count];
        count++;
    }
    for(int i = 0; i < cmd_len; ++i)
    {
        cdc_print_to_usb(resp,cmds[i]);
        cdc_print_to_usb(resp,"\r\n");
        cdc_print_to_usb(resp,cmds_help[i]);
        cdc_print_to_usb(resp, "\r\n");
        if(i<cmd_len-1) {
            cdc_print_to_usb(resp, "\r\n");
        }
    }
}

void cdc_update_fw(uint8_t *buffer,cdc_response_t resp){
    // reboot to bootsel
    reset_usb_boot(0, 0);
}

void mdio_helper(uint8_t *buffer,cdc_response_t resp,bool write){
    uint32_t count = 0;
    uint8_t arg_buffer[BUFFER_SIZE];
    memset(arg_buffer,0,BUFFER_SIZE);
    uint16_t data[10];
    uint8_t arg_pos = 0;
    uint8_t skip = true;
    uint8_t *ptr = buffer;
    uint8_t *arg_ptr = arg_buffer;
    uint8_t base = 16;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;
            //parse the string to a value
            if(arg_pos == 0){
                base =10;
            }
            if(arg_buffer[1]=='x') {
                data[arg_pos] = (uint16_t) strtol((const char*)&arg_buffer[2], NULL, base);
            }else {
                data[arg_pos] = (uint16_t) strtol((const char*)&arg_buffer[0], NULL, base);
            }
            base = 16;
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 2 && write) {
        cdc_print_to_usb(resp, "mdio_write requires 2 arguments \r\n>");
        return;
    }else if(arg_pos < 1 && !write){
        cdc_print_to_usb(resp,"mdio_read requires 1 arguments\r\n>");
        return;
    }
    char output_string[128];
    memset(output_string,0,128);
    if(write){
        rtl8221b_write_reg(0,data[0],data[1],data[2]);
        append_string(output_string,"Success\r\n");
    }else{
        uint16_t r = rtl8221b_read_reg(0,data[0],data[1]);
        hex_to_str_16(r,output_string);
        append_string(output_string,"\r\n");
    }
    cdc_print_to_usb(resp, output_string);

}

void cdc_mdio_read(uint8_t *buffer,cdc_response_t resp){
    mdio_helper(buffer,resp,false);
}
void cdc_mdio_write(uint8_t *buffer,cdc_response_t resp){
    // reboot to bootsel
    mdio_helper(buffer,resp,true);
}

void i2c_helper(uint8_t *buffer,cdc_response_t resp,bool write){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    uint8_t read_as_hex = false;
    uint8_t base = 16;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            // if we get a flag for hex length then the length is hex
            if(!strcmp("--hexlength", arg_buffer)) {
                read_as_hex = true;
                arg_ptr = arg_buffer;
                continue;
            }
            *arg_ptr = 0;

            // this flag only applies to length if we are reading
            if(!read_as_hex && arg_pos == 2 && !write){
                base = 10;
            }

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, base);
            base = 16;
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 2){
        if(write)
            cdc_print_to_usb(resp,"i2cset requires atleast 3 arguments \r\n>");
        else
            cdc_print_to_usb(resp,"i2cget requires 3 arguments\r\n>");
        return;
    }
    i2c_request r;
    hid_i2c_packet p;
    p.request = 7;
    p.address = data[0];
    uint8_t chip_address =  data[0];
    uint8_t eeprom_address = data[1];
    uint32_t total_length = 0;
    char output_string[128];
    memset(output_string,0,128);
    if(write) {
        p.address =  chip_address;
        p.eeprom_addr = eeprom_address;
        total_length = arg_pos -1;
        p.length = total_length;
        p.status = 0; //write command
        memcpy(p.buffer,&data[2],arg_pos-2);
        r.hid_packet = &p;
        i2c_command(r,2); // I2C write address so we read the correct section
        append_string(output_string,"\r\n");
        if(r.hid_packet->status == 1){
            append_string(output_string,"Success");
        }else{
            append_string(output_string,"Error");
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
        append_string(output_string,"\r\n");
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
                append_string(output_string," ");
                append_string(output_string,hex);
                if ((i + 1) % 16 == 0) {
                    append_string(output_string,"\r\n");
                    cdc_print_to_usb(resp, output_string);
                    memset(output_string,0,128);
                }
            }
            requested_length -= buffer_size;
            if(requested_length < buffer_size) {
                buffer_size = requested_length;
            }
        }
    }
    cdc_print_to_usb(resp, output_string);
    //cdc_print_to_usb(resp,"test\r\n>");
}

void cdc_i2c_get(uint8_t *buffer,cdc_response_t resp){
    i2c_helper(buffer,resp,false);
}

void cdc_i2c_set(uint8_t *buffer,cdc_response_t resp){
    // reboot to bootsel
    i2c_helper(buffer,resp,true);
}

void cdc_set_tx_pin(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 1){
        cdc_print_to_usb(resp,"set_tx requires 1 arguments\r\n>");
        return;
    }
    uart.set_uart_pin(false,data[0]);
    cdc_print_to_usb(resp,"success\r\n");
}

void cdc_set_rx_pin(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 1){
        cdc_print_to_usb(resp,"set_rx requires 1 arguments\r\n>");
        return;
    }
    uart.set_uart_pin(true,data[0]);
    cdc_print_to_usb(resp,"success\r\n");
}
void cdc_gdisable_pull(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 1){
        cdc_print_to_usb(resp,"set_rx requires 2 arguments\r\n>");
        return;
    }
    gpio_disable_pulls(data[0]);
    cdc_print_to_usb(resp,"success\r\n");
}
void cdc_gpull_dir(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 2){
        cdc_print_to_usb(resp,"set_rx requires 1 arguments\r\n>");
        return;
    }
    gpio_disable_pulls(data[0]);
    if(data[1]==1){
        gpio_pull_up(data[0]);
    }else{
        gpio_pull_down(data[0]);
    }
    cdc_print_to_usb(resp,"success\r\n");
}
void cdc_gstate(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 1){
        cdc_print_to_usb(resp,"set_rx requires 1 arguments\r\n>");
        return;
    }
    cdc_print_to_usb(resp,"GPIO_FUNC:");
    char str[10];
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_function(data[0]));
    cdc_print_to_usb(resp,str);
    cdc_print_to_usb(resp,"\r\n");
    cdc_print_to_usb(resp,"GPIO_OUT:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_out_level(data[0]));
    cdc_print_to_usb(resp,str);
    cdc_print_to_usb(resp,"\r\n");
    cdc_print_to_usb(resp,"GPIO_DIR:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_dir(data[0]));
    cdc_print_to_usb(resp,str);
    cdc_print_to_usb(resp,"\r\n");
    cdc_print_to_usb(resp,"GPIO_DRIVE:");
    // sprintf() to print num to str buffer
    sprintf(str, "%d", gpio_get_drive_strength(data[0]));
    cdc_print_to_usb(resp,str);
    cdc_print_to_usb(resp,"\r\n");
}

void cdc_set_rtl_mode(uint8_t *buffer,cdc_response_t resp){
    uint rtl8221b_addr = 0;
    rtl8221b_write_reg(rtl8221b_addr,30,0x75f3,0); //undocumented thingy according to https://lore.kernel.org/lkml/30e4fb909f5fac1734562c9822e5d72b5c0497cf.1682163424.git.daniel@makrotopia.org/
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    rtl8221b_write_reg(rtl8221b_addr,30,0x697A,(val & 0b1111111111000000));
    rtl8221b_write_reg(rtl8221b_addr,30,0x6a04,0x0503);
    rtl8221b_write_reg(rtl8221b_addr,30,0x6f10,0xd455);
    rtl8221b_write_reg(rtl8221b_addr,30,0x6f11,0x8020);
}

void set_rtl_speed(uint8_t *buffer,cdc_response_t resp){
    uint32_t count = 0;
    char arg_buffer[BUFFER_SIZE] = {0};
    uint16_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    char *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;

            //parse the string to a value
            data[arg_pos] = (uint16_t)strtol(arg_buffer, NULL, 10);
            arg_pos+=1;
            arg_ptr = arg_buffer;
        }
        if(*ptr == 0 || *ptr == 13){
            break;
        }
        if(!skip) {
            *arg_ptr = *ptr;
            arg_ptr++;
        }
        ptr++;
        count++;
    }
    if(arg_pos < 1){
        cdc_print_to_usb(resp,"set_rtl_speed requires 1 arguments\r\n>");
        return;
    }
    uint rtl8221b_addr = 0;
    rtl8221b_write_reg(rtl8221b_addr,30,0x75f3,0); //undocumented thingy according to https://lore.kernel.org/lkml/30e4fb909f5fac1734562c9822e5d72b5c0497cf.1682163424.git.daniel@makrotopia.org/
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    cdc_print_to_usb(resp," Setting 697a to ");
    char hex[4];
    memset(hex,0,4);
    hex_to_str_16((val & 0b1111111111000000)+data[0],hex);
    cdc_print_to_usb(resp,hex);
    cdc_print_to_usb(resp," \r\n");
    rtl8221b_write_reg(rtl8221b_addr,30,0x697A,(val & 0b1111111111000000)+data[0]);
    rtl8221b_write_reg(rtl8221b_addr,30,0x6a04,0x0503);
    switch (data[0]) {
        case 0:
        case 2:
        default:
            rtl8221b_write_reg(rtl8221b_addr,30,0x6f10,0xd455);
            break;
        case 1:
        case 3:
            rtl8221b_write_reg(rtl8221b_addr,30,0x6f10,0xd433);
            break;
    }
    rtl8221b_write_reg(rtl8221b_addr,30,0x6f11,0x8020);
    //update compatibility value
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x75B5);
    rtl8221b_write_reg(rtl8221b_addr,30,0x75B5,(val & 0b1111111111111000)+0x8);
}

void cdc_rtl_reset(uint8_t *buffer,cdc_response_t resp){
    gpio_put(PHY_RST_PIN,false);
    sleep_ms(100);
    gpio_put(PHY_RST_PIN,true);
}

void cdc_get_rtl_mode(uint8_t *buffer,cdc_response_t resp){
    uint rtl8221b_addr = 0;
    uint16_t val = rtl8221b_read_reg(rtl8221b_addr,30,0x697A);
    cdc_print_to_usb(resp,"Link(0x697A.15):");
    if(val & 0x8000){
        cdc_print_to_usb(resp," Yes\r\n");
    }else{
        cdc_print_to_usb(resp," No\r\n");
    }
    uint8_t mode = val &0b0000000000011111;
    cdc_print_to_usb(resp,"SDS option mode(0x697A.5:0):");
    switch(mode){
        case 0:
            cdc_print_to_usb(resp," 2500Base-X+SGMII\r\n");
            break;
        case 1:
            cdc_print_to_usb(resp," HiSGMII+SGMII\r\n");
            break;
        case 2:
            cdc_print_to_usb(resp," 2500Base-X\r\n");
            break;
        case 3:
            cdc_print_to_usb(resp," HiSGMII\r\n");
            break;
        default:
            cdc_print_to_usb(resp," Unknown\r\n");
            break;
    }

    val = rtl8221b_read_reg(rtl8221b_addr,30,0x6A04) & 0b0000011100000000;
    cdc_print_to_usb(resp,"MDIO select(0x6A04.10:8):");
    switch(val >> 8){
        case 0b100:
            cdc_print_to_usb(resp," SGMII\r\n");
            break;
        case 0b101:
            cdc_print_to_usb(resp," HiSGMII/2500BASE-X\r\n");
            break;
        default:
            cdc_print_to_usb(resp," Unknown\r\n");
            break;
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758C) & 0b0000000000000001;
    cdc_print_to_usb(resp,"SERDES Signal Detect(0x758C.0):");
    if(val){
        cdc_print_to_usb(resp," Yes\r\n");
    }else{
        cdc_print_to_usb(resp," No\r\n");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x758D);
    cdc_print_to_usb(resp,"SERDES Link(0x758D.3):");
    if(val& 0b0000000000000010){
        cdc_print_to_usb(resp," Up\r\n");
    }else{
        cdc_print_to_usb(resp," Down\r\n");
    }
    cdc_print_to_usb(resp,"SERDES All Channel OK (0x758D.2):");
    if(val& 0b0000000000000100){
        cdc_print_to_usb(resp," Yes\r\n");
    }else{
        cdc_print_to_usb(resp," No\r\n");
    }
    cdc_print_to_usb(resp,"SERDES Link Change (0x758D.1):");
    if(val& 0b0000000000001000){
        cdc_print_to_usb(resp," Up\r\n");
    }else{
        cdc_print_to_usb(resp," Down\r\n");
    }
    val = rtl8221b_read_reg(rtl8221b_addr,30,0x7580) & 0b1000000000011111;
    cdc_print_to_usb(resp,"SERDES Mode:");
    switch(val& 0b0000000000011111){
        case 0b00010:
            cdc_print_to_usb(resp," SGMII\r\n");
            break;
        case 0b10010:
            cdc_print_to_usb(resp," HiSGMII\r\n");
            break;
        case 0b10110:
            cdc_print_to_usb(resp," 2500BASE-X\r\n");
            break;
        case 0b11111:
            cdc_print_to_usb(resp," Off\r\n");
            break;
            break;
        default:
            cdc_print_to_usb(resp," Unknown\r\n");
            break;
    }
    val = rtl8221b_read_reg(rtl8221b_addr,31,0xA434) & 0b0000011000110100;
    cdc_print_to_usb(resp,"Eth Link:");
    if((val& 0b0000000000000100) >> 2 == 1){
        cdc_print_to_usb(resp," Up\r\n");
    }else{
        cdc_print_to_usb(resp," Down\r\n");
    }
    cdc_print_to_usb(resp,"Eth Mode:");
    switch((val& 0b0000011000000000) >> 9){
        case 0b00:
            switch((val& 0b0000000000110000) >> 4){
                case 0b00:
                    cdc_print_to_usb(resp," 10M\r\n");
                    break;
                case 0b01:
                    cdc_print_to_usb(resp," 100M\r\n");
                    break;
                case 0b10:
                    cdc_print_to_usb(resp," 1G\r\n");
                    break;
                default:
                    cdc_print_to_usb(resp," Unknown\r\n");
                    break;
            }
            break;
        case 0b01:
            cdc_print_to_usb(resp," 2.5G\r\n");
            break;
        default:
            cdc_print_to_usb(resp," Unknown\r\n");
            break;
    }
}

void cdc_carriage(cdc_response_t resp){
    // after we process command add a new line and a > to end to signify we can take a command
    cdc_print_to_usb(resp,"\r\n>");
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
void append_string(char *buffer, const char *string) {
    uint32_t input_len = strnlen(string,BUFFER_SIZE);
    uint32_t current_pos = strnlen(buffer,BUFFER_SIZE);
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
void hex_to_str_32 (uint32_t iVal,char *output_buf)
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

void cdc_print_to_usb(cdc_response_t resp, const char *input_buf) {
    uint32_t input_len = strnlen(input_buf,BUFFER_SIZE);
    uint8_t write_buf[BUFFER_SIZE];
    if(input_len > BUFFER_SIZE){
        input_len = BUFFER_SIZE;
    }
    memmove(write_buf,input_buf,input_len);
    //if we will overrun the buffer then reset the pointer location
    mutex_enter_blocking(&resp.uart_mtx);
    if(input_len+*resp.uart_pos +1 > BUFFER_SIZE){
        *resp.uart_pos = BUFFER_SIZE - input_len -1;
    }
    memmove((char*)&resp.uart_buffer[*resp.uart_pos],write_buf,input_len);
    *resp.uart_pos += input_len;
    mutex_exit(&resp.uart_mtx);
    uart_puts(uart0, input_buf);
}

void cdc_print_to_usb_len(cdc_response_t resp,const char * input_buf,uint32_t size){
    uint32_t input_len = strnlen(input_buf,size);
    uint8_t write_buf[BUFFER_SIZE];
    if(input_len > BUFFER_SIZE){
        input_len = BUFFER_SIZE;
    }
    memmove(write_buf,input_buf,input_len);
    //if we will overrun the buffer then reset the pointer location
    mutex_enter_blocking(&resp.uart_mtx);
    if(input_len+*resp.uart_pos +1 > BUFFER_SIZE){
        *resp.uart_pos = BUFFER_SIZE - input_len -1;
    }
    memmove((char*)&resp.uart_buffer[*resp.uart_pos],write_buf,input_len);
    *resp.uart_pos += input_len;
    mutex_exit(&resp.uart_mtx);
    uart_puts(uart0, input_buf);
}

void cdc_init() {
    mutex_init(&CONSOLE_DATA.lc_mtx);
    mutex_init(&CONSOLE_DATA.uart_mtx);
    mutex_init(&CONSOLE_DATA.usb_mtx);
}

