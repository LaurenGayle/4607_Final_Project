# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2_w CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

# Pull in Pico Extras for the I2S audio libraries
set(PICO_EXTRAS_PATH "${PICO_SDK_PATH}/../pico-extras" CACHE PATH "Path to Pico Extras")
include(${PICO_EXTRAS_PATH}/external/pico_extras_import.cmake)

project(Bluetooth_Test C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# Shared components (Components/<name>/, see Components/components.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../../../components.cmake)

add_executable(Bluetooth_Test Bluetooth_Test.c)

pico_set_program_name(Bluetooth_Test "Bluetooth_Test")
pico_set_program_version(Bluetooth_Test "0.1")

# Modify the below lines to enable/disable output over UART/USB
pico_enable_stdio_uart(Bluetooth_Test 0)
pico_enable_stdio_usb(Bluetooth_Test 1)

# The shared Bluetooth + audio components (they bring in BTstack, the SBC decoder,
# I2S and the shared btstack_config.h from Components/config/)
target_link_libraries(Bluetooth_Test
        pico_stdlib
        components_bt_speaker
        components_audio
        components_event_log
        # Wireless chip variant: Bluetooth only, so no lwIP (sets CYW43_LWIP=0)
        pico_cyw43_arch_none)

pico_add_extra_outputs(Bluetooth_Test)

