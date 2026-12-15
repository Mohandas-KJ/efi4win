cmake_minimum_required(VERSION 3.21)

project(efi4win
    VERSION 0.1.0
    DESCRIPTION "Lightweight native Windows UEFI boot management utility"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(efi4win
    src/main.c
    src/cli.c
    src/cli.h
    src/boot_manager.c
    src/boot_manager.h
    src/firmware_win32.c
    src/firmware_win32.h
    src/efi_parser.c
    src/efi_parser.h
)

target_include_directories(efi4win PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(efi4win PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    NTDDI_VERSION=0x0A000000
)

if(MSVC)
    target_compile_definitions(efi4win PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(efi4win PRIVATE /W4 /utf-8)
else()
    target_compile_options(efi4win PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    target_link_libraries(efi4win PRIVATE kernel32 advapi32)
endif()

enable_testing()

add_executable(test_efi_parser
    tests/test_efi_parser.c
    src/efi_parser.c
    src/efi_parser.h
)

target_include_directories(test_efi_parser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_definitions(test_efi_parser PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(test_efi_parser PRIVATE /W4 /utf-8)
else()
    target_compile_options(test_efi_parser PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME efi_parser_tests COMMAND test_efi_parser)
