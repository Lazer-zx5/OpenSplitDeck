cmake_minimum_required(VERSION 3.20.0)

# Pad wiring comes from pad-test, app.overlay adds the pressure board and the motor
set(DTC_OVERLAY_FILE
	${CMAKE_CURRENT_LIST_DIR}/../pad-test/app.overlay
	${CMAKE_CURRENT_LIST_DIR}/../pad-position/faster-spi.overlay
	${CMAKE_CURRENT_LIST_DIR}/app.overlay
)
list(APPEND EXTRA_ZEPHYR_MODULES ${CMAKE_CURRENT_LIST_DIR}/../../trackpad)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(trackpad_demo)

target_sources(app PRIVATE src/main.c)
