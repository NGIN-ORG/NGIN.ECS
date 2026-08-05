cmake_minimum_required(VERSION 3.20)
project(NGIN.ECS VERSION 0.4.0 LANGUAGES CXX)

#-------------------------------------------------------------------------------
# Policies
#-------------------------------------------------------------------------------
cmake_policy(SET CMP0077 NEW)
include(GNUInstallDirs)

#-------------------------------------------------------------------------------
# Options
#-------------------------------------------------------------------------------
option(NGIN_ECS_BUILD_TESTS "Build NGIN.ECS tests" OFF)
option(NGIN_ECS_BUILD_EXAMPLES "Build NGIN.ECS examples" OFF)
option(NGIN_ECS_BUILD_BENCHMARKS "Build NGIN.ECS benchmarks" OFF)
option(
  NGIN_ECS_BUILD_COMPARISON_BENCHMARKS
  "Build the opt-in NGIN.ECS versus EnTT comparison benchmark"
  OFF
)
option(NGIN_ECS_STRICT_WARNINGS "Enable the repository warning level" ON)
option(
  NGIN_ECS_ENFORCE_BENCHMARK_BASELINE
  "Run the checked-in same-machine benchmark regression gate"
  OFF
)

if(PROJECT_IS_TOP_LEVEL)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

function(ngin_ecs_enable_warnings target)
  if(NOT NGIN_ECS_STRICT_WARNINGS)
    return()
  endif()

  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /w44265 /w44263)
  else()
    target_compile_options(${target} PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Wconversion
      -Wsign-conversion
      -Wshadow
      -Wdouble-promotion
    )
  endif()
endfunction()

#-------------------------------------------------------------------------------
# Locate NGIN.Base
#-------------------------------------------------------------------------------
if(NOT TARGET NGIN::Base)
  find_package(NGINBase CONFIG QUIET)
  if(NOT NGINBase_FOUND)
    set(_base_dir "${CMAKE_CURRENT_LIST_DIR}/../NGIN.Base")
    if(EXISTS "${_base_dir}/CMakeLists.txt")
      message(STATUS "NGIN.ECS: using sibling NGIN.Base from ${_base_dir}")
      set(NGIN_BASE_BUILD_TESTS OFF)
      set(NGIN_BASE_BUILD_EXAMPLES OFF)
      set(NGIN_BASE_DEVELOPMENT_MODE OFF)
      set(NGIN_BASE_BUILD_BENCHMARKS OFF)
      add_subdirectory("${_base_dir}" _ngin_base EXCLUDE_FROM_ALL)
    elseif(DEFINED NGIN_BASE_SOURCE_DIR)
      message(STATUS "NGIN.ECS: using NGIN.Base from ${NGIN_BASE_SOURCE_DIR}")
      set(NGIN_BASE_BUILD_TESTS OFF)
      set(NGIN_BASE_BUILD_EXAMPLES OFF)
      set(NGIN_BASE_DEVELOPMENT_MODE OFF)
      set(NGIN_BASE_BUILD_BENCHMARKS OFF)
      add_subdirectory("${NGIN_BASE_SOURCE_DIR}" _ngin_base EXCLUDE_FROM_ALL)
    else()
      message(FATAL_ERROR "NGIN.Base not found. Install NGINBase or set NGIN_BASE_SOURCE_DIR to the source path.")
    endif()
  endif()
endif()

#-------------------------------------------------------------------------------
# Library Definition
#-------------------------------------------------------------------------------
add_library(NGIN.ECS STATIC
  src/Entity.cpp
)
ngin_ecs_enable_warnings(NGIN.ECS)
set_target_properties(NGIN.ECS PROPERTIES
  CXX_EXTENSIONS OFF
  EXPORT_NAME ECS
)

target_compile_features(NGIN.ECS PUBLIC cxx_std_23)

target_include_directories(NGIN.ECS
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(NGIN.ECS
  PUBLIC
    NGIN::Base::Foundation
)

# Platform and export macros
target_compile_definitions(NGIN.ECS
  PUBLIC
    NGIN_ECS_STATIC=1
    $<$<STREQUAL:$<PLATFORM_ID>,Windows>:NGIN_PLATFORM=\"Windows\">
    $<$<STREQUAL:$<PLATFORM_ID>,Darwin>:NGIN_PLATFORM=\"macOS\">
    $<$<STREQUAL:$<PLATFORM_ID>,Linux>:NGIN_PLATFORM=\"Linux\">
)

add_library(NGIN::ECS ALIAS NGIN.ECS)

# Add -latomic if needed
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_link_libraries(NGIN.ECS PUBLIC atomic)
endif()

#-------------------------------------------------------------------------------
# Installation
#-------------------------------------------------------------------------------
install(
  DIRECTORY include/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(
  TARGETS NGIN.ECS
  EXPORT NGINECSTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(
  EXPORT NGINECSTargets
  FILE NGINECSTargets.cmake
  NAMESPACE NGIN::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/NGINECS
)

# Package config
include(CMakePackageConfigHelpers)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/NGINECSConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMinorVersion
)

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/NGINECSConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/NGINECSConfig.cmake"
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/NGINECS
)

install(
  FILES
    "${CMAKE_CURRENT_BINARY_DIR}/NGINECSConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/NGINECSConfigVersion.cmake"
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/NGINECS
)

#-------------------------------------------------------------------------------
# Tests
#-------------------------------------------------------------------------------
if(NGIN_ECS_BUILD_TESTS)
  include(CTest)
  enable_testing()
  add_subdirectory(tests)
endif()

#-------------------------------------------------------------------------------
# Examples
#-------------------------------------------------------------------------------
if(NGIN_ECS_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

#-------------------------------------------------------------------------------
# Benchmarks
#-------------------------------------------------------------------------------
if(NGIN_ECS_BUILD_BENCHMARKS OR NGIN_ECS_BUILD_COMPARISON_BENCHMARKS)
  add_subdirectory(benchmarks)
endif()
