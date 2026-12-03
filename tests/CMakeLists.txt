cmake_minimum_required(VERSION 3.16)
project(esp32_ddm_switch_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(CTest)

# Unity (vendored, MIT — see tests/unity, tests/README.md).
add_library(unity STATIC unity/unity.c)
target_include_directories(unity PUBLIC unity)

# Code under test: the host's pure parsing module. The firmware's own
# ESP-IDF build compiles the same file (firmware/host/main/CMakeLists.txt).
set(FIRMWARE_HOST ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/host/main)
add_library(hid_parse STATIC ${FIRMWARE_HOST}/hid_parse.c)
target_include_directories(hid_parse PUBLIC ${FIRMWARE_HOST})
target_compile_options(hid_parse PRIVATE -Wall -Wextra)

# The emulator's pure mouse-folding module, extracted from emu_main.c
# the same way (firmware/emu/main/CMakeLists.txt compiles it too).
set(FIRMWARE_EMU ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/emu/main)
add_library(emu_mouse STATIC ${FIRMWARE_EMU}/emu_mouse.c)
target_include_directories(emu_mouse PUBLIC ${FIRMWARE_EMU})
target_compile_options(emu_mouse PRIVATE -Wall -Wextra)

foreach(t test_frame test_hid_parse test_convert)
  add_executable(${t} ${t}.c)
  target_link_libraries(${t} PRIVATE unity hid_parse)
  target_include_directories(${t} PRIVATE ${FIRMWARE_HOST})
  target_compile_options(${t} PRIVATE -Wall -Wextra)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

add_executable(test_emu_mouse test_emu_mouse.c)
target_link_libraries(test_emu_mouse PRIVATE unity emu_mouse)
target_include_directories(test_emu_mouse PRIVATE ${FIRMWARE_EMU})
target_compile_options(test_emu_mouse PRIVATE -Wall -Wextra)
add_test(NAME test_emu_mouse COMMAND test_emu_mouse)

# Seeded random-input driver for the frame parser and the HID parser /
# converters (fuzz_driver.c). Fixed seed, bounded iterations: the run
# is deterministic and takes a few seconds, so it is safe in CI.
# No libFuzzer on this VM — plain gcc + ASan/UBSan catch the same
# memory errors; rerun with a different FUZZ_SEED for a fresh input
# set (change the #define in fuzz_driver.c).
add_executable(fuzz_driver fuzz_driver.c)
target_link_libraries(fuzz_driver PRIVATE hid_parse)
target_include_directories(fuzz_driver PRIVATE ${FIRMWARE_HOST}
                           ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(fuzz_driver PRIVATE -Wall -Wextra)
add_test(NAME fuzz_driver COMMAND fuzz_driver)
