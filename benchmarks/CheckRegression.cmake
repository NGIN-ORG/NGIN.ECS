if(NOT DEFINED ECS_BENCHMARK OR NOT EXISTS "${ECS_BENCHMARK}")
  message(FATAL_ERROR "ECS_BENCHMARK must name the built benchmark executable.")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/BaselineWindowsClangDebug.cmake")

execute_process(
  COMMAND "${ECS_BENCHMARK}"
  RESULT_VARIABLE _result
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _error
)
if(NOT _result EQUAL 0)
  message(FATAL_ERROR "ECS benchmark failed:\n${_output}\n${_error}")
endif()

function(ngin_ecs_extract scenario field output_variable)
  string(REGEX MATCH
    "\"name\":\"${scenario}\"[^\n]*\"${field}\":([0-9]+)"
    _match
    "${_output}")
  if(NOT _match)
    message(FATAL_ERROR
      "Missing ${field} for ${scenario} in benchmark output:\n${_output}")
  endif()
  set(${output_variable} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(ngin_ecs_check_limit label actual baseline percent)
  math(EXPR _limit "(${baseline} * (100 + ${percent}) + 99) / 100")
  if(actual GREATER _limit)
    message(FATAL_ERROR
      "${label} regression: ${actual} exceeds ${_limit} "
      "(baseline ${baseline}, allowance ${percent}%).")
  endif()
endfunction()

ngin_ecs_extract("ngin.spawn" "median_us" _spawn_us)
ngin_ecs_extract("ngin.commands" "median_us" _commands_us)
ngin_ecs_extract("ngin.despawn" "median_us" _despawn_us)
ngin_ecs_check_limit(
  "spawn"
  "${_spawn_us}"
  "${NGIN_ECS_BASELINE_SPAWN_US}"
  15)
ngin_ecs_check_limit(
  "commands"
  "${_commands_us}"
  "${NGIN_ECS_BASELINE_COMMANDS_US}"
  15)
ngin_ecs_check_limit(
  "despawn"
  "${_despawn_us}"
  "${NGIN_ECS_BASELINE_DESPAWN_US}"
  15)

ngin_ecs_extract("ngin.spawn" "storage_bytes" _spawn_bytes)
ngin_ecs_extract("ngin.commands" "storage_bytes" _commands_bytes)
ngin_ecs_extract("ngin.query.read" "storage_bytes" _query_bytes)
ngin_ecs_check_limit(
  "spawn storage"
  "${_spawn_bytes}"
  "${NGIN_ECS_BASELINE_THREE_COMPONENT_BYTES}"
  10)
ngin_ecs_check_limit(
  "command storage"
  "${_commands_bytes}"
  "${NGIN_ECS_BASELINE_THREE_COMPONENT_BYTES}"
  10)
ngin_ecs_check_limit(
  "query storage"
  "${_query_bytes}"
  "${NGIN_ECS_BASELINE_TWO_COMPONENT_BYTES}"
  10)

message(STATUS "NGIN.ECS benchmark regression gate passed.")
