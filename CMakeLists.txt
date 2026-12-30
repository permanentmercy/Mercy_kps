cmake_minimum_required(VERSION 3.20)
project(MercyKPS VERSION 3.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(MERCYKPS_CORE_SOURCES
    src/app_config.cpp
    src/input_hook.cpp
    src/stats_engine.cpp
    src/rain_engine.cpp
    src/logger.cpp
    src/i18n.cpp
    src/audio_spectrum.cpp
    src/process_monitor.cpp
    src/updater.cpp
)

add_executable(MercyKPS WIN32
    src/main.cpp
    ${MERCYKPS_CORE_SOURCES}
    src/overlay_window.cpp
    src/editor_window.cpp
    src/color_picker_dialog.cpp
    src/dialogs.cpp
    src/add_key_dialog.cpp
    src/settings_dialog.cpp
    src/profile_dialog.cpp
    src/toast.cpp
    src/update_dialog.cpp
    src/tray_menu.cpp
    src/ui_primitives.cpp
    src/resource.rc
)

target_include_directories(MercyKPS PRIVATE src)
target_compile_definitions(MercyKPS PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    MERCYKPS_VERSION_STR="${PROJECT_VERSION}"
    MERCYKPS_VER_MAJOR=${PROJECT_VERSION_MAJOR}
    MERCYKPS_VER_MINOR=${PROJECT_VERSION_MINOR}
    MERCYKPS_VER_PATCH=${PROJECT_VERSION_PATCH}
)

if(MSVC)
    target_compile_options(MercyKPS PRIVATE
        /MP
        /W4
        /permissive-
        /utf-8
        /EHsc
        $<$<CONFIG:Release>:/O2 /Os /GL /Gy /Gw /cgthreads8>
        $<$<CONFIG:Debug>:/Od /Zi>
    )
    target_link_options(MercyKPS PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO>
    )
endif()

target_link_libraries(MercyKPS PRIVATE
    user32
    gdi32
    gdiplus
    shell32
    dwmapi
    comctl32
    comdlg32
    advapi32
    ole32
    winhttp
    bcrypt
)

enable_testing()
add_executable(MercyKPS_Tests
    tests/test_native_core.cpp
    ${MERCYKPS_CORE_SOURCES}
)
target_include_directories(MercyKPS_Tests PRIVATE src)
target_compile_definitions(MercyKPS_Tests PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    MERCYKPS_VERSION_STR="${PROJECT_VERSION}"
)
if(MSVC)
    target_compile_options(MercyKPS_Tests PRIVATE
        /MP
        /W4
        /permissive-
        /utf-8
        /EHsc
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Debug>:/Od /Zi>
    )
endif()
target_link_libraries(MercyKPS_Tests PRIVATE user32 ole32 winhttp bcrypt)
add_test(NAME NativeCoreTests COMMAND MercyKPS_Tests)
