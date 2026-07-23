cmake_minimum_required(VERSION 3.20)
project(ECSChangeDetection LANGUAGES CXX)

add_executable(ECSChangeDetection main.cpp)
target_link_libraries(ECSChangeDetection PRIVATE NGIN::ECS)
target_compile_features(ECSChangeDetection PRIVATE cxx_std_23)
ngin_ecs_enable_warnings(ECSChangeDetection)
set_target_properties(ECSChangeDetection PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
  add_test(NAME ECS.Example.ChangeDetection COMMAND ECSChangeDetection)
endif()

