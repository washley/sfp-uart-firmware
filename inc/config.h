#pragma clang diagnostic push

#if !defined(_CONFIG_H_)
#define _CONFIG_H_ // NOLINT(*-dcl37-c)

#ifdef __cplusplus
// when included in C++ file, let compiler know these are C functions
extern "C" {
#endif
#include "tusb_config.h"
#ifdef __cplusplus
}
#endif
#include "pico-sdk/src/rp2_common/pico_multicore/include/pico/multicore.h"

#define PD_I2C_INST i2c1
#define PD_I2C_SDA 22
#define PD_I2C_SCL 23

#define HW_UART_TX 28
#define HW_UART_RX 29

#define RTL_LINK_PIN 25

#define SFP_EN_PIN 8

#define MDIO_PIN 10
#define MDC_PIN 11
#define PHY_RST_PIN 3

#define ITF_NUM_VENDOR_0 0

#define EPNUM_VENDOR_0_OUT 0x01 // Endpoint 1
#define EPNUM_VENDOR_0_IN 0x81

#define EPNUM_HID_0_IN (0x85 + CFG_TUD_VENDOR)

#define USBD_CDC_0_EP_CMD (0x83 + CFG_TUD_VENDOR)
#define USBD_CDC_1_EP_CMD (0x81 + CFG_TUD_VENDOR)

#define USBD_CDC_0_EP_OUT (0x02 + CFG_TUD_VENDOR)
#define USBD_CDC_1_EP_OUT (0x01 + CFG_TUD_VENDOR)

#define USBD_CDC_0_EP_IN (0x84 + CFG_TUD_VENDOR)
#define USBD_CDC_1_EP_IN (0x82 + CFG_TUD_VENDOR)

#define HID_SIZE (32 + 5 + 1)
#define BUFFER_SIZE 2000
#define CDC_BUFFER_SIZE 2560
#define CDC_USB_BUFFER_SIZE 128

#define UART_RX_BUFFER_RING_BITS 8
#define RX_BUFFER_SIZE (1 << UART_RX_BUFFER_RING_BITS)

#define STD_BUF 128
#define BYTE_ALIGN 16

using cdc_response_t = struct cdc_response_t{
  uint8_t *uart_buffer;
  uint32_t *uart_pos;
  mutex_t uart_mtx;
};

#endif
#pragma clang diagnostic pop