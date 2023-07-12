
#if !defined(_CONFIG_H_)
#define _CONFIG_H_

#include "pico-sdk/src/rp2_common/pico_multicore/include/pico/multicore.h"

#define EPNUM_VENDOR_0_IN  0x85
#define HID_SIZE (32+5+1)
#define BUFFER_SIZE 2560

typedef struct {
	uint8_t *uart_buffer;
	uint32_t *uart_pos;
    mutex_t uart_mtx;
} cdc_response_t;

#endif