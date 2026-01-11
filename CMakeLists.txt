# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.13)
include (pico_sdk_import.cmake)
project(pico-sfp-uart)

pico_sdk_init()

add_definitions(-DPICO_XOSC_STARTUP_DELAY_MULTIPLIER=64)
add_definitions(-DSYS_CLK_MHZ=144)
add_definitions(-DSYS_CLK_VREG_VOLTAGE_MIN=VREG_VOLTAGE_1_15)
add_definitions(-DPLL_SYS_VCO_FREQ_HZ=1440000000)
add_definitions(-DPLL_SYS_POSTDIV1=5)
add_definitions(-DPLL_SYS_POSTDIV2=2)

set(sfp_uart_SOURCES )

list(APPEND sfp_uart_SOURCES src/usb-descriptors.c
        src/cdc_functions.cpp src/i2c_functions.cpp src/eeprom.cpp inc/i2c_functions.h
        inc/common.h src/uart_handler.cpp inc/uart_handler.h
        src/lib/PD_UFP_Protocol.c src/lib/PD_UFP.cpp src/lib/FUSB302_UFP.c
        inc/lib/FUSB302_UFP.h inc/lib/PD_UFP.h inc/lib/PD_UFP_Protocol.h src/mdio.cpp inc/mdio.h inc/cdc_functions.h
        inc/eeprom.h)

set(ENABLE_PD true)
if(ENABLE_PD)
    add_definitions(-DENABLE_PD=true)
else()
    add_definitions(-DENABLE_PD=false)
endif(ENABLE_PD)

set(DEEP_DEBUG false)
if(DEEP_DEBUG)
    add_definitions(-DDEEP_DEBUG)
    list(APPEND sfp_uart_SOURCES inc/m0FaultDispatch.h src/m0FaultDispatch.c src/fault.c)
endif(DEEP_DEBUG)

add_executable(sfp_uart src/sfp_uart.cpp ${sfp_uart_SOURCES})

pico_generate_pio_header(sfp_uart ${CMAKE_CURRENT_LIST_DIR}/pio/uart_tx.pio)
pico_generate_pio_header(sfp_uart ${CMAKE_CURRENT_LIST_DIR}/pio/uart_rx.pio)

target_compile_options(sfp_uart PRIVATE -Wno-psabi)

target_include_directories(sfp_uart PUBLIC
        ./
        ./inc
        pico-sdk/lib/tinyusb/src)

target_link_libraries(sfp_uart
        hardware_flash
        hardware_i2c
        hardware_dma
        hardware_pio
        pico_multicore
        pico_stdlib
        pico_stdio_uart
        pico_stdio_usb
        tinyusb_device)

target_link_libraries(sfp_uart
        debug pico_stdio_semihosting
        debug hardware_exception
)

pico_add_extra_outputs(sfp_uart)
