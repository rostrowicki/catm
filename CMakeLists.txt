cmake_minimum_required(VERSION 3.16)
project(catm VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(CATM_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
option(CATM_FUZZ "Build the libFuzzer target (clang only)" OFF)

# Static CRT: the exe runs without the Visual C++ redistributable
if(MSVC AND NOT CATM_SANITIZE)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

function(catm_configure target)
  if(WIN32)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
    if(CATM_SANITIZE)
      target_compile_options(${target} PRIVATE /fsanitize=address)
    endif()
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    if(CATM_SANITIZE)
      target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
  endif()
endfunction()

add_library(catm_core STATIC
  src/util.cpp
  src/style.cpp
  src/inline.cpp
  src/highlight.cpp
  src/renderer.cpp)
target_include_directories(catm_core PUBLIC src)
catm_configure(catm_core)

add_executable(catm src/main.cpp)
target_link_libraries(catm PRIVATE catm_core)
if(WIN32)
  target_link_libraries(catm PRIVATE shell32)
endif()
catm_configure(catm)

enable_testing()

add_executable(catm_tests tests/tests.cpp)
target_link_libraries(catm_tests PRIVATE catm_core)
target_compile_definitions(catm_tests PRIVATE CATM_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
catm_configure(catm_tests)
add_test(NAME unit_and_golden COMMAND catm_tests)

add_test(NAME cli COMMAND ${CMAKE_COMMAND}
  -DCATM=$<TARGET_FILE:catm>
  -DTEST_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests
  -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_tests.cmake)

if(CATM_FUZZ)
  add_executable(catm_fuzz tests/fuzz.cpp)
  target_link_libraries(catm_fuzz PRIVATE catm_core)
  target_compile_options(catm_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
  target_link_options(catm_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
