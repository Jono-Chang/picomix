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
# CMakeLists.txt — picomix: simultaneous USB (UAC2) + A2DP sink mixer for Pico 2 W.
cmake_minimum_required(VERSION 3.13)

# RP2350 / Pico 2 W. Must be set before the SDK is imported.
set(PICO_BOARD pico2_w)

# Bring in the SDK (pico_sdk_import.cmake is copied from the SDK — see README).
include(pico_sdk_import.cmake)

# Optional: pico-extras gives us pico_audio_i2s (the easy I2S path). If
# PICO_EXTRAS_PATH is set we import it; otherwise i2s_dac.c must use the raw
# PIO+DMA path. Import BEFORE project(), like the SDK.
if (DEFINED ENV{PICO_EXTRAS_PATH} AND (NOT PICO_EXTRAS_PATH))
    set(PICO_EXTRAS_PATH $ENV{PICO_EXTRAS_PATH})
endif ()
if (PICO_EXTRAS_PATH AND EXISTS "${PICO_EXTRAS_PATH}/external/pico_extras_import.cmake")
    include(${PICO_EXTRAS_PATH}/external/pico_extras_import.cmake)
    set(PICOMIX_HAVE_AUDIO_I2S 1)
    message(STATUS "picomix: pico-extras found — pico_audio_i2s available")
else ()
    set(PICOMIX_HAVE_AUDIO_I2S 0)
    message(STATUS "picomix: pico-extras NOT found — i2s_dac.c must use raw PIO+DMA")
endif ()

project(picomix C CXX ASM)

# Pico SDK 2.x+ is required for RP2350.
if (PICO_SDK_VERSION_STRING VERSION_LESS "2.0.0")
    message(FATAL_ERROR "picomix requires Pico SDK 2.0.0+ (RP2350); found ${PICO_SDK_VERSION_STRING}")
endif ()

pico_sdk_init()

add_executable(picomix
    src/main.c
    src/resampler.c
    src/i2s_dac.c
    src/usb_audio.c
    src/usb_descriptors.c
    src/bt_audio.c
)

# Headers (audio_config.h, ring_buffer.h, mixer.h, tusb_config.h, btstack_config.h)
# and the TinyUSB / BTstack config lookups all live in src/.
target_include_directories(picomix PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

# BT-only Pico W build: no Wi-Fi/networking, so disable the cyw43 lwIP glue
# (otherwise cyw43.h pulls in lwip/netif.h, which we don't configure).
target_compile_definitions(picomix PRIVATE CYW43_LWIP=0)

# --- Logging: RTT only. No USB serial (would clash with UAC), no UART. --------
pico_enable_stdio_rtt(picomix 1)
pico_enable_stdio_usb(picomix 0)
pico_enable_stdio_uart(picomix 0)

# --- Libraries ----------------------------------------------------------------
target_link_libraries(picomix
    pico_stdlib
    pico_multicore
    # Multicore-safe flash writes (BT link-key persistence parks Core 0)
    pico_flash
    # USB device (UAC2 speaker)
    tinyusb_device
    # I2S via PIO + DMA
    hardware_pio
    hardware_dma
    hardware_irq
    # Bluetooth Classic A2DP sink on the CYW43439 radio (BTstack-enabled cyw43)
    pico_cyw43_arch_threadsafe_background
    pico_btstack_cyw43
    pico_btstack_classic
    pico_btstack_sbc_decoder
)

# Easy I2S path: link pico_audio_i2s when pico-extras is present. i2s_dac.c can
# guard its easy-path code on this (e.g. #ifdef PICOMIX_HAVE_AUDIO_I2S).
if (PICOMIX_HAVE_AUDIO_I2S)
    target_link_libraries(picomix pico_audio_i2s)
    target_compile_definitions(picomix PRIVATE PICOMIX_HAVE_AUDIO_I2S=1)
endif ()

# .uf2 / .bin / .hex / .dis / .map
pico_add_extra_outputs(picomix)
