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

function(ngin_ecs_expect_compile_failure case_name source_file expected_pattern)
  set(_compile_directory
      "${CMAKE_CURRENT_BINARY_DIR}/compile-fail/${case_name}")
  try_compile(
    _compiled
    "${_compile_directory}"
    "${CMAKE_CURRENT_SOURCE_DIR}/compile-fail/${source_file}"
    CMAKE_FLAGS
      "-DCMAKE_CXX_STANDARD=23"
      "-DCMAKE_CXX_STANDARD_REQUIRED=ON"
      "-DCMAKE_CXX_EXTENSIONS=OFF"
      "-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY"
      "-DINCLUDE_DIRECTORIES=${_ecs_root_dir}/include;${_ecs_root_dir}/../NGIN.Base/include"
    OUTPUT_VARIABLE _compile_output
  )
  if(_compiled)
    message(FATAL_ERROR
      "ECS compile-fail contract '${case_name}' unexpectedly compiled:\n"
      "${_compile_output}")
  endif()
  if(_compile_output MATCHES
     "No such file or directory|file not found|cannot open include file")
    message(FATAL_ERROR
      "ECS compile-fail contract '${case_name}' failed before reaching its "
      "intended diagnostic:\n${_compile_output}")
  endif()
  if(NOT _compile_output MATCHES "${expected_pattern}")
    message(FATAL_ERROR
      "ECS compile-fail contract '${case_name}' did not emit the expected "
      "diagnostic '${expected_pattern}':\n${_compile_output}")
  endif()
endfunction()

ngin_ecs_expect_compile_failure(
  DuplicateSpawn
  DuplicateSpawn.cpp
  "cannot contain duplicate component types")
ngin_ecs_expect_compile_failure(
  InvalidComponent
  InvalidComponent.cpp
  "must be bitwise relocatable")
ngin_ecs_expect_compile_failure(
  ThrowingDestructor
  ThrowingDestructor.cpp
  "component destructors must be noexcept")
ngin_ecs_expect_compile_failure(
  QueryConflict
  QueryConflict.cpp
  "duplicate or contradictory terms")
ngin_ecs_expect_compile_failure(
  UndeclaredQueryAccess
  UndeclaredQueryAccess.cpp
  "constraint|Constraint|no matching")
ngin_ecs_expect_compile_failure(
  ReadOnlyWrite
  ReadOnlyWrite.cpp
  "read-only|const|assign")
ngin_ecs_expect_compile_failure(
  AmbiguousEach
  AmbiguousEach.cpp
  "Schedule::Each requires a non-generic callable")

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
  ECS/RandomizedWorldTests.cpp
  ECS/ScheduleTests.cpp
  ECS/SimulationTests.cpp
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

add_executable(ECS_FocusedHeadersConsumer consumer/focused_headers.cpp)
target_link_libraries(ECS_FocusedHeadersConsumer PRIVATE NGIN::ECS)
target_compile_features(ECS_FocusedHeadersConsumer PRIVATE cxx_std_23)
ngin_ecs_enable_warnings(ECS_FocusedHeadersConsumer)
set_target_properties(ECS_FocusedHeadersConsumer PROPERTIES
  CXX_EXTENSIONS OFF
  FOLDER "Tests"
)
add_test(NAME ECS.Package.FocusedHeaders COMMAND ECS_FocusedHeadersConsumer)

add_test(
  NAME ECS.Package.InstalledConsumer
  COMMAND
    ${CMAKE_COMMAND}
    "-DECS_BUILD_DIR=${CMAKE_BINARY_DIR}"
    "-DECS_SOURCE_DIR=${_ecs_root_dir}"
    "-DECS_TEST_ROOT=${CMAKE_BINARY_DIR}/installed-consumer-test"
    "-DECS_GENERATOR=${CMAKE_GENERATOR}"
    "-DECS_BUILD_CONFIG=$<CONFIG>"
    "-DECS_BASE_PACKAGE_DIR=${NGINBase_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyInstalledPackage.cmake"
)

add_test(
  NAME ECS.Package.AddSubdirectoryConsumer
  COMMAND
    ${CMAKE_COMMAND}
    "-DECS_SOURCE_DIR=${_ecs_root_dir}"
    "-DECS_TEST_ROOT=${CMAKE_BINARY_DIR}/add-subdirectory-consumer-test"
    "-DECS_GENERATOR=${CMAKE_GENERATOR}"
    "-DECS_BUILD_CONFIG=$<CONFIG>"
    "-DECS_BASE_PACKAGE_DIR=${NGINBase_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyAddSubdirectory.cmake"
)
