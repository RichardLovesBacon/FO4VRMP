# Builds the plain-std parts of the mod (src/net) and their tests, plus the fakepeer tool, on any OS with any
# compiler: no vcpkg, Visual Studio or game needed. The mod's own build is the CMakeLists.txt one folder up, on Windows.
#
#   cmake -S host -B build-host -G Ninja
#   cmake --build build-host
#   ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.24)
project(FO4VRMP_host LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")

include(FetchContent)
FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.7.1 GIT_SHALLOW ON)
FetchContent_MakeAvailable(Catch2)

include("${ROOT_DIR}/cmake/net.cmake")
fo4vrmp_fetch_enet()
# ENet computes a field's offset as &((T*)0)->field, which is harmless but trips clang's (and Zig's default Debug)
# undefined-behaviour sanitizer; the mod's own code keeps it
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(enet PRIVATE -fno-sanitize=undefined)
endif()
fo4vrmp_add_net_library(fo4vrmp_net enet)

enable_testing()
include(Catch)
fo4vrmp_add_net_tests(fo4vrmp_net_tests fo4vrmp_net Catch2::Catch2WithMain)
catch_discover_tests(fo4vrmp_net_tests)

fo4vrmp_add_fakepeer(fakepeer fo4vrmp_net)
