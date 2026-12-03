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

foreach(t test_frame test_hid_parse test_convert)
  add_executable(${t} ${t}.c)
  target_link_libraries(${t} PRIVATE unity hid_parse)
  target_include_directories(${t} PRIVATE ${FIRMWARE_HOST})
  target_compile_options(${t} PRIVATE -Wall -Wextra)
  add_test(NAME ${t} COMMAND ${t})
endforeach()
