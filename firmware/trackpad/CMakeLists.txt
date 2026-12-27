if(CONFIG_TRACKPAD)
  zephyr_include_directories(include)
  zephyr_library()
  zephyr_library_sources(
    src/trackpad.c src/rules.c src/touchpad.c src/position.c src/pressure.c
    src/haptics.c src/haptics_transistor.c
  )
endif()
