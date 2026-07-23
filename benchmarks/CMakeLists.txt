cmake_minimum_required(VERSION 3.20)
project(NGINECSBenchmarks LANGUAGES CXX)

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
