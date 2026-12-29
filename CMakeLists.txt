cmake_minimum_required(VERSION 3.21)
project(hxlite LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic -pedantic-errors)
endif()
include(CTest)

option(HXL_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(HXL_SANITIZE)
    set(HXL_SANITIZER_FLAGS -fsanitize=address,undefined -fno-sanitize-recover=all
                            -fno-omit-frame-pointer)
    add_compile_options(${HXL_SANITIZER_FLAGS})
    add_link_options(-fsanitize=address,undefined)
endif()

# The standard library is written in Haxe and embedded as byte arrays by a small C tool.
file(GLOB_RECURSE HXL_STD RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/src/std CONFIGURE_DEPENDS src/std/*.hx)
list(SORT HXL_STD)
list(TRANSFORM HXL_STD PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/src/std/ OUTPUT_VARIABLE HXL_STD_PATHS)
add_executable(hxl_embed src/embed.c)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/std_files.inc
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/gen
    COMMAND hxl_embed ${CMAKE_CURRENT_BINARY_DIR}/gen/std_files.inc ${CMAKE_CURRENT_SOURCE_DIR}/src/std ${HXL_STD}
    DEPENDS hxl_embed ${HXL_STD_PATHS}
    VERBATIM)

add_library(libhxl STATIC
    src/common.c src/lexer.c src/parser.c
    src/types.c src/typeload.c src/access.c src/ops.c src/typer.c src/match.c src/flow.c src/nullsafe.c src/warn.c src/check.c src/natives_io.c src/regex.c src/unicode.c src/files.c src/os.c src/threads.c src/generic.c src/macro.c src/unquote.c src/context.c src/rtti.c
    src/code.c src/cross.c src/split.c src/verify.c src/vm.c src/natives.c src/stdlib.c src/host.c src/reload.c src/api.c
    ${CMAKE_CURRENT_BINARY_DIR}/gen/std_files.inc)
set_target_properties(libhxl PROPERTIES OUTPUT_NAME hxl)
add_library(hxlite::hxl ALIAS libhxl)
target_include_directories(libhxl PUBLIC include PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(libhxl PUBLIC m Threads::Threads)
endif()
# where the interpreter loop happens to start changes its speed by up to a third
include(CheckCCompilerFlag)
check_c_compiler_flag(-falign-functions=64 HXL_ALIGN_FUNCTIONS)
if(HXL_ALIGN_FUNCTIONS)
    target_compile_options(libhxl PRIVATE $<$<NOT:$<CONFIG:Debug>>:-falign-functions=64>)
endif()

# The CLI reads installed haxelib metadata with the same VM and JSON library.
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/cli_files.inc
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/gen
    COMMAND hxl_embed ${CMAKE_CURRENT_BINARY_DIR}/gen/cli_files.inc ${CMAKE_CURRENT_SOURCE_DIR}/cli LibraryPaths.hx
    DEPENDS hxl_embed cli/LibraryPaths.hx
    VERBATIM)
add_executable(hxl cli/main.c cli/hxml.c ${CMAKE_CURRENT_BINARY_DIR}/gen/cli_files.inc)
target_include_directories(hxl PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(hxl PRIVATE libhxl)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
