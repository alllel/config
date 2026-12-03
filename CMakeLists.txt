cmake_minimum_required(VERSION 3.25)

project(config VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(YAML_CPP REQUIRED IMPORTED_TARGET yaml-cpp)
pkg_check_modules(LIBCONFIGPP REQUIRED IMPORTED_TARGET libconfig++)
pkg_check_modules(TOMLPLUSPLUS REQUIRED IMPORTED_TARGET tomlplusplus)

add_library(config
    src/value.cpp
    src/yaml_io.cpp
    src/libconfig_io.cpp
    src/toml_io.cpp
    src/io.cpp
)

add_library(config::config ALIAS config)

target_compile_features(config PUBLIC cxx_std_23)

target_include_directories(config
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(config
    PRIVATE
        PkgConfig::YAML_CPP
        PkgConfig::LIBCONFIGPP
        PkgConfig::TOMLPLUSPLUS
)

if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(config PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(CONFIG_BUILD_TOOLS "Build CLI utilities" ON)
option(CONFIG_BUILD_TESTS "Build unit tests for config library" ON)

if (CONFIG_BUILD_TOOLS)
    add_executable(config_convert tools/config_convert.cpp)
    target_link_libraries(config_convert PRIVATE config::config)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_convert PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if (CONFIG_BUILD_TESTS)
    enable_testing()

    add_executable(config_tests tests/config_tests.cpp)
    target_link_libraries(config_tests PRIVATE config::config)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(config_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    add_test(NAME config_tests COMMAND config_tests)
endif()
