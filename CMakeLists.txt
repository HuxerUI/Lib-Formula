cmake_minimum_required(VERSION 3.20)

if (CMAKE_HOST_APPLE AND (NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        AND NOT CMAKE_TOOLCHAIN_FILE AND "$ENV{CMAKE_TOOLCHAIN_FILE}" STREQUAL ""
        AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")
endif ()

project(formula VERSION 0.1.0 LANGUAGES NONE)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HUXERUI_FORMULA_EMBED_DEFAULT_FONT "Embed the default Latin Modern Math OpenType font" ON)
option(HUXERUI_FORMULA_BUILD_TESTS "Build Lib-Formula tests" OFF)

include("${CMAKE_CURRENT_SOURCE_DIR}/HuxerUIProject.cmake")
if (HUXERUI_PROJECT_PLAN_ONLY)
    return()
endif ()

file(GLOB_RECURSE LIBRARY_SOURCE_FILES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cxx"
)

huxerui_add_library(huxerui_formula
        SOURCES
            ${LIBRARY_SOURCE_FILES}
        RESOURCES
            resources
        RESOURCE_NAMESPACE
            huxerui_formula
)

add_library(HuxerUI::Formula ALIAS huxerui_formula)

if (HUXERUI_LIBRARY_GRAPH_ONLY)
    return()
endif ()

set_target_properties(huxerui_formula PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(huxerui_formula PUBLIC cxx_std_20)
target_include_directories(huxerui_formula PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>"
)
target_compile_definitions(huxerui_formula PRIVATE
        HUXERUI_FORMULA_EMBED_DEFAULT_FONT=$<BOOL:${HUXERUI_FORMULA_EMBED_DEFAULT_FONT}>
)
target_compile_options(huxerui_formula PRIVATE
        "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W4;/permissive->"
        "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall;-Wextra;-Wpedantic>"
)

if (HUXERUI_FORMULA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()
