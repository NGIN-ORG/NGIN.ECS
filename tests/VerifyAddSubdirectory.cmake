if(NOT DEFINED ECS_SOURCE_DIR OR
   NOT DEFINED ECS_TEST_ROOT OR
   NOT DEFINED ECS_GENERATOR)
  message(FATAL_ERROR
    "Add-subdirectory verification requires ECS_SOURCE_DIR, ECS_TEST_ROOT, and ECS_GENERATOR.")
endif()

if(NOT DEFINED ECS_BUILD_CONFIG OR ECS_BUILD_CONFIG STREQUAL "")
  set(ECS_BUILD_CONFIG Debug)
endif()

set(_dependency_argument)
if(DEFINED ECS_BASE_PACKAGE_DIR AND NOT ECS_BASE_PACKAGE_DIR STREQUAL "")
  set(_dependency_argument "-DNGINBase_DIR=${ECS_BASE_PACKAGE_DIR}")
endif()

file(REMOVE_RECURSE "${ECS_TEST_ROOT}")

execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    -S "${ECS_SOURCE_DIR}/tests/add-subdirectory"
    -B "${ECS_TEST_ROOT}"
    -G "${ECS_GENERATOR}"
    "-DECS_SOURCE_DIR=${ECS_SOURCE_DIR}"
    "-DCMAKE_BUILD_TYPE=${ECS_BUILD_CONFIG}"
    ${_dependency_argument}
  RESULT_VARIABLE _configure_result
  OUTPUT_VARIABLE _configure_output
  ERROR_VARIABLE _configure_error
)
if(NOT _configure_result EQUAL 0)
  message(FATAL_ERROR
    "NGIN.ECS add-subdirectory consumer configure failed:\n"
    "${_configure_output}\n${_configure_error}")
endif()

execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    --build "${ECS_TEST_ROOT}"
    --config "${ECS_BUILD_CONFIG}"
  RESULT_VARIABLE _build_result
  OUTPUT_VARIABLE _build_output
  ERROR_VARIABLE _build_error
)
if(NOT _build_result EQUAL 0)
  message(FATAL_ERROR
    "NGIN.ECS add-subdirectory consumer build failed:\n"
    "${_build_output}\n${_build_error}")
endif()

if(WIN32)
  set(_consumer "${ECS_TEST_ROOT}/NGINECSAddSubdirectoryConsumer.exe")
  if(NOT EXISTS "${_consumer}")
    set(_consumer
        "${ECS_TEST_ROOT}/${ECS_BUILD_CONFIG}/NGINECSAddSubdirectoryConsumer.exe")
  endif()
else()
  set(_consumer "${ECS_TEST_ROOT}/NGINECSAddSubdirectoryConsumer")
  if(NOT EXISTS "${_consumer}")
    set(_consumer
        "${ECS_TEST_ROOT}/${ECS_BUILD_CONFIG}/NGINECSAddSubdirectoryConsumer")
  endif()
endif()

execute_process(COMMAND "${_consumer}" RESULT_VARIABLE _run_result)
if(NOT _run_result EQUAL 0)
  message(FATAL_ERROR
    "NGIN.ECS add-subdirectory consumer returned ${_run_result}.")
endif()
