cmake_minimum_required(VERSION 3.20)
project(mvc2tools C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
# Floats in SSE2 registers, as the port compiles the game (ports/CMakeLists.txt): the 32-bit gcc otherwise computes in
# x87's 80-bit registers and rounds twice, and a float or double result could then differ from Python's.
add_compile_options(-mfpmath=sse -msse2)

# The static library: every lib/*.c.
file(GLOB MVC2TOOLS_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lib/*.c)
add_library(mvc2tools STATIC ${MVC2TOOLS_SOURCES})
target_include_directories(mvc2tools PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)

# PCRE2 (10.49, in the MSYS2 mingw32 toolchain), linked statically so no libpcre2-8-0.dll is needed at run time.
# Only lib/pyre.c uses it; pyre.h hides it. The exact name libpcre2-8.a keeps find_library off the DLL import library.
get_filename_component(MVC2_COMPILER_DIR ${CMAKE_C_COMPILER} DIRECTORY)
find_path(PCRE2_INCLUDE_DIR pcre2.h HINTS ${MVC2_COMPILER_DIR}/../include)
find_library(PCRE2_LIBRARY NAMES libpcre2-8.a HINTS ${MVC2_COMPILER_DIR}/../lib)
if(NOT PCRE2_INCLUDE_DIR OR NOT PCRE2_LIBRARY)
  message(FATAL_ERROR "PCRE2 (pcre2.h and libpcre2-8.a) not found next to ${CMAKE_C_COMPILER}")
endif()
target_include_directories(mvc2tools SYSTEM PRIVATE ${PCRE2_INCLUDE_DIR})
target_compile_definitions(mvc2tools PUBLIC PCRE2_STATIC PCRE2_CODE_UNIT_WIDTH=8)
target_link_libraries(mvc2tools PUBLIC ${PCRE2_LIBRARY} bcrypt) # bcrypt: Windows CNG, the SHA-256 of lib/sha256.c
target_link_libraries(mvc2tools PUBLIC gdiplus) # gdiplus: Windows GDI+, the drawing of lib/art_gdip.c
target_link_libraries(mvc2tools PUBLIC winhttp ws2_32) # WinHTTP and Winsock: the HTTP calls and ports of lib/netplay_test.c

# One program per cmd/*.c, named after the file stem.
file(GLOB MVC2TOOLS_CMDS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmd/*.c)
foreach(cmd_src IN LISTS MVC2TOOLS_CMDS)
  get_filename_component(cmd_name ${cmd_src} NAME_WE)
  add_executable(${cmd_name} ${cmd_src})
  target_link_libraries(${cmd_name} PRIVATE mvc2tools)
endforeach()
# zlib (in the MSYS2 mingw32 toolchain), linked statically so no zlib1.dll is needed at run time. Only
# cmd/gen_unifont.c uses it (it reads Unifont's .hex.gz); the exact name libz.a keeps find_library off the DLL import
# library.
find_library(ZLIB_STATIC_LIBRARY NAMES libz.a HINTS ${MVC2_COMPILER_DIR}/../lib)
if(NOT ZLIB_STATIC_LIBRARY)
  message(FATAL_ERROR "zlib not found next to ${CMAKE_C_COMPILER}: pacman -S mingw-w64-i686-zlib")
endif()
target_link_libraries(gen_unifont PRIVATE ${ZLIB_STATIC_LIBRARY})
# GNU libunistring (in the MSYS2 mingw32 toolchain), linked statically: cmd/gen_unifont.c takes its upper case and NFD
# from it, so the table follows libunistring's Unicode version. IN_LIBUNISTRING keeps the headers from declaring its
# data (uninorm_nfd) as imported from a DLL.
find_library(UNISTRING_STATIC_LIBRARY NAMES libunistring.a HINTS ${MVC2_COMPILER_DIR}/../lib)
if(NOT UNISTRING_STATIC_LIBRARY)
  message(FATAL_ERROR "libunistring not found next to ${CMAKE_C_COMPILER}: pacman -S mingw-w64-i686-libunistring")
endif()
target_compile_definitions(gen_unifont PRIVATE IN_LIBUNISTRING)
target_link_libraries(gen_unifont PRIVATE ${UNISTRING_STATIC_LIBRARY})

# The test runner: tests/runner.c plus every tests/test_*.c.
file(GLOB MVC2TOOLS_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.c)
list(SORT MVC2TOOLS_TESTS)
set(SUITE_LINES "")
foreach(test_src IN LISTS MVC2TOOLS_TESTS)
  get_filename_component(test_file ${test_src} NAME_WE)
  string(REGEX REPLACE "^test_" "" suite_name ${test_file})
  string(APPEND SUITE_LINES "SUITE(${suite_name})\n")
endforeach()
# Write test_suites.inc only when its text changes, so the runner is not rebuilt for nothing.
set(SUITES_INC ${CMAKE_CURRENT_BINARY_DIR}/test_suites.inc)
set(SUITES_OLD "")
if(EXISTS ${SUITES_INC})
  file(READ ${SUITES_INC} SUITES_OLD)
endif()
if(NOT "${SUITES_OLD}" STREQUAL "${SUITE_LINES}")
  file(WRITE ${SUITES_INC} "${SUITE_LINES}")
endif()

get_filename_component(MVC2_REPO_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
add_executable(tools_c_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/runner.c ${MVC2TOOLS_TESTS})
target_include_directories(tools_c_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(tools_c_tests PRIVATE MVC2_REPO_ROOT="${MVC2_REPO_ROOT_DIR}"
  MVC2_TEST_TMP="${CMAKE_CURRENT_BINARY_DIR}/test_tmp")
target_link_libraries(tools_c_tests PRIVATE mvc2tools)
target_link_options(tools_c_tests PRIVATE -Wl,--large-address-aware) # the page suites pass 2 GB: a 32-bit process gets 4 GB with this flag

enable_testing()
add_test(NAME tools_c_tests COMMAND tools_c_tests)
