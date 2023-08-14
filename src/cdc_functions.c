#include "cdc_functions.h"
#include <string.h>
#include "pico/stdio.h"
#include <stdio.h>
#include <stdlib.h>
#include "pico/bootrom.h"
#include "i2c_functions.h"

#include "inc/config.h"

char * cmds [] = { "i2cget","i2cset","update_fw", "test", "help"};
char * cmds_help [] = { "[CHIP-ADDRESS] [DATA-ADDRESS] [LEN] gets 1 or more bytes from a i2c address","[CHIP-ADDRESS] [DATA-ADDRESS] [DATA] ... sets 1 or more bytes to a i2c address","reboots device into msc flash mode", "test", "prints help for commands"};
void (*func_ptr[])(uint8_t *buffer,cdc_response_t resp) = {cdc_i2c_get,cdc_i2c_set,cdc_update_fw, cdc_test, cdc_help};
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
        if(!strcmp(cmds[i], cmd))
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
                if(!strcmp(cmds[i], cmd_buffer))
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
void cdc_test(uint8_t *buffer,cdc_response_t resp){
    cdc_print_to_usb(resp,"Command not implemented");
}
void cdc_update_fw(uint8_t *buffer,cdc_response_t resp){
    // reboot to bootsel
    reset_usb_boot(0, 0);
}
void i2c_helper(uint8_t *buffer,cdc_response_t resp,bool write){
    uint32_t count = 0;
    uint8_t arg_buffer[BUFFER_SIZE];
    memset(arg_buffer,0,BUFFER_SIZE);
    uint8_t data[300];
    uint8_t arg_pos = 0;
    bool skip = true;
    uint8_t *ptr = buffer;
    uint8_t *arg_ptr = arg_buffer;
    while (count < BUFFER_SIZE) {
        if(*ptr == 32 || *ptr == 0 || *ptr == 13){
            if(skip){ //we need to skip the first space which is infact the command itself
                skip = false;
                ptr++;
                count++;
                continue;
            }
            *arg_ptr = 0;
            data[arg_pos] = (int)strtol(arg_buffer, NULL, 16);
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
    r.hid_packet = &p;
    p.request = 7;
    p.status = !write;
    p.address = data[0];
    p.eeprom_addr = data[1];
    if(write) {
        p.length = arg_pos - 1;
        memcpy(p.buffer,&arg_buffer[2],arg_pos-2);
    }else {
        r.hid_packet = &p;
        p.status = 1; //write the address
        p.address = data[0];
        p.eeprom_addr = data[1];
        p.length = 1;
        i2c_command(r,2); // I2C write address so we read the correct section
        p.status = 0;
        p.length = data[2];
    }
    uint8_t buffer_size = sizeof(r.hid_packet->buffer);
    uint8_t requested_length = data[2];
    if(requested_length < buffer_size) {
        buffer_size = requested_length;
    }
    while(requested_length>=buffer_size && requested_length >0 ) {
        i2c_command(r, 2);
        cdc_print_to_usb(resp, "\r\n");
        char hex[4];
        for (int i = 0; i < buffer_size; i++) {
            hex_to_str(r.hid_packet->buffer[i], hex);
            cdc_print_to_usb(resp, " ");
            cdc_print_to_usb(resp, hex);
            if ((i + 1) % 8 == 0) {
                cdc_print_to_usb(resp, "\r\n");
            }
        }
        requested_length -= buffer_size;
    }
}
void cdc_i2c_get(uint8_t *buffer,cdc_response_t resp){
    i2c_helper(buffer,resp,false);
}
void cdc_i2c_set(uint8_t *buffer,cdc_response_t resp){
    // reboot to bootsel
    i2c_helper(buffer,resp,true);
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

void cdc_print_to_usb(cdc_response_t resp,char * input_buf){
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
void cdc_print_to_usb_len(cdc_response_t resp,char * input_buf,uint32_t size){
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
