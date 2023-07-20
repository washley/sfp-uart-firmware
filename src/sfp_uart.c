#include <sys/cdefs.h>
// SPDX-License-Identifier: MIT
/*
 * Copyright 2023 John "Whinis" Turner <e4246d8e86dbd44ab792be0a88180dcb@whinis.com>
 *
 * This file is based on a file originally part of the https://github.com/Noltari/pico-uart-bridge
 * project from the following author
 * Copyright 2021 Álvaro Fernández Rojas <noltari@gmail.com>
 */

#include "hardware/irq.h"
#include "hardware/structs/sio.h"
#include "hardware/uart.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include <string.h>
#include "tusb.h"
#include "hardware/i2c.h"
#include "pico/bootrom.h"
#include "inc/config.h"

#include "inc/kernel_i2c_flags.h"
#include "inc/cdc_functions.h"

#define I2C_INST i2c0
#define I2C_SDA  16
#define I2C_SCL  17

/* commands from USB, must e.g. match command ids in kernel driver */
#define CMD_ECHO       0
#define CMD_GET_FUNC   1
#define CMD_SET_DELAY  2
#define CMD_GET_STATUS 3
#define CMD_I2C_IO     4
#define CMD_I2C_BEGIN  1  // flag fo I2C_IO
#define CMD_I2C_END    2  // flag fo I2C_IO

const unsigned long i2c_func = I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;

#define STATUS_IDLE        0
#define STATUS_ADDRESS_ACK 1
#define STATUS_ADDRESS_NAK 2

typedef struct TU_ATTR_PACKED
{
  uint8_t request;   /**< command request */
  uint8_t address;   /**< command length */
  uint8_t length;   /**< command length */
  uint8_t status;   /**< command status bits */
  uint8_t eeprom_addr;   /**< address to read or write from eeprom*/
  uint8_t buffer[HID_SIZE-5-1]; /**< data for request */
} hid_i2c_packet;

static uint8_t i2c_state = STATUS_IDLE;

#if !defined(MIN)
#define MIN(a, b) ((a > b) ? b : a)
#endif /* MIN */

#define CON_LED_PIN 24
#define RX_LED_PIN 23

#define DEF_BIT_RATE 115200
#define DEF_STOP_BITS 1
#define DEF_PARITY 0
#define DEF_DATA_BITS 8

typedef struct {
	uint8_t internal;
	uart_inst_t *const inst;
	uint irq;
	void *irq_fn;
	uint8_t tx_pin;
	uint8_t rx_pin;
	uint8_t con_led_pin;
	uint8_t rx_led_pin;
	uint8_t tx_led_pin;
} uart_id_t;

typedef struct {
	cdc_line_coding_t usb_lc;
	cdc_line_coding_t uart_lc;
	mutex_t lc_mtx;
	uint8_t uart_buffer[BUFFER_SIZE];
	uint32_t uart_pos;
	mutex_t uart_mtx;
	uint8_t usb_buffer[BUFFER_SIZE];
	uint32_t usb_pos;
	mutex_t usb_mtx;
} uart_data_t;

void uart0_irq_fn(void);
void uart1_irq_fn(void);
int rx_pin_cnt =0;
uint32_t rx_pin_timeout =0;

const uart_id_t UART_ID[CFG_TUD_CDC] = {
	 {
		.internal = 0,
		.inst = uart1,
		.irq = UART1_IRQ,
		.irq_fn = &uart1_irq_fn,
		.tx_pin = 21,
		.rx_pin = 20,
		.con_led_pin = 24,
		.rx_led_pin = 25,
		.tx_led_pin = 0
	},
#if CFG_TUD_CDC == 2
	{
		.internal = 1,
		.inst = 0,
		.irq = 0,
		.irq_fn = 0,
		.tx_pin = 0,
		.rx_pin = 0,
		.con_led_pin = 0,
		.rx_led_pin = 0,
		.tx_led_pin = 0
	},
#endif
};

uart_data_t UART_DATA[CFG_TUD_CDC];
uint8_t cmd_buffer[BUFFER_SIZE];
uint32_t cmd_pos = 0;
static inline uint databits_usb2uart(uint8_t data_bits)
{
	switch (data_bits) {
		case 5:
			return 5;
		case 6:
			return 6;
		case 7:
			return 7;
		default:
			return 8;
	}
}

static inline uart_parity_t parity_usb2uart(uint8_t usb_parity)
{
	switch (usb_parity) {
		case 1:
			return UART_PARITY_ODD;
		case 2:
			return UART_PARITY_EVEN;
		default:
			return UART_PARITY_NONE;
	}
}

static inline uint stopbits_usb2uart(uint8_t stop_bits)
{
	switch (stop_bits) {
		case 2:
			return 2;
		default:
			return 1;
	}
}

void update_uart_cfg(uint8_t itf)
{
	const uart_id_t *ui = &UART_ID[itf];
	uart_data_t *ud = &UART_DATA[itf];

	mutex_enter_blocking(&ud->lc_mtx);
	if(ui->internal){
		if(ud->usb_lc.bit_rate == PICO_STDIO_USB_RESET_MAGIC_BAUD_RATE){
			reset_usb_boot(0, PICO_STDIO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK);
		}
	}else{
		if (ud->usb_lc.bit_rate != ud->uart_lc.bit_rate) {
			uart_set_baudrate(ui->inst, ud->usb_lc.bit_rate);
			ud->uart_lc.bit_rate = ud->usb_lc.bit_rate;
		}

		if ((ud->usb_lc.stop_bits != ud->uart_lc.stop_bits) ||
			(ud->usb_lc.parity != ud->uart_lc.parity) ||
			(ud->usb_lc.data_bits != ud->uart_lc.data_bits)) {
			uart_set_format(ui->inst,
					databits_usb2uart(ud->usb_lc.data_bits),
					stopbits_usb2uart(ud->usb_lc.stop_bits),
					parity_usb2uart(ud->usb_lc.parity));
			ud->uart_lc.data_bits = ud->usb_lc.data_bits;
			ud->uart_lc.parity = ud->usb_lc.parity;
			ud->uart_lc.stop_bits = ud->usb_lc.stop_bits;
		}
	}

	mutex_exit(&ud->lc_mtx);
}

void usb_read_bytes(uint8_t itf)
{
	uart_data_t *ud = &UART_DATA[itf];
	uint32_t len = tud_cdc_n_available(itf);

	if (len &&
	    mutex_try_enter(&ud->usb_mtx, NULL)) {
		len = MIN(len, BUFFER_SIZE - ud->usb_pos);
		if (len) {
			uint32_t count;

			count = tud_cdc_n_read(itf, &ud->usb_buffer[ud->usb_pos], len);
			ud->usb_pos += count;
		}

		mutex_exit(&ud->usb_mtx);
	}
}

void usb_write_bytes(uint8_t itf)
{
	uart_data_t *ud = &UART_DATA[itf];

	if (ud->uart_pos &&
	    mutex_try_enter(&ud->uart_mtx, NULL)) {
		uint32_t count;

		count = tud_cdc_n_write(itf, ud->uart_buffer, ud->uart_pos);
		if (count < ud->uart_pos)
			memmove(ud->uart_buffer, &ud->uart_buffer[count],
			       ud->uart_pos - count);
		ud->uart_pos -= count;

		mutex_exit(&ud->uart_mtx);

		if (count)
			tud_cdc_n_write_flush(itf);
	}
}

void usb_cdc_process(uint8_t itf)
{
	uart_data_t *ud = &UART_DATA[itf];

	mutex_enter_blocking(&ud->lc_mtx);
	tud_cdc_n_get_line_coding(itf, &ud->usb_lc);
	mutex_exit(&ud->lc_mtx);

	usb_read_bytes(itf);
	usb_write_bytes(itf);
}

static inline void console_read_bytes(uint8_t itf)
{
	//create some buffers to store the console data
	uart_data_t *ud = &UART_DATA[itf];
    uint8_t cmd_changed = 0;
	//if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = ud->uart_buffer,
            .uart_pos=&ud->uart_pos,
            .uart_mtx=ud->uart_mtx,
    };
	if (ud->usb_pos &&
	    mutex_try_enter(&ud->usb_mtx, NULL)) {
        const uart_id_t *ui = &UART_ID[itf];
        uint32_t count = 0;
        //copy the console data to command and output buffer and reset counter
        memmove(&cmd_buffer[cmd_pos], &ud->usb_buffer,
                ud->usb_pos);
        mutex_enter_blocking(&ud->uart_mtx);
        memmove(&ud->uart_buffer[ud->uart_pos],ud->usb_buffer,ud->usb_pos);
        ud->uart_pos += ud->usb_pos;
        mutex_exit(&ud->uart_mtx);
        cmd_pos += ud->usb_pos;
        cmd_changed = 1;
        ud->usb_pos = 0;
        // make sure command buffer ends with null terminator
        cmd_buffer[cmd_pos + 1] = 0;
        mutex_exit(&ud->usb_mtx);
    }
   if (cmd_changed ){
   //&& mutex_try_enter(&ud->uart_mtx, NULL)) {
//		printf(cmd_buffer);
        uint32_t count = 0;
		// loop through received buffer looking for command, Grab write buffer mutex
		while (count < cmd_pos && count < BUFFER_SIZE) {
            if(cmd_buffer[count] == 8){
                cmd_pos -=1;
            }
			// if we get a carriage return then end search
			if(cmd_buffer[count] == 13 && count >1){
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
//		mutex_exit(&ud->uart_mtx);
   }
}

static inline void uart_read_bytes(uint8_t itf)
{
	uart_data_t *ud = &UART_DATA[itf];
	const uart_id_t *ui = &UART_ID[itf];
	if (uart_is_readable(ui->inst)) {
		mutex_enter_blocking(&ud->uart_mtx);

		while (uart_is_readable(ui->inst) &&
		       (ud->uart_pos < BUFFER_SIZE)) {
			if(rx_pin_cnt > 5){
				gpio_xor_mask(1 << ui->rx_led_pin);
				rx_pin_cnt = 0;
				rx_pin_timeout = 0;
			}
			ud->uart_buffer[ud->uart_pos] = uart_getc(ui->inst);
			ud->uart_pos++;
			rx_pin_cnt++;
		}

		mutex_exit(&ud->uart_mtx);
	}
}

void uart1_irq_fn(void)
{
	uart_read_bytes(0);
}

void uart_write_bytes(uint8_t itf)
{
	uart_data_t *ud = &UART_DATA[itf];

	if (ud->usb_pos &&
	    mutex_try_enter(&ud->usb_mtx, NULL)) {
		const uart_id_t *ui = &UART_ID[itf];
		uint32_t count = 0;

		while (uart_is_writable(ui->inst) &&
		       count < ud->usb_pos) {
			uart_putc_raw(ui->inst, ud->usb_buffer[count]);
			count++;
		}

		if (count < ud->usb_pos)
			memmove(ud->usb_buffer, &ud->usb_buffer[count],
			       ud->usb_pos - count);
		ud->usb_pos -= count;

		mutex_exit(&ud->usb_mtx);
	}
}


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
void debug_print(char* request) {}
#else
void debug_print(char * input) {
    uart_data_t *ud = &UART_DATA[1];
    //if there is console data and we can grab the mutex
    const cdc_response_t resp ={
            .uart_buffer = ud->uart_buffer,
            .uart_pos=&ud->uart_pos,
            .uart_mtx=ud->uart_mtx,
    };
    cdc_print_to_usb(resp,input);
}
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

void init_uart_data(uint8_t itf)
{
	const uart_id_t *ui = &UART_ID[itf];
	uart_data_t *ud = &UART_DATA[itf];

	/* Pinmux */
	if(ui->internal == 0){
		gpio_set_function(ui->rx_pin, GPIO_FUNC_UART);
		gpio_set_function(ui->tx_pin, GPIO_FUNC_UART);
	}
	gpio_init(ui->con_led_pin);
	gpio_set_dir(ui->con_led_pin, GPIO_OUT);

	gpio_init(ui->rx_led_pin);
	gpio_set_dir(ui->rx_led_pin, GPIO_OUT);

	gpio_init(ui->tx_led_pin);
	gpio_set_dir(ui->tx_led_pin, GPIO_OUT);


	/* USB CDC LC */
	ud->usb_lc.bit_rate = DEF_BIT_RATE;
	ud->usb_lc.data_bits = DEF_DATA_BITS;
	ud->usb_lc.parity = DEF_PARITY;
	ud->usb_lc.stop_bits = DEF_STOP_BITS;

	/* UART LC */
	if(ui->internal == 0){
		ud->uart_lc.bit_rate = DEF_BIT_RATE;
		ud->uart_lc.data_bits = DEF_DATA_BITS;
		ud->uart_lc.parity = DEF_PARITY;
		ud->uart_lc.stop_bits = DEF_STOP_BITS;
	}

	/* Buffer */
	ud->uart_pos = 0;
	ud->usb_pos = 0;
    if(ui->internal){
        ud->uart_pos =1;
        sprintf((char *)ud->uart_buffer,">");
    }
	/* Mutex */
	mutex_init(&ud->lc_mtx);
	mutex_init(&ud->uart_mtx);
	mutex_init(&ud->usb_mtx);

	/* UART start */
	if(ui->internal == 0){
		uart_init(ui->inst, ud->usb_lc.bit_rate);
		uart_set_hw_flow(ui->inst, false, false);
		uart_set_format(ui->inst, databits_usb2uart(ud->usb_lc.data_bits),
				stopbits_usb2uart(ud->usb_lc.stop_bits),
				parity_usb2uart(ud->usb_lc.parity));
		uart_set_fifo_enabled(ui->inst, false);

		/* UART RX Interrupt */
		irq_set_exclusive_handler(ui->irq, ui->irq_fn);
		irq_set_enabled(ui->irq, true);
		uart_set_irq_enables(ui->inst, true, false);
	}
}

_Noreturn void core1_entry(void)
{
	tusb_init();
	//printf("core-2");
	while (1) {
		int itf;
		int con = 0;

		tud_task();
		const uart_id_t *ui = NULL;
		uart_data_t *ud = NULL;
		for (itf = 0; itf < CFG_TUD_CDC; itf++) {
			if (tud_cdc_n_connected(itf)) {
				ui = &UART_ID[itf];
				con = 1;
				usb_cdc_process(itf);
			}
			gpio_put(ui->con_led_pin, con);
		}
	}
}

int main(void)
{
	int itf;

	set_sys_clock_khz(250000, false);
//#ifndef NDEBUG
//	stdio_semihosting_init();
//#endif
	usbd_serial_init();

	for (itf = 0; itf < CFG_TUD_CDC; itf++)
		init_uart_data(itf);

	gpio_init(I2C_SDA);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);

    gpio_init(I2C_SCL);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SCL);

    i2c_init(I2C_INST, 100000);
//#ifndef NDEBUG
//	printf("test\r\n");
//#endif
	multicore_reset_core1();
    sleep_ms(100);
	multicore_launch_core1(core1_entry);
	const uart_id_t *ui = NULL;
	while (1) {
		for (itf = 0; itf < CFG_TUD_CDC; itf++){
			ui = &UART_ID[itf];
			update_uart_cfg(itf);
			if(ui->internal){
				console_read_bytes(itf);
				continue;
			}
			uart_write_bytes(itf);
			rx_pin_timeout++;
			if(rx_pin_timeout > 5000){
				rx_pin_cnt = 0;
				rx_pin_timeout=0;
				gpio_put(ui->rx_led_pin,0);
			}
		}
	}

	return 0;
}
