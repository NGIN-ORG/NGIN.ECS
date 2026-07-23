# Installation And Consumption

## Installed CMake Package

Build and install `NGINBase` first, then install `NGIN.ECS`:

```sh
cmake -S path/to/NGIN.ECS -B build/ecs -DCMAKE_INSTALL_PREFIX=/opt/ngin
cmake --build build/ecs --config Release
cmake --install build/ecs --config Release
```

Point `CMAKE_PREFIX_PATH` at the prefixes containing both packages:

```cmake
cmake_minimum_required(VERSION 3.20)
project(MyGame LANGUAGES CXX)

find_package(NGINECS 0.2 CONFIG REQUIRED)

add_executable(MyGame main.cpp)
target_link_libraries(MyGame PRIVATE NGIN::ECS)
target_compile_features(MyGame PRIVATE cxx_std_23)
set_target_properties(MyGame PROPERTIES CXX_EXTENSIONS OFF)
```

`NGINECSConfig.cmake` resolves `NGINBase` and exports `NGIN::ECS`.
Version 0.2.0 accepts compatible 0.2 requests and rejects a 0.3 request.

## Add Subdirectory

```cmake
set(NGIN_ECS_BUILD_TESTS OFF CACHE BOOL "")
set(NGIN_ECS_BUILD_EXAMPLES OFF CACHE BOOL "")
set(NGIN_ECS_BUILD_BENCHMARKS OFF CACHE BOOL "")
add_subdirectory(path/to/NGIN.ECS)

target_link_libraries(MyGame PRIVATE NGIN::ECS)
```

If `NGIN::Base` does not already exist, ECS first tries an installed
`NGINBase` package and then its sibling `NGIN.Base` source tree.

## NGIN Project

The workspace needs local package sources/providers for `NGIN.Base` and
`NGIN.ECS`. A product consumes ECS in its product section:

```xml
<Application>
  <Uses>
    <Package Name="NGIN.ECS"
             Version=">=0.2.0 &lt;0.3.0"
             Scope="Target" />
  </Uses>
  <Build>
    <Sources Path="src/**.cpp" />
  </Build>
</Application>
```

The package exports the same static `NGIN::ECS` target and depends only on
`NGIN.Base`. It does not pull in `NGIN.Core` or `NGIN.Reflection`.

The canonical NGIN consumer is `Examples/Hello.ECS`.
