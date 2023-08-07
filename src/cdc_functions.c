#include "cdc_functions.h"
#include <string.h>
#include "pico/stdio.h"
#include <stdio.h>
#include "pico/bootrom.h"

#include "inc/config.h"

char * cmds [] = { "update_fw", "test", "help"};
char * cmds_help [] = { "reboots device into msc flash mode", "test", "prints help for commands"};
void (*func_ptr[])(uint8_t *buffer,cdc_response_t resp) = {cdc_update_fw, cdc_test, cdc_help};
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
}
