cmake_minimum_required(VERSION 3.20)
project(OpenSimWheelBridge VERSION 1.9.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Abilita ASan e UBSan su GCC/Clang" OFF)
option(BUILD_GUI "Compila l'interfaccia grafica Dear ImGui se GLFW e OpenGL sono disponibili" ON)

find_package(Threads REQUIRED)

add_library(telemetry_core
    src/adapters/udp_parser.cpp
    src/adapters/udp_source.cpp
    src/adapters/proton_shm_parser.cpp
    src/adapters/multi_port_udp_source.cpp
    src/adapters/console_parser.cpp
    src/adapters/extra_sim_parser.cpp
    src/core/bridge_engine.cpp
    src/core/composite_output.cpp
    src/core/ini_config.cpp
    src/core/kernel_guard.cpp
    src/core/lap_and_profile.cpp
    src/device/pxn/pxn_gt_one_protocol.cpp
    src/device/pxn/pxn_hid_device.cpp
    src/device/wheels/multi_wheel_protocol.cpp
    src/device/wheels/multi_wheel_hid_device.cpp
    src/device/network/f1_udp_protocol.cpp
    src/device/network/f1_udp_output.cpp
    src/web/http_server.cpp
    src/ui/qr_generator.cpp
    src/ui/localization.cpp
)
target_include_directories(telemetry_core PUBLIC include)
target_link_libraries(telemetry_core PUBLIC Threads::Threads)

if(WIN32)
    target_link_libraries(telemetry_core PUBLIC ws2_32 hid setupapi)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(telemetry_core PRIVATE -Wall -Wextra -Wpedantic)
    if(ENABLE_SANITIZERS)
        target_compile_options(telemetry_core PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(telemetry_core PRIVATE -fsanitize=address,undefined)
    endif()
endif()

if(WIN32)
    add_executable(osw_bridge src/main.cpp resources/osw_bridge.rc)
else()
    add_executable(osw_bridge src/main.cpp)
endif()
target_link_libraries(osw_bridge PRIVATE telemetry_core)

if(BUILD_GUI)
    find_package(OpenGL QUIET)
    find_package(glfw3 QUIET)
    if(OpenGL_FOUND AND glfw3_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.cpp")
        file(GLOB IMGUI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/*.cpp")
        if(WIN32)
            add_executable(osw_hub_gui src/main_gui.cpp ${IMGUI_SOURCES} resources/osw_hub_gui.rc)
        else()
            add_executable(osw_hub_gui src/main_gui.cpp ${IMGUI_SOURCES})
        endif()
        target_include_directories(osw_hub_gui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
        target_link_libraries(osw_hub_gui PRIVATE telemetry_core glfw OpenGL::GL)
    endif()
endif()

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
    tests/test_qr_generator.cpp
    tests/test_localization_and_kernel.cpp
    tests/test_console_parser.cpp
    tests/test_extra_sim_parser.cpp
    tests/test_lap_and_profile.cpp
)
target_link_libraries(telemetry_tests PRIVATE telemetry_core GTest::gtest_main)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND ENABLE_SANITIZERS)
    target_compile_options(telemetry_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(telemetry_tests PRIVATE -fsanitize=address,undefined)
    target_compile_options(osw_bridge PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(osw_bridge PRIVATE -fsanitize=address,undefined)
    if(TARGET osw_hub_gui)
        target_compile_options(osw_hub_gui PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(osw_hub_gui PRIVATE -fsanitize=address,undefined)
    endif()
endif()

include(GoogleTest)
gtest_discover_tests(telemetry_tests)

if(BUILD_GUI AND UNIX AND NOT APPLE AND OpenGL_FOUND AND glfw3_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.cpp")
    add_executable(osw_ffb_gui
        src/ffb_control/main_ffb.cpp
        ${IMGUI_SOURCES}
    )
    target_include_directories(osw_ffb_gui PRIVATE
        src/ffb_control
        third_party/imgui
    )
    target_link_libraries(osw_ffb_gui PRIVATE
        OpenGL::GL
        glfw
        Threads::Threads
    )
endif()

# --- Unit Test: PMR RPM Profiles & Decoder ---
enable_testing()
add_executable(test_pmr_rpm_profiles tests/test_pmr_rpm_profiles.cpp)
target_include_directories(test_pmr_rpm_profiles PRIVATE include)
add_test(NAME PmrRpmProfilesTest COMMAND test_pmr_rpm_profiles)

if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
