cmake_minimum_required(VERSION 3.20)
project(NGINECSBenchmarks LANGUAGES CXX)

if(NGIN_ECS_BUILD_BENCHMARKS)
  add_executable(ECSFrameBenchmarks FrameBenchmarks.cpp)
  target_link_libraries(ECSFrameBenchmarks PRIVATE NGIN::ECS)
  target_compile_features(ECSFrameBenchmarks PRIVATE cxx_std_23)
  ngin_ecs_enable_warnings(ECSFrameBenchmarks)
  set_target_properties(ECSFrameBenchmarks PROPERTIES CXX_EXTENSIONS OFF)

  add_executable(ECSBenchmarks Benchmarks.cpp)
  target_link_libraries(ECSBenchmarks PRIVATE NGIN::ECS)
  target_compile_features(ECSBenchmarks PRIVATE cxx_std_23)
  ngin_ecs_enable_warnings(ECSBenchmarks)
  set_target_properties(ECSBenchmarks PROPERTIES CXX_EXTENSIONS OFF)

  if(BUILD_TESTING AND NGIN_ECS_ENFORCE_BENCHMARK_BASELINE)
    add_test(
      NAME ECS.Benchmark.RegressionGate
      COMMAND
        ${CMAKE_COMMAND}
        "-DECS_BENCHMARK=$<TARGET_FILE:ECSBenchmarks>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckRegression.cmake"
    )
  endif()
endif()

if(NGIN_ECS_BUILD_COMPARISON_BENCHMARKS)
  include(FetchContent)

  # Comparison-only dependency. EnTT is not linked by NGIN.ECS and is not part
  # of the installed package contract.
  FetchContent_Declare(
    ngin_ecs_benchmark_entt
    GIT_REPOSITORY https://github.com/skypjack/entt.git
    GIT_TAG b4e58bdd364ad72246c123a0c28538eab3252672
    GIT_SHALLOW FALSE
    SOURCE_SUBDIR _ngin_ecs_comparison_no_subdirectory
  )
  FetchContent_MakeAvailable(ngin_ecs_benchmark_entt)

  add_library(NGINECSBenchmarkEnTT INTERFACE)
  target_include_directories(
    NGINECSBenchmarkEnTT
    SYSTEM INTERFACE
      "${ngin_ecs_benchmark_entt_SOURCE_DIR}/src"
  )

  add_executable(ECSComparisonBenchmarks ComparisonBenchmarks.cpp)
  target_link_libraries(
    ECSComparisonBenchmarks
    PRIVATE
      NGIN::ECS
      NGINECSBenchmarkEnTT
  )
  target_compile_features(ECSComparisonBenchmarks PRIVATE cxx_std_23)
  ngin_ecs_enable_warnings(ECSComparisonBenchmarks)
  set_target_properties(
    ECSComparisonBenchmarks
    PROPERTIES
      CXX_EXTENSIONS OFF
  )
endif()
