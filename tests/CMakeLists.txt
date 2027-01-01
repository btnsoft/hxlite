add_subdirectory(cases)
add_subdirectory(cli)

# Keep the existing executable paths for guard.sh and independent host checks.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

function(hxl_test group name)
    add_executable(test_${name} ${group}/${name}.c)
    target_include_directories(test_${name} PRIVATE native)
    if(group STREQUAL "native")
        target_include_directories(test_${name} PRIVATE ../src)
    endif()
    target_link_libraries(test_${name} PRIVATE libhxl)
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES LABELS ${group} TIMEOUT 60)
endfunction()

foreach(name lexer parser typer bytecode vm memory array_storage faults recovery stack os std_names
             stress safety random warnings stdlib_edges)
    hxl_test(native ${name})
endforeach()

# Public API clients only see libhxl.h and the assertion helpers.
foreach(name api packed_arrays reload reload_arrays reload_settings return_room trace_room uncaught_trace drop_reentry swap_method map_steps
             permissions process border border_values exceptions events modules encoding number_memory host_entry)
    hxl_test(api ${name})
endforeach()
if(NOT WIN32)
    hxl_test(api compile_signals)
endif()
# Bound the loop and regular-expression regressions.
set_tests_properties(vm host_entry PROPERTIES TIMEOUT 30)

add_executable(hxl_embed_smoke api/host.c)
target_link_libraries(hxl_embed_smoke PRIVATE libhxl)
add_test(NAME embed COMMAND hxl_embed_smoke)
foreach(name embed game)
    add_executable(contract_${name} api/${name}.c)
    target_link_libraries(contract_${name} PRIVATE libhxl)
    add_test(NAME contract_${name} COMMAND contract_${name})
endforeach()
set_tests_properties(embed contract_embed contract_game PROPERTIES LABELS api)

# A C++ compiler is optional. Only the client is compiled as C++.
if(NOT MSVC AND NOT CMAKE_CROSSCOMPILING)
    find_program(HXL_CXX NAMES c++ clang++ g++)
    if(HXL_CXX)
        set(client "${CMAKE_CURRENT_BINARY_DIR}/test_cpp${CMAKE_EXECUTABLE_SUFFIX}")
        # This standalone compile and link bypasses CMake's target flags.
        add_test(NAME cpp_link COMMAND ${HXL_CXX} -std=c++17 -pedantic-errors ${HXL_SANITIZER_FLAGS}
            -I${PROJECT_SOURCE_DIR}/include -I${CMAKE_CURRENT_SOURCE_DIR}/native
            -x c++ ${CMAKE_CURRENT_SOURCE_DIR}/api/permissions.c -x none $<TARGET_FILE:libhxl> -o ${client})
        set_tests_properties(cpp_link PROPERTIES FIXTURES_SETUP cpp_host LABELS api)
        add_test(NAME cpp_host COMMAND "${client}")
        set_tests_properties(cpp_host PROPERTIES FIXTURES_REQUIRED cpp_host LABELS api TIMEOUT 30)
    endif()
endif()
