cmake_minimum_required(VERSION 3.16)
project(NGINECSTests LANGUAGES CXX)

set(_ecs_root_dir "${NGIN_ECS_ROOT_DIR}")
if(NOT _ecs_root_dir)
  get_filename_component(_ecs_root_dir "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
endif()

include(CTest)

if(NOT TARGET Catch2::Catch2WithMain)
  find_package(Catch2 3 CONFIG QUIET)
endif()

if(NOT TARGET Catch2::Catch2WithMain)
  include("${_ecs_root_dir}/cmake/CPM.cmake")
  set(CPM_SOURCE_CACHE "${PROJECT_BINARY_DIR}/cpm-cache" CACHE PATH "CPM cache")

  CPMAddPackage(
    NAME Catch2
    VERSION 3.5.3
    GITHUB_REPOSITORY catchorg/Catch2
    OPTIONS
      "CATCH_ENABLE_COVERAGE OFF"
      "CATCH_ENABLE_WERROR OFF"
      "CATCH_INSTALL_DOCS OFF"
      "CATCH_INSTALL_EXTRAS OFF"
  )
endif()

if(NOT TARGET Catch2::Catch2WithMain)
  message(FATAL_ERROR "Catch2::Catch2WithMain was not found or created")
endif()

if(TARGET Catch2)
  get_target_property(_catch2_is_imported Catch2 IMPORTED)
  if(NOT _catch2_is_imported)
    target_compile_features(Catch2 PRIVATE cxx_std_17)
  endif()
endif()

if(Catch2_SOURCE_DIR)
  list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
endif()
if(Catch2_DIR)
  list(APPEND CMAKE_MODULE_PATH "${Catch2_DIR}")
endif()
include(Catch)

add_library(ngin_ecs_test_config INTERFACE)
target_link_libraries(ngin_ecs_test_config INTERFACE NGIN::ECS)
target_compile_features(ngin_ecs_test_config INTERFACE cxx_std_23)

set(ECS_TEST_SOURCES
  ECS/ArchetypeTests.cpp
  ECS/BasicTests.cpp
  ECS/ChangeDetectionTests.cpp
  ECS/CommandsTests.cpp
  ECS/EntityTests.cpp
  ECS/LifecycleTests.cpp
  ECS/QueryBasicTests.cpp
  ECS/SchedulerTests.cpp
  ECS/TypeRegistryTests.cpp
  ECS/WorldSpawnSoATests.cpp
)

foreach(test_src IN LISTS ECS_TEST_SOURCES)
  get_filename_component(test_name "${test_src}" NAME_WE)
  set(exe_name "ECS_${test_name}")
  add_executable(${exe_name} "${test_src}")
  target_link_libraries(${exe_name} PRIVATE Catch2::Catch2WithMain ngin_ecs_test_config)
  set_target_properties(${exe_name} PROPERTIES FOLDER "Tests")
  source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES "${test_src}")
  catch_discover_tests(${exe_name}
    TEST_PREFIX "ECS.${test_name}."
    WORKING_DIRECTORY $<TARGET_FILE_DIR:${exe_name}>)
endforeach()
