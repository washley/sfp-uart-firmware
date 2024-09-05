# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.13)

include(pico-sdk/pico_sdk_init.cmake)

project(pico-sfp-uart)

pico_sdk_init()

add_definitions(-DPICO_XOSC_STARTUP_DELAY_MULTIPLIER=64)


add_executable(sfp_uart src/sfp_uart.cpp src/usb-descriptors.c
        src/cdc_functions.cpp src/i2c_functions.cpp src/eeprom.cpp inc/i2c_functions.h
        inc/common.h src/uart_handler.cpp inc/uart_handler.h
        src/lib/PD_UFP_Protocol.c src/lib/PD_UFP.cpp src/lib/FUSB302_UFP.c
        inc/lib/FUSB302_UFP.h inc/lib/PD_UFP.h inc/lib/PD_UFP_Protocol.h src/mdio.cpp inc/mdio.h inc/cdc_functions.h inc/eeprom.h)

pico_generate_pio_header(sfp_uart ${CMAKE_CURRENT_LIST_DIR}/pio/uart_tx.pio)
pico_generate_pio_header(sfp_uart ${CMAKE_CURRENT_LIST_DIR}/pio/uart_rx.pio)

target_include_directories(sfp_uart PUBLIC
        ./
        ./inc
        pico-sdk/lib/tinyusb/src)

target_link_libraries(sfp_uart
        hardware_flash
        hardware_i2c
        hardware_dma
        pico_multicore
        pico_stdlib
        pico_stdio_uart
        pico_stdio_usb hardware_pio
        tinyusb_device)
target_link_libraries(sfp_uart
        debug pico_stdio_semihosting
        debug hardware_exception
)

pico_add_extra_outputs(sfp_uart)
