cmake_minimum_required(VERSION 3.20.0)

# Same wiring as pad-test, with a faster SPI clock
set(DTC_OVERLAY_FILE
	${CMAKE_CURRENT_LIST_DIR}/../pad-test/app.overlay
	${CMAKE_CURRENT_LIST_DIR}/faster-spi.overlay
)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../trackpad)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pad_position)

set(PAD ${CMAKE_CURRENT_LIST_DIR}/../../trackpad/src)
target_include_directories(app PRIVATE ${PAD} ${PAD}/../include)
target_sources(app PRIVATE src/main.c ${PAD}/touchpad.c ${PAD}/position.c)
