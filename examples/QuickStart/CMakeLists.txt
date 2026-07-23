cmake_minimum_required(VERSION 3.20)
project(ECSQuickStart LANGUAGES CXX)

add_executable(ECSQuickStart main.cpp)
target_link_libraries(ECSQuickStart PRIVATE NGIN::ECS)
target_compile_features(ECSQuickStart PRIVATE cxx_std_23)
ngin_ecs_enable_warnings(ECSQuickStart)
set_target_properties(ECSQuickStart PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
  add_test(NAME ECS.Example.QuickStart COMMAND ECSQuickStart)
endif()

