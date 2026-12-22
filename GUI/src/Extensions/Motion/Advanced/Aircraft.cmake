# 独立引擎库。开发环境可指定独立仓库路径，内网交付使用同一份源码快照。
set(MX_AIRCRAFT_SOURCE_DIR "" CACHE PATH "航空求解模块源目录（含 Aircraft.h 和 CMakeLists.txt）")
if(NOT TARGET MotionEngine_aircraft)
    if(NOT MX_AIRCRAFT_SOURCE_DIR)
        get_filename_component(_aircraft_motion_root "${CMAKE_CURRENT_SOURCE_DIR}" REALPATH)
        foreach(_candidate IN ITEMS
            "${CMAKE_CURRENT_SOURCE_DIR}/MotionEngine/aircraft"
            "${_adv_root}/motionengine/src/motion/aircraft"
            "${_adv_root}/../motionengine/src/motion/aircraft"
            "${_adv_root}/../motionengine-aircraft/src/motion/aircraft"
            "${_aircraft_motion_root}/../../../../../motionengine-aircraft/src/motion/aircraft")
            if(EXISTS "${_candidate}/Aircraft.h")
                get_filename_component(MX_AIRCRAFT_SOURCE_DIR "${_candidate}" ABSOLUTE)
                break()
            endif()
        endforeach()
    endif()
    if(NOT EXISTS "${MX_AIRCRAFT_SOURCE_DIR}/Aircraft.h")
        message(FATAL_ERROR "请将 MX_AIRCRAFT_SOURCE_DIR 指向独立求解器的 src/motion/aircraft 目录")
    endif()
    message(STATUS "MxExt_Motion aircraft: ${MX_AIRCRAFT_SOURCE_DIR}")
    add_subdirectory("${MX_AIRCRAFT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/Aircraft")
endif()
target_link_libraries(MxExt_Motion PRIVATE MotionEngine_aircraft)

# 旧版宿主包含扩展插槽。构建器沿用完整引擎的安装点和切线实现。
get_target_property(_aircraft_src MotionEngine_aircraft SOURCE_DIR)
target_sources(MxExt_Motion PRIVATE "${_aircraft_src}/AircraftExtension.cpp")
set_source_files_properties("${_aircraft_src}/AircraftExtension.cpp" PROPERTIES
    COMPILE_DEFINITIONS MOTION_AIRCRAFT_HOST_ADAPTER SKIP_AUTOGEN ON)
if(MSVC)
    set_property(SOURCE "${_aircraft_src}/AircraftExtension.cpp" APPEND PROPERTY COMPILE_OPTIONS /utf-8 /fp:precise)
endif()
