cmake_minimum_required(VERSION 3.20)
project(NGINECSConsumer LANGUAGES CXX)

if(NOT DEFINED NGIN_ECS_REQUESTED_VERSION)
  set(NGIN_ECS_REQUESTED_VERSION 0.4)
endif()
find_package(NGINECS ${NGIN_ECS_REQUESTED_VERSION} CONFIG REQUIRED)

add_executable(NGINECSConsumer main.cpp)
target_link_libraries(NGINECSConsumer PRIVATE NGIN::ECS)
target_compile_features(NGINECSConsumer PRIVATE cxx_std_23)
set_target_properties(NGINECSConsumer PROPERTIES CXX_EXTENSIONS OFF)

add_executable(NGINECSFocusedHeadersConsumer focused_headers.cpp)
target_link_libraries(NGINECSFocusedHeadersConsumer PRIVATE NGIN::ECS)
target_compile_features(NGINECSFocusedHeadersConsumer PRIVATE cxx_std_23)
set_target_properties(NGINECSFocusedHeadersConsumer PROPERTIES CXX_EXTENSIONS OFF)
