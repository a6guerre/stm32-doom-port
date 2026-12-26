cmake_minimum_required(VERSION 3.20.0)

set(DTC_OVERLAY_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/boards/stm32f429i_disc1.overlay"
)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(stm32-doom-port)

target_sources(app PRIVATE
    src/main.c
)


add_subdirectory(drivers/usb_host)
