cmake_minimum_required(VERSION 3.20.0)

# Same wiring as pad-test
set(DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/../pad-test/app.overlay)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../trackpad)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pad_scan)

target_sources(app PRIVATE src/main.c)
