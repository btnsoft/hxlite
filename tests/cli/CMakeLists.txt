# Keep the two examples runnable from the repository root.
add_test(NAME cli.hello COMMAND hxl tests/cli/hello.hxml)
add_test(NAME cli.editor COMMAND hxl check tests/cli/editor.hxml)
set_tests_properties(cli.hello cli.editor PROPERTIES LABELS cli
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 10)
set_tests_properties(cli.hello PROPERTIES PASS_REGULAR_EXPRESSION "^42[\r\n]+$")

file(GLOB suites CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${suites})
foreach(suite IN LISTS suites)
    get_filename_component(group "${suite}" NAME_WE)
    file(READ "${suite}" manifest)
    string(JSON count LENGTH "${manifest}" cases)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
        string(JSON id MEMBER "${manifest}" cases ${i})
        set(name "cli.${group}.${id}")
        add_test(NAME "${name}" COMMAND "${CMAKE_COMMAND}" "-DHXL=$<TARGET_FILE:hxl>"
            "-DSUITE=${suite}" "-DID=${id}" -P "${CMAKE_CURRENT_SOURCE_DIR}/Run.cmake")
        set_tests_properties("${name}" PROPERTIES LABELS "cli;${group}" TIMEOUT 30)
    endforeach()
endforeach()
