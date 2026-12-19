cmake_minimum_required(VERSION 3.20)
project(OpenSimWheel_HUB_2
    VERSION 2.0.0
    DESCRIPTION "OpenSimWheel HUB 2 - Pure C++20 Telemetry Core & Bridges"
    LANGUAGES CXX
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 1. Flag di compilazione C++20 rigorosi
add_library(osw_compiler_flags INTERFACE)
target_compile_features(osw_compiler_flags INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(osw_compiler_flags INTERFACE /W4 /permissive-)
else()
    target_compile_options(osw_compiler_flags INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Wcast-align
        -Wunused
        -Woverloaded-virtual
        -Wconversion
        -Wsign-conversion
        -Wno-unused-function
        -Wno-unused-parameter
        -Wno-conversion
        -Wno-sign-conversion
    )
    target_compile_options(osw_compiler_flags INTERFACE
        $<$<CONFIG:Debug>:-fsanitize=address,undefined -fno-omit-frame-pointer>
    )
    target_link_options(osw_compiler_flags INTERFACE
        $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    )
endif()

find_package(Threads REQUIRED)

# 2. Libreria Core & Bridges (100% indipendente dalla GUI)
add_library(osw_core STATIC
    src/core/ini_config.cpp
    src/core/lap_analyzer.cpp
    src/core/net_scanner.cpp
    src/core/output_router.cpp
    src/core/udp_socket.cpp
    src/core/wheel_tuner.cpp
    src/core/hub_engine.cpp
    src/core/i18n.cpp
    src/core/dash_layout.cpp
    src/core/kernel_shm_guard.cpp
    src/core/proton_satellites.cpp
    src/core/session_timing.cpp
    src/core/web_server.cpp
    src/bridges/ac_ace_bridge.cpp
    src/bridges/acc_bridge.cpp
    src/bridges/lmu_bridge.cpp
    src/bridges/pmr_bridge.cpp
    src/bridges/rf2_bridge.cpp
    src/bridges/rrre_bridge.cpp
    src/bridges/console_bridge.cpp
)

target_include_directories(osw_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(osw_core
    PUBLIC
        Threads::Threads
    PRIVATE
        osw_compiler_flags
)

if(WIN32)
    target_link_libraries(osw_core PUBLIC ws2_32 hid setupapi)
    target_compile_definitions(osw_core PUBLIC
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
    )
endif()

# 3. Unit Tests del Core
enable_testing()
add_executable(test_osw tests/test_osw.cpp)
target_link_libraries(test_osw PRIVATE osw_core osw_compiler_flags)
add_test(NAME OswUnitTests COMMAND test_osw)

# 4. Satelliti Windows/Proton nativi in C++20 (via MinGW se presente)
find_program(MINGW_CXX x86_64-w64-mingw32-g++)
find_program(MINGW_WINDRES x86_64-w64-mingw32-windres)
if(MINGW_CXX)
    set(SAT_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/satellites")
    file(MAKE_DIRECTORY "${SAT_OUT_DIR}")

    foreach(SAT_NAME acc_shm_sender lmu_shm_sender ac_shm_sender rrre_shm_sender)
        set(SAT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/satellites/${SAT_NAME}.cpp")
        set(SAT_EXE "${SAT_OUT_DIR}/${SAT_NAME}.exe")
        set(SAT_RC "${SAT_OUT_DIR}/${SAT_NAME}.rc")
        set(SAT_RES "${SAT_OUT_DIR}/${SAT_NAME}.res")
        configure_file("${CMAKE_CURRENT_SOURCE_DIR}/resources/satellite.rc.in" "${SAT_RC}" @ONLY)

        if(MINGW_WINDRES)
            add_custom_command(
                OUTPUT "${SAT_EXE}"
                COMMAND "${MINGW_WINDRES}" "${SAT_RC}" -O coff -o "${SAT_RES}"
                COMMAND "${MINGW_CXX}"
                    -std=c++20 -O2 -Wall -Wextra -static -mwindows
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/include"
                    "${SAT_SRC}" "${SAT_RES}"
                    -o "${SAT_EXE}"
                    -lws2_32
                DEPENDS "${SAT_SRC}" "${SAT_RC}" "${CMAKE_CURRENT_SOURCE_DIR}/include/osw/satellite_packets.hpp"
                COMMENT "Cross-compilazione satellite C++20 con metadati Windows: ${SAT_NAME}.exe"
                VERBATIM
            )
        else()
            add_custom_command(
                OUTPUT "${SAT_EXE}"
                COMMAND "${MINGW_CXX}"
                    -std=c++20 -O2 -Wall -Wextra -static -mwindows
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/include"
                    "${SAT_SRC}"
                    -o "${SAT_EXE}"
                    -lws2_32
                DEPENDS "${SAT_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/include/osw/satellite_packets.hpp"
                COMMENT "Cross-compilazione satellite C++20: ${SAT_NAME}.exe"
                VERBATIM
            )
        endif()
        list(APPEND OSW_SATELLITE_EXES "${SAT_EXE}")
    endforeach()

    add_custom_target(osw_satellites ALL DEPENDS ${OSW_SATELLITE_EXES})
else()
    message(WARNING "x86_64-w64-mingw32-g++ non trovato: i satelliti .exe verranno saltati.")
endif()

# 5. Libreria GUI Dear ImGui + GLFW + OpenGL (usata solo dai Tools e dall'Hub UI, non dal Core)
find_package(OpenGL QUIET)
find_package(glfw3 QUIET)
if(OpenGL_FOUND AND glfw3_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.cpp")
    file(GLOB OSW_IMGUI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/*.cpp")
    add_library(imgui_lib STATIC ${OSW_IMGUI_SOURCES})
    target_include_directories(imgui_lib SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
    target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL)

    # Tool #1 Indipendente: Wheel & Pedal Tuner (Auto-centratura FFB, Soft-Lock, Curve Pedaliera)
    add_executable(osw_wheel_tuner src/apps/wheel_tuner_app.cpp)
    add_executable(osw_dash_studio src/apps/dash_studio_app.cpp)
    add_executable(osw_overlay_hud src/apps/overlay_hud_app.cpp)
    add_executable(opensimwheel_hub src/main_hub.cpp)
    add_executable(osw_udev_manager src/apps/udev_manager_app.cpp)
    add_executable(osw_timing_tower src/apps/timing_tower_app.cpp)
    target_link_libraries(osw_timing_tower PRIVATE osw_core imgui_lib osw_compiler_flags)
    target_link_libraries(osw_udev_manager PRIVATE osw_core imgui_lib osw_compiler_flags)
    target_link_libraries(opensimwheel_hub PRIVATE osw_core imgui_lib osw_compiler_flags)
    target_link_libraries(osw_overlay_hud PRIVATE osw_core imgui_lib osw_compiler_flags)
    target_link_libraries(osw_dash_studio PRIVATE osw_core imgui_lib osw_compiler_flags)
    target_link_libraries(osw_wheel_tuner PRIVATE osw_core imgui_lib osw_compiler_flags)
endif()


# Risorse PE e icone native per gli eseguibili Windows (riduce i falsi positivi)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/win/app.rc.in")
    enable_language(RC)
    set(WIN_APP_META
        "opensimwheel_hub|OpenSimWheel HUB 2 - Main Control Center|hub.ico"
        "osw_dash_studio|OpenSimWheel Dash Studio - Telemetry Dashboard Editor|dash_studio.ico"
        "osw_wheel_tuner|OpenSimWheel Wheel Tuner - FFB & Pedal Calibration|app.ico"
        "osw_overlay_hud|OpenSimWheel Overlay HUD - In-Game Telemetry Overlay|app.ico"
        "osw_timing_tower|OpenSimWheel Timing Tower - Live Standings|app.ico"
        "osw_udev_manager|OpenSimWheel Device Manager - Hardware Utility|app.ico"
    )
    foreach(ITEM ${WIN_APP_META})
        string(REPLACE "|" ";" PARTS "${ITEM}")
        list(GET PARTS 0 APP_TARGET)
        list(GET PARTS 1 APP_DESC)
        list(GET PARTS 2 ICO_FILE)
        set(APP_ICO_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/win/${ICO_FILE}")
        set(RC_OUT "${CMAKE_CURRENT_BINARY_DIR}/win_rc/${APP_TARGET}.rc")
        configure_file("${CMAKE_CURRENT_SOURCE_DIR}/resources/win/app.rc.in" "${RC_OUT}" @ONLY)
        if(TARGET ${APP_TARGET})
            target_sources(${APP_TARGET} PRIVATE "${RC_OUT}")
            set_target_properties(${APP_TARGET} PROPERTIES WIN32_EXECUTABLE TRUE)
        endif()
    endforeach()
endif()

# 6. Copia automatica di web/, lang/ e configurazioni nella cartella build/
if(TARGET opensimwheel_hub)
    add_custom_command(TARGET opensimwheel_hub POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/config.ini" "$<TARGET_FILE_DIR:opensimwheel_hub>/config.ini"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/osw_bridge.ini" "$<TARGET_FILE_DIR:opensimwheel_hub>/osw_bridge.ini"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/web" "$<TARGET_FILE_DIR:opensimwheel_hub>/web"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/lang" "$<TARGET_FILE_DIR:opensimwheel_hub>/lang"
        COMMENT "Sincronizzazione asset web/, lang/ e .ini in build/"
    )
endif()
# ==============================================================================

# ==============================================================================
# INSTALLAZIONE & PACKAGING RPM (CPack)
# ==============================================================================
set(OSW_INSTALL_PREFIX "/opt/opensimwheel-hub")

install(TARGETS
    opensimwheel_hub
    osw_wheel_tuner
    osw_dash_studio
    osw_overlay_hud
    osw_udev_manager
    osw_timing_tower
    RUNTIME DESTINATION "${OSW_INSTALL_PREFIX}/bin"
)

install(PROGRAMS
    avvia_hub.sh
    avvia_dash_studio.sh
    avvia_overlay_hud.sh
    avvia_timing_tower.sh
    avvia_udev_manager.sh
    avvia_wheel_tuner.sh
    DESTINATION "${OSW_INSTALL_PREFIX}"
)

install(FILES
    config.ini
    osw_bridge.ini
    DESTINATION "${OSW_INSTALL_PREFIX}"
)

install(DIRECTORY
    dashboards
    overlays
    resources
    web
    lang
    arduino
    scripts
    wheel_profiles
    DESTINATION "${OSW_INSTALL_PREFIX}"
)

# Installa le icone nella directory standard di sistema
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/web/icons/opensimwheel_hub_icon.png"
    DESTINATION "/usr/share/icons/hicolor/256x256/apps"
    RENAME "opensimwheel-hub.png"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/web/icons/dash_studio_icon.png"
    DESTINATION "/usr/share/icons/hicolor/256x256/apps"
    RENAME "opensimwheel-dash-studio.png"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/web/icons/opensimwheel_icon.png"
    DESTINATION "/usr/share/icons/hicolor/256x256/apps"
    RENAME "opensimwheel.png"
)

# Crea launcher rapidi in /usr/local/bin e file .desktop dedicati per ogni programma
set(OSW_APPS
    "opensimwheel-hub|osw-hub|avvia_hub.sh|opensimwheel_hub|OpenSimWheel HUB 2|Suite centrale per volanti FFB e telemetria|opensimwheel-hub"
    "opensimwheel-dash-studio|osw-dash-studio|avvia_dash_studio.sh|osw_dash_studio|OpenSimWheel Dash Studio|Editor e visualizzatore dashboard telemetria|opensimwheel-dash-studio"
    "opensimwheel-wheel-tuner|osw-wheel-tuner|avvia_wheel_tuner.sh|osw_wheel_tuner|OpenSimWheel Wheel Tuner|Configurazione Force Feedback e profili volante|opensimwheel"
    "opensimwheel-overlay-hud|osw-overlay-hud|avvia_overlay_hud.sh|osw_overlay_hud|OpenSimWheel Overlay HUD|Overlay telemetria in sovrimpressione|opensimwheel"
    "opensimwheel-timing-tower|osw-timing-tower|avvia_timing_tower.sh|osw_timing_tower|OpenSimWheel Timing Tower|Torre tempi e classifiche live|opensimwheel"
    "opensimwheel-udev-manager|osw-udev-manager|avvia_udev_manager.sh|osw_udev_manager|OpenSimWheel Udev Manager|Gestore permessi USB e periferiche sim-racing|opensimwheel"
)

foreach(APP_ENTRY ${OSW_APPS})
    string(REPLACE "|" ";" FIELDS "${APP_ENTRY}")
    list(GET FIELDS 0 ID)
    list(GET FIELDS 1 CMD_NAME)
    list(GET FIELDS 2 SCRIPT_NAME)
    list(GET FIELDS 3 WM_CLASS)
    list(GET FIELDS 4 APP_TITLE)
    list(GET FIELDS 5 APP_COMMENT)
    list(GET FIELDS 6 ICON_NAME)

    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/wrappers/${CMD_NAME}"
        "#!/usr/bin/env bash\ncd \"${OSW_INSTALL_PREFIX}\" && exec \"${OSW_INSTALL_PREFIX}/${SCRIPT_NAME}\" \"$@\"\n"
    )
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/wrappers/${CMD_NAME}"
        DESTINATION "/usr/local/bin"
    )

    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/desktop/${ID}.desktop"
        "[Desktop Entry]\nName=${APP_TITLE}\nComment=${APP_COMMENT}\nExec=${OSW_INSTALL_PREFIX}/${SCRIPT_NAME}\nPath=${OSW_INSTALL_PREFIX}\nIcon=${ICON_NAME}\nStartupWMClass=${WM_CLASS}\nTerminal=false\nType=Application\nCategories=Game;Utility;\n"
    )
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/desktop/${ID}.desktop"
        DESTINATION "/usr/share/applications"
    )
endforeach()

set(CPACK_GENERATOR "RPM")
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_PACKAGE_NAME "opensimwheel-hub")
set(CPACK_PACKAGE_VERSION "2.0.0")
set(CPACK_PACKAGE_RELEASE "1")
set(CPACK_PACKAGE_CONTACT "Alex <alex@opensimwheel.local>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "OpenSimWheel HUB 2 - Suite per volanti FFB e telemetria")
set(CPACK_RPM_PACKAGE_LICENSE "GPLv3")
set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
set(CPACK_RPM_PACKAGE_AUTOREQPROV "yes")

set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    "/opt"
    "/usr/local"
    "/usr/local/bin"
    "/usr/share/applications"
    "/usr/share/icons"
    "/usr/share/icons/hicolor"
    "/usr/share/icons/hicolor/256x256"
    "/usr/share/icons/hicolor/256x256/apps"
)


# ==============================================================================
# CONFIGURAZIONE AGGIUNTIVA PER DEBIAN/UBUNTU (.deb) E ARCHIVIO PORTABILE (.tar.gz)
# ==============================================================================
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Alex <alex@opensimwheel.local>")
set(CPACK_DEBIAN_PACKAGE_SECTION "games")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)

include(CPack)
