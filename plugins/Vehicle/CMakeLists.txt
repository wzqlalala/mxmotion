cmake_minimum_required(VERSION 3.20)

# ==============================================================================
# MxExt_Vehicle — 车辆动力学专用模块动态扩展插件
# 支持两种构建方式：
#   1) 随主工程联编：顶层 CMakeLists.txt 直接 add_subdirectory(plugins/Vehicle)
#   2) 独立交付外部团队单独编译：
#      cmake -S plugins/Vehicle -B build-vehicle -G Ninja \
#            -DCMAKE_PREFIX_PATH="<Qt5路径>" \
#            -DMX_PLUGIN_SDK_DIR="<MxPluginSdk头文件根目录>"
# ==============================================================================
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MxExt_Vehicle VERSION 1.0.0 LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    if(NOT DEFINED MX_PLUGIN_SDK_DIR)
        get_filename_component(MX_PLUGIN_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../include" ABSOLUTE)
    endif()

    if(NOT TARGET Qt5::Widgets)
        find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets)
    endif()

    if(NOT DEFINED MX_PLUGIN_OUTPUT_DIR)
        set(MX_PLUGIN_OUTPUT_DIR "${CMAKE_BINARY_DIR}/extensions")
    endif()
else()
    set(MX_PLUGIN_SDK_DIR "${CMAKE_SOURCE_DIR}/include")
    set(MX_PLUGIN_OUTPUT_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/extensions")
endif()

add_library(MxExt_Vehicle SHARED
    VehiclePluginEntry.cpp
    Physics/TireDynamics.h
    Physics/TireDynamics.cpp
    Physics/TireFiles.cpp
    Data/VehicleModelStore.h
    Data/VehicleModelStore.cpp
    Tree/VehicleTreeContributor.h
    Tree/VehicleTreeContributor.cpp
    Menu/VehicleRibbonModule.h
    Menu/VehicleRibbonModule.cpp
    UI/VehiclePanels.h
    UI/VehiclePanels.cpp
    UI/TirePanels.cpp
    UI/RoadProfileChart.h
    UI/TireBench.h
    UI/TireBench.cpp
)

set_target_properties(MxExt_Vehicle PROPERTIES
    OUTPUT_NAME "MxExt_Vehicle"
    AUTOMOC ON
    RUNTIME_OUTPUT_DIRECTORY "${MX_PLUGIN_OUTPUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${MX_PLUGIN_OUTPUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${MX_PLUGIN_OUTPUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${MX_PLUGIN_OUTPUT_DIR}"
)

target_compile_definitions(MxExt_Vehicle PRIVATE
    MX_BUILDING_WORKBENCH_PLUGIN
    UNICODE
    _UNICODE
    NOMINMAX
)

target_include_directories(MxExt_Vehicle PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${MX_PLUGIN_SDK_DIR}"
)

target_link_libraries(MxExt_Vehicle PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
)

if(MSVC)
    target_compile_options(MxExt_Vehicle PRIVATE /utf-8 /EHsc /W3)
    target_link_options(MxExt_Vehicle PRIVATE /SUBSYSTEM:WINDOWS,6.00)
endif()
