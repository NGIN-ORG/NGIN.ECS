cmake_minimum_required(VERSION 3.20)
project(NGINECSAddSubdirectoryConsumer LANGUAGES CXX)

if(NOT DEFINED ECS_SOURCE_DIR)
  message(FATAL_ERROR "ECS_SOURCE_DIR is required.")
endif()

set(NGIN_ECS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NGIN_ECS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(NGIN_ECS_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
add_subdirectory("${ECS_SOURCE_DIR}" ngin-ecs)

add_executable(NGINECSAddSubdirectoryConsumer ../consumer/main.cpp)
target_link_libraries(NGINECSAddSubdirectoryConsumer PRIVATE NGIN::ECS)
target_compile_features(NGINECSAddSubdirectoryConsumer PRIVATE cxx_std_23)
set_target_properties(NGINECSAddSubdirectoryConsumer PROPERTIES CXX_EXTENSIONS OFF)
