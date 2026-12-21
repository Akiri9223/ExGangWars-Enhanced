cmake_minimum_required(VERSION 3.20)

project(ExGangWarsEnhanced CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(PLUGIN_SDK_DIR "$ENV{PLUGIN_SDK_DIR}" CACHE PATH "Plugin-SDK root (must contain plugin_sa, shared and output/lib)")

if (NOT PLUGIN_SDK_DIR)
    message(FATAL_ERROR
        "PLUGIN_SDK_DIR is not set. Configure with -DPLUGIN_SDK_DIR=<path> or set the PLUGIN_SDK_DIR environment variable.")
endif()

add_library(ExGangWarsEnhanced SHARED
    src/main.cpp
    src/Log.cpp
    src/GameTypes.cpp
    src/Config.cpp
    src/RadarManager.cpp
    src/ZoneManager.cpp
    src/OriginalWar.cpp
    src/RawPatch.cpp
    src/BattleManager.cpp
    src/DynamicWarManager.cpp
)

set_target_properties(ExGangWarsEnhanced PROPERTIES
    OUTPUT_NAME "ExGangWarsEnhanced"
    SUFFIX ".asi"
    PREFIX ""
    LINKER_LANGUAGE CXX
)

target_compile_definitions(ExGangWarsEnhanced PRIVATE
    GTASA
    PLUGIN_SGV_10US
    RW
    _GTA_SA
    _CRT_NON_CONFORMING_SWPRINTFS
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_compile_definitions(ExGangWarsEnhanced PRIVATE $<$<CONFIG:Debug>:DEBUG>)

target_include_directories(ExGangWarsEnhanced PRIVATE
    "${PLUGIN_SDK_DIR}/plugin_sa"
    "${PLUGIN_SDK_DIR}/plugin_sa/game_sa"
    "${PLUGIN_SDK_DIR}/plugin_sa/game_sa/enums"
    "${PLUGIN_SDK_DIR}/plugin_sa/game_sa/rw"
    "${PLUGIN_SDK_DIR}/shared"
    "${PLUGIN_SDK_DIR}/shared/game"
    "${PLUGIN_SDK_DIR}/safetyhook"
    "${PLUGIN_SDK_DIR}/hooking"
    src
)

target_compile_options(ExGangWarsEnhanced PRIVATE
    /sdl-
    /permissive-
    /W3
    /utf-8
)

target_link_directories(ExGangWarsEnhanced PRIVATE "${PLUGIN_SDK_DIR}/output/lib")

target_link_libraries(ExGangWarsEnhanced PRIVATE
    "$<$<CONFIG:Debug>:Plugin_d.lib>"
    "$<$<NOT:$<CONFIG:Debug>>:Plugin.lib>"
)
target_link_options(ExGangWarsEnhanced PRIVATE $<$<CONFIG:Debug>:/DEBUG> /MAP)
