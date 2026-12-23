# The plain-std networking library, its tests and the fakepeer tool: shared by the Windows build (CMakeLists.txt,
# deps from vcpkg) and the host build (host/CMakeLists.txt, deps fetched), which pass in their own targets.

set(FO4VRMP_NET_SOURCES
  "${ROOT_DIR}/src/net/Protocol.cpp"
  "${ROOT_DIR}/src/net/PoseBuffer.cpp"
  "${ROOT_DIR}/src/net/Session.cpp"
  "${ROOT_DIR}/src/net/FakePeerScript.cpp"
  "${ROOT_DIR}/src/net/ArmIK.cpp"
  "${ROOT_DIR}/src/net/SharedHealth.cpp"
  "${ROOT_DIR}/src/net/XpMeter.cpp"
)

set(FO4VRMP_NET_TEST_SOURCES
  "${ROOT_DIR}/tests/net/MathTypesTests.cpp"
  "${ROOT_DIR}/tests/net/ProtocolTests.cpp"
  "${ROOT_DIR}/tests/net/PoseBufferTests.cpp"
  "${ROOT_DIR}/tests/net/SessionTests.cpp"
  "${ROOT_DIR}/tests/net/FakePeerScriptTests.cpp"
  "${ROOT_DIR}/tests/net/ArmIKTests.cpp"
  "${ROOT_DIR}/tests/net/SharedHealthTests.cpp"
  "${ROOT_DIR}/tests/net/EchoGuardTests.cpp"
  "${ROOT_DIR}/tests/net/XpMeterTests.cpp"
)

# ENet 1.3.18 from its repository, as the `enet` target. Needs include(FetchContent).
macro(fo4vrmp_fetch_enet)
  FetchContent_Declare(enet GIT_REPOSITORY https://github.com/lsalzman/enet.git GIT_TAG v1.3.18 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(enet)
  target_include_directories(enet PUBLIC "${enet_SOURCE_DIR}/include")
  # ENet's own warnings (old Winsock calls, mixed enums) are not ours to fix
  if(MSVC)
    target_compile_options(enet PRIVATE /w)
  endif()
endmacro()

function(fo4vrmp_add_net_library NAME ENET_TARGET)
  add_library(${NAME} STATIC ${FO4VRMP_NET_SOURCES})
  target_compile_features(${NAME} PUBLIC cxx_std_23)
  target_include_directories(${NAME} PUBLIC "${ROOT_DIR}/src")
  target_link_libraries(${NAME} PUBLIC ${ENET_TARGET})
  if(WIN32)
    # ENet's header brings in windows.h: keep its min/max macros away from std::min/std::max
    target_compile_definitions(${NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(${NAME} PUBLIC ws2_32 winmm)
  endif()
endfunction()

function(fo4vrmp_add_net_tests NAME NET_TARGET CATCH_TARGET)
  add_executable(${NAME} ${FO4VRMP_NET_TEST_SOURCES})
  target_link_libraries(${NAME} PRIVATE ${NET_TARGET} ${CATCH_TARGET})
endfunction()

function(fo4vrmp_add_fakepeer NAME NET_TARGET)
  add_executable(${NAME} "${ROOT_DIR}/tools/fakepeer/main.cpp")
  target_link_libraries(${NAME} PRIVATE ${NET_TARGET})
endfunction()
