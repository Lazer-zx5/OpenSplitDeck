cmake_minimum_required(VERSION 3.20.0)

# Pad wiring and position code come from the earlier tests, app.overlay adds the motor pin
set(DTC_OVERLAY_FILE
	${CMAKE_CURRENT_LIST_DIR}/../pad-test/app.overlay
	${CMAKE_CURRENT_LIST_DIR}/../pad-position/faster-spi.overlay
	${CMAKE_CURRENT_LIST_DIR}/app.overlay
)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../trackpad)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pad_buzz)

set(PAD ${CMAKE_CURRENT_LIST_DIR}/../../trackpad/src)
target_include_directories(app PRIVATE ${PAD} ${PAD}/../include)
target_sources(app PRIVATE src/main.c ${PAD}/touchpad.c ${PAD}/position.c)
