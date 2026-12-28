cmake_minimum_required(VERSION 3.20.0)

# Pad wiring comes from pad-test, pressure board and motor from trackpad-demo
set(DTC_OVERLAY_FILE
	${CMAKE_CURRENT_LIST_DIR}/../TestFW/pad-test/app.overlay
	${CMAKE_CURRENT_LIST_DIR}/../TestFW/pad-position/faster-spi.overlay
	${CMAKE_CURRENT_LIST_DIR}/../TestFW/trackpad-demo/app.overlay
	${CMAKE_CURRENT_LIST_DIR}/app.overlay
)
list(APPEND EXTRA_ZEPHYR_MODULES ${CMAKE_CURRENT_LIST_DIR}/../trackpad)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(steam_controller)

target_sources(app PRIVATE src/main.c src/link.c src/halves.c src/report.c src/session.c)
