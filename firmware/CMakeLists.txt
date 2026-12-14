cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(induction_heater_pico1 C CXX ASM)

pico_sdk_init()

add_executable(induction_heater_pico1
    src/main.c
    src/buttons.c
    src/heater_ctrl.c
    src/lcd.c
    src/touch.c
    src/ui.c
    src/debug.c
    src/scpi.c
)

pico_generate_pio_header(induction_heater_pico1 ${CMAKE_CURRENT_LIST_DIR}/src/heater.pio)
pico_generate_pio_header(induction_heater_pico1 ${CMAKE_CURRENT_LIST_DIR}/src/lcd.pio)
target_include_directories(induction_heater_pico1 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

target_link_libraries(induction_heater_pico1
    pico_stdlib
    pico_multicore
    pico_flash
    hardware_pio
    hardware_clocks
    hardware_adc
    hardware_flash
)

pico_add_extra_outputs(induction_heater_pico1)
pico_set_program_name(induction_heater_pico1 "induction_heater_pico1")
pico_set_program_version(induction_heater_pico1 "0.1")
pico_enable_stdio_uart(induction_heater_pico1 1)   # UART0 GP0 TX / GP1 RX -> ESP32 Wi-Fi SCPI bridge
pico_enable_stdio_usb(induction_heater_pico1 1)
