#include "cdc_functions.h"
#include <cstring>
#include "pico/stdio.h"
#include <cstdio>
#include <cstdlib>
#include "pico/bootrom.h"
#include "i2c_functions.h"

#ifndef NDEBUG
extern int SysprogsDebugger_SavePIOStateToBuffer(PIO pio, int mask, int flags, uint32_t inputValues);
extern int SysprogsDebugger_StepPIOs(PIO pio, int mask, int stepCount, int overrideMask);
#endif

const char * cmds [] = { "i2cget","i2cset","mdio_write","mdio_read","set_rx","set_tx","rtl_reset","set_rtl_mode","set_rtl_speed","get_rtl_mode","update_fw"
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
#ifndef NDEBUG


#endif
                        "prints help for commands"
};
void (*func_ptr[])(uint8_t *buffer,cdc_response_t resp) = {cdc_i2c_get,
                                                           cdc_i2c_set,
                                                           cdc_mdio_write,cdc_mdio_read,cdc_set_rx_pin,cdc_set_tx_pin,cdc_rtl_reset,cdc_set_rtl_mode,set_rtl_speed,cdc_get_rtl_mode,cdc_update_fw,
#ifndef NDEBUG


#endif
                                                           cdc_help};
int cmd_len = sizeof(cmds)/sizeof(cmds[0]);

size_t strnlen(const char *str, size_t max_len)
{
    const char * end = (const char *)memchr(str, '\0', max_len);
    if (end == NULL)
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

