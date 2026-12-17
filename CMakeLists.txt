cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2)

# Use the prebuilt pioasm that the Pico VS Code extension installed (~/.pico-sdk/tools/<sdk>/pioasm).
# Without it the SDK builds pioasm from source, which needs a host C++ compiler ("No CMAKE_CXX_COMPILER could be found").
if(WIN32)
    set(YMH_HOME $ENV{USERPROFILE})
else()
    set(YMH_HOME $ENV{HOME})
endif()
if(NOT pioasm_DIR)
    file(GLOB YMH_PIOASM_CANDIDATES "${YMH_HOME}/.pico-sdk/tools/*/pioasm/pioasmConfig.cmake")
    list(SORT YMH_PIOASM_CANDIDATES)
    list(REVERSE YMH_PIOASM_CANDIDATES)
    if(YMH_PIOASM_CANDIDATES)
        list(GET YMH_PIOASM_CANDIDATES 0 YMH_PIOASM_CONFIG)
        get_filename_component(pioasm_DIR "${YMH_PIOASM_CONFIG}" DIRECTORY)
        message(STATUS "Using prebuilt pioasm from ${pioasm_DIR}")
    endif()
endif()

# copy pico_sdk_import.cmake from $PICO_SDK_PATH/external/ next to this file
include(pico_sdk_import.cmake)

project(ymh_pcm1702_to_i2s C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(ymh_pcm1702_to_i2s main.c)

# always optimise main.c, even in a Debug build: the audio loop relies on the PIO FIFO helpers being inlined into RAM
set_source_files_properties(main.c PROPERTIES COMPILE_OPTIONS "-O2")

pico_generate_pio_header(ymh_pcm1702_to_i2s ${CMAKE_CURRENT_LIST_DIR}/ymh_i2s.pio)

target_link_libraries(ymh_pcm1702_to_i2s
    pico_stdlib
    pico_multicore
    hardware_pio
    hardware_gpio
    hardware_i2c
    hardware_pwm
    hardware_adc
    hardware_vreg
    hardware_watchdog
    hardware_sync
    hardware_clocks)

# core 0 stack: the default 2 KB is tight (UI drawing, snprintf); give it 4 KB
target_compile_definitions(ymh_pcm1702_to_i2s PRIVATE PICO_STACK_SIZE=0x1000)

pico_enable_stdio_usb(ymh_pcm1702_to_i2s 1)
pico_enable_stdio_uart(ymh_pcm1702_to_i2s 0)

pico_add_extra_outputs(ymh_pcm1702_to_i2s)
