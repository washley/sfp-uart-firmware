#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-easily-swappable-parameters"
#pragma ide diagnostic ignored "readability-math-missing-parentheses"
// SPDX-License-Identifier: MIT
/*
 * Copyright 2023 John "Whinis" Turner
 * <e4246d8e86dbd44ab792be0a88180dcb@whinis.com>
 *
 * This file is based on a file originally part of the
 * https://github.com/Noltari/pico-uart-bridge project from the following author
 * Copyright (c) 2021 Álvaro Fernández Rojas <noltari@gmail.com>
 *
 * This file is based on a file originally part of the
 * MicroPython project, http://micropython.org/
 *
 * Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
 * Copyright (c) 2019 Damien P. George
 */
#include "hardware/flash.h"
#include "inc/config.h"
#include <tusb.h>

#define USBD_DESC_LEN                                                          \
  (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN * CFG_TUD_CDC +                      \
   CFG_TUD_HID * TUD_HID_DESC_LEN + CFG_TUD_VENDOR * TUD_VENDOR_DESC_LEN)

#define USBD_ITF_CDC_0 (0 + CFG_TUD_VENDOR)
#define USBD_ITF_CDC_1 (2 + CFG_TUD_VENDOR)
#define ITF_NUM_HID (4 + CFG_TUD_VENDOR)
#define USBD_ITF_MAX (CFG_TUD_CDC * 2 + CFG_TUD_HID + CFG_TUD_VENDOR)

enum {
  DESC_STR_MAX = 20,
  USBD_CDC_CMD_MAX_SIZE = 8,
  USBD_CDC_IN_OUT_MAX_SIZE = 64,
  USBD_MAX_POWER_MA = 500,
  USBD_STR_0 = 0x00,
  USBD_STR_MANUF = 0x01,
  USBD_STR_PRODUCT = 0x02,
  USBD_STR_SERIAL = 0x03,
  USBD_STR_SERIAL_LEN = 17,
  USBD_STR_CDC = 0x04,
  STRING_DESC_VENDOR_0 = 0x05
};

static const tusb_desc_device_t usbd_desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0xC2F9,  // Vendor identifier
    .idProduct = 0x0004, // Product identifier
    .bcdDevice = 0x0100, // Protocol version
    .iManufacturer = USBD_STR_MANUF,
    .iProduct = USBD_STR_PRODUCT,
    .iSerialNumber = USBD_STR_SERIAL,
    .bNumConfigurations = 1,
};

uint8_t const desc_hid_report[] = {
    TUD_HID_REPORT_DESC_GENERIC_INOUT(HID_SIZE)}; // NOLINT(*-signed-bitwise)

// Invoked when received GET HID REPORT DESCRIPTOR
// Application return pointer to descriptor
// Descriptor contents must exist long enough for transfer to complete
uint8_t const *
tud_hid_descriptor_report_cb(__attribute__((unused)) uint8_t instance) {
  return desc_hid_report;
}

static const uint8_t usbd_desc_cfg[USBD_DESC_LEN] = {
    // NOLINT(*-math-missing-parentheses)
    TUD_CONFIG_DESCRIPTOR(
        1, USBD_ITF_MAX, USBD_STR_0, USBD_DESC_LEN, // NOLINT(*-signed-bitwise)
        TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, USBD_MAX_POWER_MA),
#if CFG_TUD_VENDOR
    TUD_VENDOR_DESCRIPTOR(ITF_NUM_VENDOR_0,
                          STRING_DESC_VENDOR_0, // NOLINT(*-signed-bitwise)
                          EPNUM_VENDOR_0_OUT, EPNUM_VENDOR_0_IN, 32),
#endif

    TUD_CDC_DESCRIPTOR(USBD_ITF_CDC_0, USBD_STR_CDC,
                       USBD_CDC_0_EP_CMD, // NOLINT(*-signed-bitwise)
                       USBD_CDC_CMD_MAX_SIZE, USBD_CDC_0_EP_OUT,
                       USBD_CDC_0_EP_IN, USBD_CDC_IN_OUT_MAX_SIZE),

#if CFG_TUD_CDC == 2
    TUD_CDC_DESCRIPTOR(USBD_ITF_CDC_1, USBD_STR_CDC,
                       USBD_CDC_1_EP_CMD, // NOLINT(*-signed-bitwise)
                       USBD_CDC_CMD_MAX_SIZE, USBD_CDC_1_EP_OUT,
                       USBD_CDC_1_EP_IN, USBD_CDC_IN_OUT_MAX_SIZE),
#endif

#if CFG_TUD_HID
    // Interface number, string index, protocol, report descriptor len, EP In &
    // Out address, size & polling interval
    TUD_HID_DESCRIPTOR(
        ITF_NUM_HID, 0, HID_ITF_PROTOCOL_NONE, // NOLINT(*-signed-bitwise)
        sizeof(desc_hid_report), EPNUM_HID_0_IN, USBD_CDC_IN_OUT_MAX_SIZE, 1),
#endif
};

//--------------------------------------------------------------------+
// HID Report Descriptor
//--------------------------------------------------------------------

static char usbd_serial[USBD_STR_SERIAL_LEN] = "000000000000";

static const char *const usbd_desc_str[] = {
    [USBD_STR_MANUF] = "Oops Electronics",
    [USBD_STR_PRODUCT] = "SFP Media Buddy",
    [USBD_STR_SERIAL] = usbd_serial,
    [USBD_STR_CDC] = "Board CDC",
    [STRING_DESC_VENDOR_0] = "Board I2C",
};

const uint8_t *tud_descriptor_device_cb(void) {
  return (const uint8_t *)&usbd_desc_device;
}

const uint8_t *
tud_descriptor_configuration_cb(__attribute__((unused)) uint8_t index) {
  return usbd_desc_cfg;
}

const uint16_t *
tud_descriptor_string_cb(uint8_t index,
                         __attribute__((unused)) uint16_t
                             langid) { // NOLINT(*-easily-swappable-parameters)
  static uint16_t desc_str[DESC_STR_MAX];
  uint8_t len = 0;

  if (index == 0) {
    desc_str[1] = 0x0409;
    len = 1;
  } else {
    const char *str = "";
    char serial[USBD_STR_SERIAL_LEN];

    if (index >= sizeof(usbd_desc_str) / sizeof(usbd_desc_str[0])) {
      return NULL;
    }

    str = usbd_desc_str[index];
    for (len = 0; len < DESC_STR_MAX - 1 && str[len];
         ++len) { // NOLINT(*-id-dependent-backward-branch)
      desc_str[1 + len] = str[len];
    }
  }

  desc_str[0] =
      (TUSB_DESC_STRING << 8) | (2 * len + 2); // NOLINT(*-signed-bitwise)

  return desc_str;
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "cert-err33-c"
void usbd_serial_init(void) {
  uint8_t id[8]; // NOLINT(*-identifier-length)

  flash_get_unique_id(id);

  snprintf(usbd_serial, USBD_STR_SERIAL_LEN,
           "%02X%02X%02X%02X%02X%02X%02X%02X", // NOLINT(*-err33-c)
           id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7]);
}
#pragma clang diagnostic pop

#pragma clang diagnostic pop