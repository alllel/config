cmake_minimum_required(VERSION 4.0)

project(config VERSION 0.4.2 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

set(CONFIG_WITH_YAML "AUTO" CACHE STRING "Enable YAML support via yaml-cpp (AUTO, ON, OFF)")
set_property(CACHE CONFIG_WITH_YAML PROPERTY STRINGS AUTO ON OFF)

set(CONFIG_WITH_LIBCONFIG "AUTO" CACHE STRING "Enable libconfig support via libconfig++ (AUTO, ON, OFF)")
set_property(CACHE CONFIG_WITH_LIBCONFIG PROPERTY STRINGS AUTO ON OFF)

set(CONFIG_WITH_TOML "AUTO" CACHE STRING "Enable TOML support via toml++ (AUTO, ON, OFF)")
set_property(CACHE CONFIG_WITH_TOML PROPERTY STRINGS AUTO ON OFF)

find_package(PkgConfig QUIET)

macro(config_resolve_backend name option_var pkg_name out_enabled out_target)
    set(_mode "${${option_var}}")
    string(TOUPPER "${_mode}" _mode)

    set(${out_enabled} 0)
    set(${out_target} "")

    if (_mode STREQUAL "OFF" OR _mode STREQUAL "FALSE" OR _mode STREQUAL "0")
        # Explicitly disabled.
    elseif (_mode STREQUAL "ON" OR _mode STREQUAL "TRUE" OR _mode STREQUAL "1")
        if (NOT PkgConfig_FOUND)
            message(FATAL_ERROR "PkgConfig is required to locate ${pkg_name} when ${option_var}=ON")
        endif()
        pkg_check_modules(CONFIG_${name} REQUIRED IMPORTED_TARGET GLOBAL ${pkg_name})
        set(${out_enabled} 1)
        set(${out_target} "PkgConfig::CONFIG_${name}")
    elseif (_mode STREQUAL "AUTO")
        if (PkgConfig_FOUND)
            pkg_check_modules(CONFIG_${name} QUIET IMPORTED_TARGET GLOBAL ${pkg_name})
            if (CONFIG_${name}_FOUND)
                set(${out_enabled} 1)
                set(${out_target} "PkgConfig::CONFIG_${name}")
            endif()
        endif()
    else()
        message(FATAL_ERROR "Invalid value '${${option_var}}' for ${option_var}; expected AUTO, ON, or OFF")
    endif()
endmacro()

config_resolve_backend(YAML_CPP CONFIG_WITH_YAML yaml-cpp CONFIG_HAS_YAML CONFIG_YAML_TARGET)
config_resolve_backend(LIBCONFIGPP CONFIG_WITH_LIBCONFIG libconfig++ CONFIG_HAS_LIBCONFIG CONFIG_LIBCONFIG_TARGET)
config_resolve_backend(TOMLPLUSPLUS CONFIG_WITH_TOML tomlplusplus CONFIG_HAS_TOML CONFIG_TOML_TARGET)

if (NOT CONFIG_HAS_YAML AND NOT CONFIG_HAS_LIBCONFIG AND NOT CONFIG_HAS_TOML)
    message(FATAL_ERROR
        "At least one configuration backend must be enabled "
        "(install yaml-cpp, libconfig++, or tomlplusplus, and ensure at least one of "
        "CONFIG_WITH_YAML / CONFIG_WITH_LIBCONFIG / CONFIG_WITH_TOML is enabled).")
endif()

message(STATUS "config backends: YAML=${CONFIG_HAS_YAML}, libconfig=${CONFIG_HAS_LIBCONFIG}, TOML=${CONFIG_HAS_TOML}")

set(CONFIG_SOURCES
    src/value.cpp
    src/io.cpp
)

set(CONFIG_LINK_LIBS "")

if (CONFIG_HAS_YAML)
    list(APPEND CONFIG_SOURCES src/yaml_io.cpp)
    list(APPEND CONFIG_LINK_LIBS ${CONFIG_YAML_TARGET})
endif()

if (CONFIG_HAS_LIBCONFIG)
    list(APPEND CONFIG_SOURCES src/libconfig_io.cpp)
    list(APPEND CONFIG_LINK_LIBS ${CONFIG_LIBCONFIG_TARGET})
endif()

if (CONFIG_HAS_TOML)
    list(APPEND CONFIG_SOURCES src/toml_io.cpp)
    list(APPEND CONFIG_LINK_LIBS ${CONFIG_TOML_TARGET})
endif()

add_library(config_cpp ${CONFIG_SOURCES})
add_library(config::config ALIAS config_cpp)

target_compile_features(config_cpp PUBLIC cxx_std_23)
set_target_properties(config_cpp PROPERTIES
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)

target_compile_definitions(config_cpp
    PUBLIC
        CONFIG_HAS_YAML=${CONFIG_HAS_YAML}
        CONFIG_HAS_LIBCONFIG=${CONFIG_HAS_LIBCONFIG}
        CONFIG_HAS_TOML=${CONFIG_HAS_TOML}
)

target_include_directories(config_cpp
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

if (CONFIG_LINK_LIBS)
    target_link_libraries(config_cpp PRIVATE ${CONFIG_LINK_LIBS})
endif()

if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(config_cpp PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(CONFIG_BUILD_TOOLS "Build CLI utilities" ${PROJECT_IS_TOP_LEVEL})
option(CONFIG_BUILD_TESTS "Build unit tests for config library" ${PROJECT_IS_TOP_LEVEL})
option(CONFIG_BUILD_PYTHON "Build Python module (config_cpp) via pybind11" ${PROJECT_IS_TOP_LEVEL})

if (CONFIG_BUILD_TOOLS)
    include(FetchContent)
    FetchContent_Declare(
        argy
        GIT_REPOSITORY https://github.com/mshenoda/argy.git
        GIT_TAG        v0.6.0
        GIT_SHALLOW    TRUE
        SYSTEM
    )
    FetchContent_MakeAvailable(argy)

    add_executable(config_convert tools/config_convert.cpp)
    target_link_libraries(config_convert PRIVATE config::config argy)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_convert PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if (CONFIG_BUILD_PYTHON)
    include(FetchContent)
    set(PYBIND11_FINDPYTHON ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        pybind11
        GIT_REPOSITORY https://github.com/pybind/pybind11.git
        GIT_TAG        v3.1.0
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(pybind11)

    pybind11_add_module(config_python MODULE python/bindings.cpp)
    set_target_properties(config_python PROPERTIES
        OUTPUT_NAME config_cpp
        CXX_EXTENSIONS OFF
    )
    target_link_libraries(config_python PRIVATE config::config)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_python PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if (CONFIG_BUILD_TESTS)
    enable_testing()

    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.18.0
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(googletest)

    include(GoogleTest)

    add_executable(config_tests
        tests/value_tests.cpp
        tests/format_io_tests.cpp
        tests/auto_io_tests.cpp
        tests/serialization_tests.cpp
    )
    target_link_libraries(config_tests PRIVATE config::config GTest::gtest_main)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    gtest_discover_tests(config_tests)

    add_executable(config_tests_no_boost
        tests/serialization_tests.cpp
    )
    target_link_libraries(config_tests_no_boost PRIVATE config::config GTest::gtest_main)
    target_compile_definitions(config_tests_no_boost PRIVATE CONFIG_DISABLE_BOOST_NVP)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_tests_no_boost PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    gtest_discover_tests(config_tests_no_boost TEST_PREFIX "NoBoost.")

    if (CONFIG_BUILD_PYTHON)
        add_test(
            NAME python_bindings_tests
            COMMAND Python::Interpreter -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_python_module.py" -v
        )
        set_tests_properties(python_bindings_tests PROPERTIES
            ENVIRONMENT "PYTHONPATH=$<TARGET_FILE_DIR:config_python>"
        )
    endif()
endif()
