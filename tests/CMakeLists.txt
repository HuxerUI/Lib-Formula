cmake_minimum_required(VERSION 3.20)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(lib_formula_tests LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    if (NOT TARGET HuxerUI::huxerui AND NOT TARGET HuxerUI::huxerui_static)
        find_package(HuxerUI CONFIG REQUIRED COMPONENTS static testing HINTS "$ENV{HUXERUI_HOME}")
    endif ()
    add_subdirectory(.. lib_formula)
    enable_testing()
endif ()

if (TARGET HuxerUI::huxerui_static)
    set(FORMULA_TEST_FRAMEWORK HuxerUI::huxerui_static)
else ()
    set(FORMULA_TEST_FRAMEWORK HuxerUI::huxerui)
endif ()

if ((ANDROID OR APPLE OR EMSCRIPTEN OR WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND NOT TARGET HuxerUI::testing)
    find_package(HuxerUI CONFIG QUIET COMPONENTS static testing HINTS "${HUXERUI_HOME}" "$ENV{HUXERUI_HOME}")
endif ()

function(_formula_configure_test_target target_name)
    target_compile_features(${target_name} PRIVATE cxx_std_20)
    set_target_properties(${target_name} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(${target_name} PRIVATE
            "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W4;/permissive->"
            "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall;-Wextra;-Wpedantic>"
    )
    if (WIN32)
        target_compile_definitions(${target_name} PRIVATE NOMINMAX)
        if (FORMULA_TEST_FRAMEWORK STREQUAL "HuxerUI::huxerui" AND TARGET HuxerUI::huxerui)
            add_custom_command(TARGET ${target_name} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_RUNTIME_DLLS:${target_name}>"
                    "$<TARGET_FILE_DIR:${target_name}>"
                    COMMAND_EXPAND_LISTS
            )
        endif ()
    endif ()
    if (EMSCRIPTEN)
        target_link_options(${target_name} PRIVATE
                "-sALLOW_MEMORY_GROWTH=1"
                "-sEXPORTED_FUNCTIONS=['_main']"
                "-sMODULARIZE=1"
                "-sEXPORT_ES6=1"
        )
        set_target_properties(${target_name} PROPERTIES SUFFIX ".js")
    endif ()
endfunction()

add_executable(formula_contract_tests formula_contract_tests.cpp)
target_link_libraries(formula_contract_tests PRIVATE HuxerUI::Formula ${FORMULA_TEST_FRAMEWORK})
_formula_configure_test_target(formula_contract_tests)

if (TARGET HuxerUI::testing)
    add_executable(formula_ui_tests formula_ui_tests.cpp)
    target_link_libraries(formula_ui_tests PRIVATE HuxerUI::Formula ${FORMULA_TEST_FRAMEWORK} HuxerUI::testing)
    _formula_configure_test_target(formula_ui_tests)
    if (COMMAND huxerui_enable_codegen)
        huxerui_enable_codegen(formula_ui_tests)
    endif ()
endif ()

if (EMSCRIPTEN)
    configure_file(web_tests.html "${CMAKE_CURRENT_BINARY_DIR}/web_tests.html" COPYONLY)
    configure_file(web_runner.cjs "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs" COPYONLY)
    find_program(FORMULA_NODE_EXECUTABLE node)
    if (FORMULA_NODE_EXECUTABLE)
        add_test(NAME formula_web_contract
                COMMAND "${FORMULA_NODE_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs"
                        "${CMAKE_CURRENT_BINARY_DIR}/formula_contract_tests.js")
        if (TARGET formula_ui_tests)
            add_test(NAME formula_web_ui
                    COMMAND "${FORMULA_NODE_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/web_runner.cjs"
                            "${CMAKE_CURRENT_BINARY_DIR}/formula_ui_tests.js")
        endif ()
    endif ()
elseif (NOT ANDROID AND NOT IOS)
    add_test(NAME formula_contract COMMAND formula_contract_tests)
    if (TARGET formula_ui_tests)
        add_test(NAME formula_ui COMMAND formula_ui_tests)
    endif ()
endif ()
