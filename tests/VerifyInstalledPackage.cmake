if(NOT DEFINED ECS_BUILD_DIR OR
   NOT DEFINED ECS_SOURCE_DIR OR
   NOT DEFINED ECS_TEST_ROOT)
  message(FATAL_ERROR "Installed package verification requires ECS_BUILD_DIR, ECS_SOURCE_DIR, and ECS_TEST_ROOT.")
endif()

if(NOT DEFINED ECS_BUILD_CONFIG OR ECS_BUILD_CONFIG STREQUAL "")
  set(ECS_BUILD_CONFIG Debug)
endif()

set(_prefix "${ECS_TEST_ROOT}/prefix")
set(_consumer_build "${ECS_TEST_ROOT}/consumer-build")
set(_dependency_argument)
if(DEFINED ECS_BASE_PACKAGE_DIR AND NOT ECS_BASE_PACKAGE_DIR STREQUAL "")
  set(_dependency_argument "-DNGINBase_DIR=${ECS_BASE_PACKAGE_DIR}")
endif()

file(REMOVE_RECURSE "${ECS_TEST_ROOT}")
file(MAKE_DIRECTORY "${ECS_TEST_ROOT}")

execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    --install "${ECS_BUILD_DIR}"
    --config "${ECS_BUILD_CONFIG}"
    --prefix "${_prefix}"
  RESULT_VARIABLE _install_result
  OUTPUT_VARIABLE _install_output
  ERROR_VARIABLE _install_error
)
if(NOT _install_result EQUAL 0)
  message(FATAL_ERROR "NGIN.ECS install failed:\n${_install_output}\n${_install_error}")
endif()

set(_required_install_files
  "${_prefix}/include/NGIN/ECS/ECS.hpp"
  "${_prefix}/include/NGIN/ECS/Entity.hpp"
  "${_prefix}/include/NGIN/ECS/World.hpp"
  "${_prefix}/include/NGIN/ECS/Query.hpp"
  "${_prefix}/include/NGIN/ECS/Commands.hpp"
  "${_prefix}/include/NGIN/ECS/Diagnostics.hpp"
  "${_prefix}/include/NGIN/ECS/Schedule.hpp"
  "${_prefix}/include/NGIN/ECS/Simulation.hpp"
  "${_prefix}/include/NGIN/ECS/SystemParameters.hpp"
  "${_prefix}/include/NGIN/ECS/Detail/Archetype.hpp"
  "${_prefix}/include/NGIN/ECS/Detail/WorkerPool.hpp"
  "${_prefix}/lib/cmake/NGINECS/NGINECSConfig.cmake"
  "${_prefix}/lib/cmake/NGINECS/NGINECSTargets.cmake"
)
foreach(_required_file IN LISTS _required_install_files)
  if(NOT EXISTS "${_required_file}")
    message(FATAL_ERROR "Installed ECS file is missing: ${_required_file}")
  endif()
endforeach()

file(READ "${_prefix}/lib/cmake/NGINECS/NGINECSConfig.cmake" _package_config)
if(_package_config MATCHES "NGINCore|NGINReflection")
  message(FATAL_ERROR
    "Installed ECS metadata has an undeclared Core or Reflection dependency.")
endif()

set(_install_manifest "${ECS_BUILD_DIR}/install_manifest.txt")
if(NOT EXISTS "${_install_manifest}")
  message(FATAL_ERROR "NGIN.ECS install manifest was not generated.")
endif()
file(READ "${_install_manifest}" _manifest)
foreach(_manifest_entry IN ITEMS
    "include/NGIN/ECS/ECS.hpp"
    "include/NGIN/ECS/Diagnostics.hpp"
    "include/NGIN/ECS/Detail/WorkerPool.hpp"
    "lib/cmake/NGINECS/NGINECSConfig.cmake"
    "lib/cmake/NGINECS/NGINECSTargets.cmake")
  if(NOT _manifest MATCHES "${_manifest_entry}")
    message(FATAL_ERROR
      "NGIN.ECS install manifest is missing ${_manifest_entry}.")
  endif()
endforeach()

execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    -S "${ECS_SOURCE_DIR}/tests/consumer"
    -B "${_consumer_build}"
    -G "${ECS_GENERATOR}"
    "-DCMAKE_PREFIX_PATH=${_prefix}"
    "-DCMAKE_BUILD_TYPE=${ECS_BUILD_CONFIG}"
    ${_dependency_argument}
  RESULT_VARIABLE _configure_result
  OUTPUT_VARIABLE _configure_output
  ERROR_VARIABLE _configure_error
)
if(NOT _configure_result EQUAL 0)
  message(FATAL_ERROR "NGIN.ECS installed consumer configure failed:\n${_configure_output}\n${_configure_error}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${_consumer_build}" --config "${ECS_BUILD_CONFIG}"
  RESULT_VARIABLE _build_result
  OUTPUT_VARIABLE _build_output
  ERROR_VARIABLE _build_error
)
if(NOT _build_result EQUAL 0)
  message(FATAL_ERROR "NGIN.ECS installed consumer build failed:\n${_build_output}\n${_build_error}")
endif()

if(WIN32)
  set(_consumer "${_consumer_build}/NGINECSConsumer.exe")
  if(NOT EXISTS "${_consumer}")
    set(_consumer "${_consumer_build}/${ECS_BUILD_CONFIG}/NGINECSConsumer.exe")
  endif()
else()
  set(_consumer "${_consumer_build}/NGINECSConsumer")
  if(NOT EXISTS "${_consumer}")
    set(_consumer "${_consumer_build}/${ECS_BUILD_CONFIG}/NGINECSConsumer")
  endif()
endif()

execute_process(
  COMMAND "${_consumer}"
  RESULT_VARIABLE _run_result
)
if(NOT _run_result EQUAL 0)
  message(FATAL_ERROR "NGIN.ECS installed consumer returned ${_run_result}.")
endif()

set(_incompatible_build "${ECS_TEST_ROOT}/incompatible-consumer-build")
execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    -S "${ECS_SOURCE_DIR}/tests/consumer"
    -B "${_incompatible_build}"
    -G "${ECS_GENERATOR}"
    "-DCMAKE_PREFIX_PATH=${_prefix}"
    "-DCMAKE_BUILD_TYPE=${ECS_BUILD_CONFIG}"
    "-DNGIN_ECS_REQUESTED_VERSION=0.5"
    ${_dependency_argument}
  RESULT_VARIABLE _incompatible_result
  OUTPUT_VARIABLE _incompatible_output
  ERROR_VARIABLE _incompatible_error
)
if(_incompatible_result EQUAL 0)
  message(FATAL_ERROR
    "NGIN.ECS 0.4.0 incorrectly accepted an incompatible 0.5 package request:\n"
    "${_incompatible_output}\n${_incompatible_error}")
endif()
