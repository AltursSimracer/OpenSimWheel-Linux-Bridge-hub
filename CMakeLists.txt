cmake_minimum_required(VERSION 3.20)
project(OpenSimWheelBridge VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Abilita ASan e UBSan su GCC/Clang" OFF)

find_package(Threads REQUIRED)

add_library(telemetry_core
    src/adapters/udp_parser.cpp
    src/adapters/udp_source.cpp
    src/adapters/proton_shm_parser.cpp
    src/adapters/multi_port_udp_source.cpp
    src/core/bridge_engine.cpp
    src/core/composite_output.cpp
    src/core/ini_config.cpp
    src/device/pxn/pxn_gt_one_protocol.cpp
    src/device/pxn/pxn_hid_device.cpp
    src/device/wheels/multi_wheel_protocol.cpp
    src/device/wheels/multi_wheel_hid_device.cpp
    src/device/network/f1_udp_protocol.cpp
    src/device/network/f1_udp_output.cpp
    src/web/http_server.cpp
)
target_include_directories(telemetry_core PUBLIC include)
target_link_libraries(telemetry_core PUBLIC Threads::Threads)

if(WIN32)
    target_link_libraries(telemetry_core PUBLIC ws2_32 hid setupapi)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(telemetry_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
    if(ENABLE_SANITIZERS)
        target_compile_options(telemetry_core PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(telemetry_core PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_executable(osw_bridge src/main.cpp)
target_link_libraries(osw_bridge PRIVATE telemetry_core)

include(FetchContent)
set(GTEST_HOST "https://github.com")
set(GTEST_PATH "google/googletest/archive/refs/tags/v1.15.2.zip")
FetchContent_Declare(
  googletest
  URL "${GTEST_HOST}/${GTEST_PATH}"
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()

add_executable(telemetry_tests
    tests/test_udp_parser.cpp
    tests/test_udp_source.cpp
    tests/test_bridge_engine.cpp
    tests/test_pxn_protocol.cpp
    tests/test_multi_wheel.cpp
    tests/test_f1_udp_and_router.cpp
    tests/test_proton_shm.cpp
    tests/test_ini_config.cpp
    tests/test_http_server.cpp
)
target_link_libraries(telemetry_tests PRIVATE telemetry_core GTest::gtest_main)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND ENABLE_SANITIZERS)
    target_compile_options(telemetry_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(telemetry_tests PRIVATE -fsanitize=address,undefined)
endif()

include(GoogleTest)
gtest_discover_tests(telemetry_tests)
